#include "engine.h"

#include <algorithm>
#include <cmath>

namespace bootyblaster {

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 2.0f * kPi;
constexpr float kSilence = 1.0e-5f;
constexpr float kLn1000 = 6.9077553f; // ln(1000): -60 dB in one decay time
} // namespace

void PadVoice::trigger(float velocityIn, float sampleRate) {
    velocity = std::clamp(velocityIn, 0.0f, 1.0f);
    active = true;

    bodyPhase = 0.0f;
    bodyEnv = 1.0f;
    bodyPitchEnv = 1.0f;
    bodyDecayCoef = std::exp(-kLn1000 / std::max(1.0f, params.bodyDecay * sampleRate));
    bodyPitchCoef = std::exp(-1.0f / (0.06f * sampleRate));

    transientPhase = 0.0f;
    transientSamplesTotal = static_cast<int>(std::lround(params.transientLength * sampleRate));
    transientSamplesLeft = transientSamplesTotal;
    shapeLowpass = 0.0f;

    holdCounter = 0;
    heldSample = 0.0f;
}

float PadVoice::nextWhite() {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return static_cast<float>(rng & 0x00FFFFFFu) * (2.0f / 16777215.0f) - 1.0f;
}

float PadVoice::nextNoise(int type) {
    const float w = nextWhite();
    switch (type) {
        case kPink:
            pink0 = 0.99765f * pink0 + w * 0.0990460f;
            pink1 = 0.96300f * pink1 + w * 0.2965164f;
            pink2 = 0.57000f * pink2 + w * 1.0526913f;
            return (pink0 + pink1 + pink2 + w * 0.1848f) * 0.25f;
        case kBrown:
            brown = (brown + 0.02f * w) / 1.02f;
            return std::clamp(brown * 3.5f, -1.0f, 1.0f);
        case kWhite:
        default:
            return w;
    }
}

float PadVoice::render(const WavetableBank& bank, float sampleRate) {
    // ---- drum body oscillator -------------------------------------------
    float body = 0.0f;
    if (bodyEnv > kSilence) {
        const float freq = std::clamp(
            params.bodyPitch * std::exp2(params.bodySweep * bodyPitchEnv / 12.0f),
            10.0f, sampleRate * 0.45f);
        bodyPhase += freq / sampleRate;
        bodyPhase -= std::floor(bodyPhase);
        body = bank.sample(params.bodyShape, bodyPhase, freq) * bodyEnv * params.bodyLevel;
        bodyEnv *= bodyDecayCoef;
        bodyPitchEnv *= bodyPitchCoef;
    }

    // ---- transient generator (independent osc + noise + shaping) --------
    float transient = 0.0f;
    if (transientSamplesLeft > 0) {
        const float progress = 1.0f - static_cast<float>(transientSamplesLeft) /
                                          static_cast<float>(transientSamplesTotal);
        float env = 1.0f - progress;
        env *= env;

        const float freq = std::clamp(params.transientPitch, 20.0f, sampleRate * 0.45f);
        const float osc = bank.sample(params.transientShape, transientPhase, freq);
        transientPhase += freq / sampleRate;
        transientPhase -= std::floor(transientPhase);

        const float noise = nextNoise(params.transientNoise);
        const float mixed = osc * (1.0f - params.transientMix) + noise * params.transientMix;

        // Shaping: one-pole tone (200 Hz .. 18 kHz) followed by progressive drive.
        const float cutoff = 200.0f * std::exp2(params.transientShaping * 6.4918531f);
        const float a = 1.0f - std::exp(-kTwoPi * cutoff / sampleRate);
        shapeLowpass += a * (mixed - shapeLowpass);
        const float drive = 1.0f + params.transientShaping * 4.0f;
        transient = std::tanh(shapeLowpass * drive) * env * params.transientLevel;

        --transientSamplesLeft;
    }

    if (bodyEnv < kSilence && transientSamplesLeft <= 0) active = false;

    float x = (body + transient) * velocity;

    // ---- per-pad wavefold ------------------------------------------------
    if (params.fold > 1.0e-4f) {
        const float wet = std::sin(x * (1.0f + params.fold * 11.0f));
        const float mix = std::min(1.0f, params.fold * 4.0f);
        x = x * (1.0f - mix) + wet * mix;
    }

    // ---- per-pad hard clip decimator -------------------------------------
    if (params.crush > 1.0e-4f) {
        const int hold = 1 + static_cast<int>(params.crush * params.crush * 63.0f);
        if (++holdCounter >= hold) {
            holdCounter = 0;
            const float drive = 1.0f + params.crush * 7.0f;
            const float clipped = std::clamp(x * drive, -1.0f, 1.0f);
            const float bits = 15.0f - params.crush * 12.0f; // 15 .. 3 bits
            const float steps = std::exp2(bits - 1.0f);
            heldSample = std::round(clipped * steps) / steps;
        }
        x = heldSample;
    }

    return x;
}

float foldWave(float x, float amount) {
    if (amount <= 1.0e-4f) return x;
    const float drive = 1.0f + amount * 15.0f;
    float y = std::sin(x * drive);
    y = std::sin(y * (1.0f + amount * 5.0f));
    return std::clamp(y, -1.0f, 1.0f);
}

void DrumEngine::initialize(float sampleRate) {
    sampleRate_ = sampleRate > 0.0f ? sampleRate : 48000.0f;
    bank_.initialize(sampleRate_);
    limitRelease_ = std::exp(-1.0f / (0.12f * sampleRate_));
    limitEnv_ = 0.0f;

    for (int i = 0; i < kNumPads; ++i) {
        pads_[static_cast<size_t>(i)] = PadVoice{};
        pads_[static_cast<size_t>(i)].rng = 0x9E3779B9u * static_cast<uint32_t>(i + 1) + 0x1234567u;
        activity_[static_cast<size_t>(i)] = 0.0f;
        // triggerCounts_ intentionally survives re-initialization so a sample
        // rate change does not reset the UI's trigger sequence.
    }

    ParamValues defaults;
    setAllParameters(defaults);
}

void DrumEngine::setParameter(ParamID id, double normalized) {
    if (id >= kNumParams) return;
    const double plain = normalizedToPlain(id, normalized);

    if (id == pMasterVolume) {
        masterVolume_ = static_cast<float>(plain);
        return;
    }
    if (id == pHotSauce) {
        hotSauce_ = static_cast<float>(plain);
        return;
    }
    if (id >= pPadActivity) {
        return; // UI-only meter/counter params, written by the processor
    }

    const int pad = paramPad(id);
    const int which = paramIndex(id);
    auto& p = pads_[static_cast<size_t>(pad)].params;

    switch (which) {
        case kBShape: p.bodyShape = static_cast<int>(std::lround(plain)); break;
        case kBPitch: p.bodyPitch = static_cast<float>(plain); break;
        case kBSweep: p.bodySweep = static_cast<float>(plain); break;
        case kBDecay: p.bodyDecay = static_cast<float>(plain / 1000.0); break;
        case kBLevel: p.bodyLevel = static_cast<float>(plain); break;
        case kTLength: p.transientLength = static_cast<float>(plain / 1000.0); break;
        case kTShape: p.transientShape = static_cast<int>(std::lround(plain)); break;
        case kTPitch: p.transientPitch = static_cast<float>(plain); break;
        case kTNoise: p.transientNoise = static_cast<int>(std::lround(plain)); break;
        case kTMix: p.transientMix = static_cast<float>(plain); break;
        case kTShaping: p.transientShaping = static_cast<float>(plain); break;
        case kTLevel: p.transientLevel = static_cast<float>(plain); break;
        case kFold: p.fold = static_cast<float>(plain); break;
        case kCrush: p.crush = static_cast<float>(plain); break;
        default: break;
    }
}

void DrumEngine::setAllParameters(const ParamValues& values) {
    for (ParamID id = 0; id < kNumParams; ++id) {
        setParameter(id, values.normalized(id));
    }
}

void DrumEngine::noteOn(int note, float velocity) {
    const int pad = note - kPadBaseNote;
    if (pad < 0 || pad >= kNumPads) return;
    triggerPad(pad, velocity);
}

void DrumEngine::triggerPad(int pad, float velocity) {
    if (pad < 0 || pad >= kNumPads) return;
    pads_[static_cast<size_t>(pad)].trigger(velocity, sampleRate_);
    activity_[static_cast<size_t>(pad)] = 1.0f;
    ++triggerCounts_[static_cast<size_t>(pad)];
}

void DrumEngine::allNotesOff() {
    for (auto& pad : pads_) pad.active = false;
}

float DrumEngine::applyHotSauce(float x) {
    if (hotSauce_ <= 1.0e-4f) {
        limitEnv_ = 0.0f;
        return x;
    }

    float y = foldWave(x, hotSauce_);
    y *= 1.0f + hotSauce_ * 6.0f;

    // Ultra limiter: instant attack, 120 ms release, hard ceiling.
    const float magnitude = std::abs(y);
    limitEnv_ = magnitude > limitEnv_ ? magnitude : limitEnv_ * limitRelease_;
    const float gain = limitEnv_ > kHotCeiling ? kHotCeiling / limitEnv_ : 1.0f;
    y *= gain;

    return std::clamp(y, -kHotCeiling, kHotCeiling);
}

void DrumEngine::render(float* left, float* right, int numSamples) {
    if (left == nullptr) return;

    for (int i = 0; i < numSamples; ++i) {
        float mix = 0.0f;
        for (auto& pad : pads_) {
            if (pad.active) mix += pad.render(bank_, sampleRate_);
        }

        mix *= masterVolume_;
        mix = applyHotSauce(mix);

        left[i] = mix;
        if (right != nullptr) right[i] = mix;
    }

    // Pad illumination meter: block-rate exponential decay (~250 ms).
    const float decay = std::exp(-static_cast<float>(numSamples) /
                                 (kActivityDecaySeconds * sampleRate_));
    for (auto& value : activity_) value *= decay;
}

int DrumEngine::activeVoiceCount() const {
    int count = 0;
    for (const auto& pad : pads_) {
        if (pad.active) ++count;
    }
    return count;
}

uint16_t DrumEngine::activityMask() const {
    uint16_t mask = 0;
    for (int i = 0; i < kNumPads; ++i) {
        if (activity_[static_cast<size_t>(i)] > 0.05f) {
            mask = static_cast<uint16_t>(mask | (1u << i));
        }
    }
    return mask;
}

uint32_t DrumEngine::triggerCount(int pad) const {
    if (pad < 0 || pad >= kNumPads) return 0;
    return triggerCounts_[static_cast<size_t>(pad)];
}

} // namespace bootyblaster

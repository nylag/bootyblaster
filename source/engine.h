#pragma once

#include "parameters.h"
#include "wavetables.h"

#include <array>
#include <cstdint>

namespace bootyblaster {

struct PadParams {
    int bodyShape = kSine;
    float bodyPitch = 60.0f;
    float bodySweep = 0.0f;
    float bodyDecay = 0.3f; // seconds
    float bodyLevel = 0.8f;

    float transientLength = 0.01f; // seconds
    int transientShape = kSine;
    float transientPitch = 2000.0f;
    int transientNoise = kWhite;
    float transientMix = 0.5f;
    float transientShaping = 0.5f;
    float transientLevel = 0.5f;

    float fold = 0.0f;
    float crush = 0.0f;
};

struct PadVoice {
    PadParams params;
    bool active = false;
    float velocity = 0.0f;

    float bodyPhase = 0.0f;
    float bodyEnv = 0.0f;
    float bodyPitchEnv = 0.0f;
    float bodyDecayCoef = 0.0f;
    float bodyPitchCoef = 0.0f;

    float transientPhase = 0.0f;
    int transientSamplesLeft = 0;
    int transientSamplesTotal = 0;

    float shapeLowpass = 0.0f;
    float pink0 = 0.0f, pink1 = 0.0f, pink2 = 0.0f;
    float brown = 0.0f;
    uint32_t rng = 1u;

    int holdCounter = 0;
    float heldSample = 0.0f;

    void trigger(float velocityIn, float sampleRate);
    float render(const WavetableBank& bank, float sampleRate);
    float nextWhite();
    float nextNoise(int type);
};

// Bounded sine wavefolder used by the Hot Sauce stage. Output stays in [-1, 1],
// so it distorts by folding in on itself instead of clipping.
float foldWave(float x, float amount);

class DrumEngine {
public:
    static constexpr float kHotCeiling = 0.95f; // -0.45 dBFS
    static constexpr float kActivityDecaySeconds = 0.25f;

    void initialize(float sampleRate);
    void setParameter(ParamID id, double normalized);
    void setAllParameters(const ParamValues& values);
    void noteOn(int note, float velocity);
    void triggerPad(int pad, float velocity);
    void allNotesOff();
    void render(float* left, float* right, int numSamples);
    int activeVoiceCount() const;
    uint16_t activityMask() const;
    uint32_t triggerCount(int pad) const;
    const WavetableBank& wavetables() const { return bank_; }

private:
    float applyHotSauce(float x);

    std::array<PadVoice, kNumPads> pads_{};
    std::array<float, kNumPads> activity_{};
    std::array<uint32_t, kNumPads> triggerCounts_{};
    WavetableBank bank_;
    float sampleRate_ = 48000.0f;
    float masterVolume_ = 0.7f;
    float hotSauce_ = 0.0f;
    float limitEnv_ = 0.0f;
    float limitRelease_ = 0.0f;
};

} // namespace bootyblaster

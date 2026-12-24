#include "processor.h"
#include "pluginids.h"

#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Steinberg {
namespace Vst {

using namespace bootyblaster;

BootyBlasterProcessor::BootyBlasterProcessor()
: params_(defaultNormalizedParams()) {
    timeline_.reserve(128);
}

tresult PLUGIN_API BootyBlasterProcessor::initialize(FUnknown* context) {
    tresult result = AudioEffect::initialize(context);
    if (result != kResultTrue) return result;

    addAudioOutput(STR16("Audio Output"), SpeakerArr::kStereo);
    addEventInput(STR16("Event Input"), 1);
    return kResultTrue;
}

tresult PLUGIN_API BootyBlasterProcessor::terminate() {
    engine_.allNotesOff();
    return AudioEffect::terminate();
}

tresult PLUGIN_API BootyBlasterProcessor::getControllerClassId(TUID classId) {
    BootyBlasterControllerUID.toTUID(classId);
    return kResultTrue;
}

tresult PLUGIN_API BootyBlasterProcessor::setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                                          SpeakerArrangement* outputs, int32 numOuts) {
    if (numIns == 0 && numOuts == 1 && outputs[0] == SpeakerArr::kStereo) {
        return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
    }
    return kResultFalse;
}

tresult PLUGIN_API BootyBlasterProcessor::canProcessSampleSize(int32 symbolicSampleSize) {
    return (symbolicSampleSize == kSample32 || symbolicSampleSize == kSample64) ? kResultTrue
                                                                                : kResultFalse;
}

tresult PLUGIN_API BootyBlasterProcessor::setupProcessing(ProcessSetup& setup) {
    tresult result = AudioEffect::setupProcessing(setup);
    if (result != kResultTrue) return result;

    engine_.initialize(static_cast<float>(setup.sampleRate));
    for (ParamID id = 0; id < kNumParams; ++id) {
        engine_.setParameter(id, params_[id]);
    }
    return kResultTrue;
}

tresult PLUGIN_API BootyBlasterProcessor::setProcessing(TBool state) {
    if (!state) engine_.allNotesOff();
    return AudioEffect::setProcessing(state);
}

void BootyBlasterProcessor::applyParameter(ParamID id, double norm) {
    if (id >= kNumParams) return;
    params_[id] = std::clamp(norm, 0.0, 1.0);
    engine_.setParameter(id, params_[id]);
}

void BootyBlasterProcessor::pushPreview(int pad, float velocity) {
    const uint32_t w = previewWrite_.load(std::memory_order_relaxed);
    const uint32_t r = previewRead_.load(std::memory_order_acquire);
    if (w - r >= kPreviewQueueSize) return; // full: drop the oldest is not worth it
    previewQueue_[w % kPreviewQueueSize] = {pad, velocity};
    previewWrite_.store(w + 1, std::memory_order_release);
}

bool BootyBlasterProcessor::popPreview(PreviewEvent& event) {
    const uint32_t r = previewRead_.load(std::memory_order_relaxed);
    const uint32_t w = previewWrite_.load(std::memory_order_acquire);
    if (r == w) return false;
    event = previewQueue_[r % kPreviewQueueSize];
    previewRead_.store(r + 1, std::memory_order_release);
    return true;
}

tresult PLUGIN_API BootyBlasterProcessor::notify(IMessage* message) {
    if (message != nullptr && message->getMessageID() != nullptr &&
        std::strcmp(message->getMessageID(), "BootyBlasterPadPreview") == 0) {
        if (IAttributeList* attributes = message->getAttributes()) {
            int64 pad = -1;
            double velocity = 0.85;
            if (attributes->getInt("pad", pad) == kResultTrue &&
                pad >= 0 && pad < kNumPads) {
                if (attributes->getFloat("velocity", velocity) != kResultTrue)
                    velocity = 0.85;
                pushPreview(static_cast<int>(pad), static_cast<float>(velocity));
            }
        }
        return kResultTrue;
    }
    return AudioEffect::notify(message);
}

tresult PLUGIN_API BootyBlasterProcessor::setState(IBStream* state) {
    NormalizedParams loaded;
    tresult result = readParamState(state, loaded);
    if (result != kResultTrue) return result;

    params_ = loaded;
    for (ParamID id = 0; id < kNumParams; ++id) {
        engine_.setParameter(id, params_[id]);
    }
    return kResultTrue;
}

tresult PLUGIN_API BootyBlasterProcessor::getState(IBStream* state) {
    return writeParamState(state, params_);
}

void BootyBlasterProcessor::renderSegment(float* left, float* right, int32 numSamples) {
    if (numSamples <= 0) return;
    engine_.render(left, right, numSamples);
}

tresult PLUGIN_API BootyBlasterProcessor::process(ProcessData& data) {
    const int32 numSamples = data.numSamples;
    const bool hadVoices = engine_.activeVoiceCount() > 0;
    timeline_.clear();

    // Pad clicks arrive as controller messages: turn them into note-ons.
    PreviewEvent preview;
    while (popPreview(preview)) {
        TimelineEvent te;
        te.offset = 0;
        te.kind = TimelineEvent::kNoteOn;
        te.pitch = static_cast<int16>(kPadBaseNote + preview.pad);
        te.velocity = preview.velocity;
        timeline_.push_back(te);
    }

    if (data.inputParameterChanges) {
        const int32 numQueues = data.inputParameterChanges->getParameterCount();
        for (int32 q = 0; q < numQueues; ++q) {
            IParamValueQueue* queue = data.inputParameterChanges->getParameterData(q);
            if (!queue) continue;
            const int32 numPoints = queue->getPointCount();
            for (int32 p = 0; p < numPoints; ++p) {
                int32 sampleOffset = 0;
                ParamValue value = 0.0;
                if (queue->getPoint(p, sampleOffset, value) == kResultTrue) {
                    TimelineEvent ev;
                    ev.offset = sampleOffset;
                    ev.kind = TimelineEvent::kParam;
                    ev.paramId = static_cast<ParamID>(queue->getParameterId());
                    ev.norm = value;
                    timeline_.push_back(ev);
                }
            }
        }
    }

    if (data.inputEvents) {
        const int32 numEvents = data.inputEvents->getEventCount();
        for (int32 e = 0; e < numEvents; ++e) {
            Event event{};
            if (data.inputEvents->getEvent(e, event) != kResultTrue) continue;
            if (event.type == Event::kNoteOnEvent) {
                TimelineEvent te;
                te.offset = event.sampleOffset;
                te.kind = TimelineEvent::kNoteOn;
                te.pitch = event.noteOn.pitch;
                te.velocity = event.noteOn.velocity;
                timeline_.push_back(te);
            }
        }
    }

    std::stable_sort(timeline_.begin(), timeline_.end(),
                     [](const TimelineEvent& a, const TimelineEvent& b) { return a.offset < b.offset; });

    float* outL = nullptr;
    float* outR = nullptr;
    if (data.numOutputs > 0 && data.outputs[0].numChannels >= 2) {
        if (data.symbolicSampleSize == kSample32) {
            outL = data.outputs[0].channelBuffers32[0];
            outR = data.outputs[0].channelBuffers32[1];
        } else {
            if (static_cast<int32>(tempL_.size()) < numSamples) {
                tempL_.resize(static_cast<size_t>(numSamples));
                tempR_.resize(static_cast<size_t>(numSamples));
            }
            outL = tempL_.data();
            outR = tempR_.data();
        }
    }

    int32 cursor = 0;
    for (const auto& ev : timeline_) {
        const int32 target = std::clamp(ev.offset, 0, numSamples);
        if (target > cursor && outL) {
            renderSegment(outL + cursor, outR + cursor, target - cursor);
        }
        cursor = target;
        switch (ev.kind) {
            case TimelineEvent::kParam:
                applyParameter(ev.paramId, ev.norm);
                break;
            case TimelineEvent::kNoteOn:
                engine_.noteOn(ev.pitch, ev.velocity);
                break;
        }
    }
    if (cursor < numSamples && outL) {
        renderSegment(outL + cursor, outR + cursor, numSamples - cursor);
    }

    if (data.symbolicSampleSize == kSample64 && outL && data.numOutputs > 0 &&
        data.outputs[0].numChannels >= 2) {
        double* dstL = data.outputs[0].channelBuffers64[0];
        double* dstR = data.outputs[0].channelBuffers64[1];
        for (int32 s = 0; s < numSamples; ++s) {
            dstL[s] = static_cast<double>(outL[s]);
            dstR[s] = static_cast<double>(outR[s]);
        }
    }

    if (data.numOutputs > 0) {
        data.outputs[0].silenceFlags = (!hadVoices && timeline_.empty()) ? ~static_cast<uint64>(0) : 0;
    }

    // Forward pad illumination and per-pad trigger counters to the editor as
    // read-only parameters. The counters make retriggers observable even while
    // the pad is still lit (the activity mask alone would not change).
    auto publishParam = [&data](ParamID id, double normalized) -> bool {
        if (data.outputParameterChanges == nullptr) return false;
        int32 index = 0;
        IParamValueQueue* queue = data.outputParameterChanges->addParameterData(id, index);
        if (queue == nullptr) return false;
        int32 pointIndex = 0;
        return queue->addPoint(0, normalized, pointIndex) == kResultTrue;
    };

    const uint16_t activityMask = engine_.activityMask();
    if (activityMask != lastActivityMask_) {
        if (publishParam(pPadActivity, static_cast<ParamValue>(activityMask) / 65535.0)) {
            lastActivityMask_ = activityMask;
        }
    }

    for (int g = 0; g < kNumTriggerParams; ++g) {
        uint16_t packed = 0;
        for (int slot = 0; slot < kTriggerPadsPerParam; ++slot) {
            const uint32_t count =
                engine_.triggerCount(g * kTriggerPadsPerParam + slot) & 0x0Fu;
            packed = static_cast<uint16_t>(packed | (count << (slot * 4)));
        }
        if (packed != lastTriggerPack_[static_cast<size_t>(g)]) {
            const ParamID id = static_cast<ParamID>(pPadTrigger0 + g);
            if (publishParam(id, static_cast<ParamValue>(packed) / 65535.0)) {
                lastTriggerPack_[static_cast<size_t>(g)] = packed;
            }
        }
    }

    return kResultTrue;
}

} // namespace Vst
} // namespace Steinberg

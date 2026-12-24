// Processor feedback verification: pad illumination mask and per-pad trigger
// counters published from the audio processor to the edit controller.
#include "processor.h"

#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace bootyblaster;

static int gFailures = 0;

static void check(bool condition, const char* what) {
    std::printf("  %s: %s\n", condition ? "ok" : "FAIL", what);
    if (!condition) ++gFailures;
}

static bool findParam(ParameterChanges& changes, ParamID id, double& value) {
    for (int32 i = 0; i < changes.getParameterCount(); ++i) {
        IParamValueQueue* queue = changes.getParameterData(i);
        if (!queue || queue->getParameterId() != id || queue->getPointCount() <= 0) continue;
        int32 sampleOffset = 0;
        ParamValue v = 0.0;
        if (queue->getPoint(queue->getPointCount() - 1, sampleOffset, v) != kResultTrue) continue;
        value = v;
        return true;
    }
    return false;
}

static uint16_t plainValue(ParamID id, double normalized) {
    return static_cast<uint16_t>(std::lround(normalizedToPlain(id, normalized)));
}

static void runBlock(BootyBlasterProcessor& proc, int frames, int notePitch,
                     ParameterChanges& out) {
    EventList events;
    if (notePitch >= 0) {
        Event event{};
        event.type = Event::kNoteOnEvent;
        event.noteOn.pitch = static_cast<int16>(notePitch);
        event.noteOn.velocity = 1.f;
        event.sampleOffset = 0;
        events.addEvent(event);
    }

    float left[512] = {};
    float right[512] = {};
    float* channels[2] = {left, right};
    AudioBusBuffers bus{};
    bus.numChannels = 2;
    bus.channelBuffers32 = channels;

    ProcessData data{};
    data.processMode = kRealtime;
    data.symbolicSampleSize = kSample32;
    data.numSamples = std::min(frames, 512);
    data.numOutputs = 1;
    data.outputs = &bus;
    data.inputEvents = &events;
    data.outputParameterChanges = &out;
    proc.process(data);
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("\n[1] Pad trigger feedback from processor\n");

    BootyBlasterProcessor proc;
    check(proc.initialize(nullptr) == kResultTrue, "processor initializes");
    ProcessSetup setup{};
    setup.processMode = kRealtime;
    setup.symbolicSampleSize = kSample32;
    setup.maxSamplesPerBlock = 512;
    setup.sampleRate = 48000.0;
    check(proc.setupProcessing(setup) == kResultTrue, "processor setup succeeds");
    proc.setActive(true);

    // Pad 16 (MIDI note 51) lives in trigger parameter group 3, slot 3.
    ParameterChanges out;
    runBlock(proc, 512, 51, out);

    double value = 0.0;
    check(findParam(out, pPadActivity, value) &&
              plainValue(pPadActivity, value) == 0x8000,
          "first hit lights pad 16 (activity mask bit 15)");
    check(findParam(out, pPadTrigger3, value) &&
              plainValue(pPadTrigger3, value) == 0x1000,
          "first hit publishes pad 16 trigger counter nibble = 1");

    // Let the hit age while the pad is still illuminated (~100 ms total).
    out.clearQueue();
    for (int i = 0; i < 9; ++i) runBlock(proc, 512, -1, out);
    out.clearQueue();
    runBlock(proc, 512, -1, out);
    check(!findParam(out, pPadActivity, value),
          "activity mask stays unchanged (bit 15 still lit) 100 ms after the hit");

    // Retrigger the same pad while it is still lit: the mask does not change,
    // but the trigger counter does.
    runBlock(proc, 512, 51, out);
    check(!findParam(out, pPadActivity, value),
          "retrigger while lit leaves the activity mask unchanged");
    check(findParam(out, pPadTrigger3, value) &&
              plainValue(pPadTrigger3, value) == 0x2000,
          "retrigger while lit publishes pad 16 trigger nibble = 2");

    // A different pad reports in its own counter group.
    out.clearQueue();
    runBlock(proc, 512, 36, out);
    check(findParam(out, pPadTrigger0, value) &&
              plainValue(pPadTrigger0, value) == 0x0001,
          "pad 1 trigger publishes in group 0 with nibble = 1");
    check(!findParam(out, pPadTrigger3, value),
          "other trigger groups are not republished for pad 1");

    // All 16 triggers of one pad still increment the 4-bit counter modulo 16.
    out.clearQueue();
    for (int hit = 2; hit <= 17; ++hit) {
        runBlock(proc, 512, 36, out);
        const uint16_t expected = static_cast<uint16_t>(hit & 0x0F);
        if (!findParam(out, pPadTrigger0, value) ||
            plainValue(pPadTrigger0, value) != expected) {
            check(false, "4-bit trigger counter wraps cleanly");
            break;
        }
        if (hit == 17) check(true, "4-bit trigger counter wraps cleanly");
        out.clearQueue();
    }

    proc.terminate();
    std::printf("\n%s (%d failures)\n", gFailures ? "TESTS FAILED" : "PROCESSOR TESTS PASSED",
                gFailures);
    return gFailures ? 1 : 0;
}

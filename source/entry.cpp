#include "controller.h"
#include "pluginids.h"
#include "processor.h"

#include "public.sdk/source/main/pluginfactory.h"

#define stringPluginName "BootyBlaster"
#define stringCompanyName "BootyBlaster Audio"
#define stringCompanyWeb "https://github.com/steinbergmedia/vst3sdk"
#define stringCompanyEmail "mailto:developer@example.com"
#define FULL_VERSION_STR "1.0.0"

BEGIN_FACTORY_DEF(stringCompanyName, stringCompanyWeb, stringCompanyEmail)

DEF_CLASS2(INLINE_UID_FROM_FUID(Steinberg::Vst::BootyBlasterProcessorUID),
           Steinberg::PClassInfo::kManyInstances,
           kVstAudioEffectClass,
           stringPluginName,
           Steinberg::Vst::kDistributable,
           BootyBlasterCategory,
           FULL_VERSION_STR,
           kVstVersionString,
           Steinberg::Vst::BootyBlasterProcessor::createInstance)

DEF_CLASS2(INLINE_UID_FROM_FUID(Steinberg::Vst::BootyBlasterControllerUID),
           Steinberg::PClassInfo::kManyInstances,
           kVstComponentControllerClass,
           stringPluginName " Controller",
           0,
           "",
           FULL_VERSION_STR,
           kVstVersionString,
           Steinberg::Vst::BootyBlasterController::createInstance)

END_FACTORY

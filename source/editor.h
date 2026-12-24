#pragma once

#include "parameters.h"

#include "public.sdk/source/vst/vstguieditor.h"

#include <vector>

namespace Steinberg {
namespace Vst {

namespace bbeditor {
class Knob;
class ChoiceButton;
class PadGrid;
} // namespace bbeditor

class BootyBlasterEditor : public VSTGUIEditor {
public:
    explicit BootyBlasterEditor(void* controller);
    ~BootyBlasterEditor() override;

    bool PLUGIN_API open(void* parent, const VSTGUI::PlatformType& platformType) override;
    void PLUGIN_API close() override;
    VSTGUI::CMessageResult notify(VSTGUI::CBaseObject* sender, const char* message) override;

    EditController* getEditController() const { return controller; }

private:
    void buildUI();
    void selectPad(int pad);
    void previewPad(int pad, float velocity);
    void refreshControls();

    int selectedPad_ = 0;
    std::vector<bbeditor::Knob*> knobs_;
    std::vector<bbeditor::ChoiceButton*> choiceButtons_;
    bbeditor::PadGrid* padGrid_ = nullptr;
};

} // namespace Vst
} // namespace Steinberg

#include "editor.h"

#include "parameters.h"

#include "public.sdk/source/vst/vstcomponentbase.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

namespace Steinberg {
namespace Vst {

using namespace VSTGUI;
using namespace bootyblaster;

namespace bbeditor {

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr int kEditorWidth = 1080;
constexpr int kEditorHeight = 760;

const CColor kBackground(13, 13, 18);
const CColor kPanel(23, 23, 31);
const CColor kPanelBorder(43, 43, 54);
const CColor kText(236, 236, 244);
const CColor kDimText(138, 138, 156);
const CColor kAccent(94, 230, 200);
const CColor kBodyAccent(255, 122, 69);
const CColor kTransientAccent(77, 216, 255);
const CColor kHotSauce(255, 84, 48);
const CColor kTrack(58, 58, 74);
const CColor kPadIdle(31, 31, 41);

SharedPointer<CFontDesc> fontTitle = VSTGUI::owned(new CFontDesc("Segoe UI", 20, kBoldFace));
SharedPointer<CFontDesc> fontSection = VSTGUI::owned(new CFontDesc("Segoe UI", 11, kBoldFace));
SharedPointer<CFontDesc> fontLabel = VSTGUI::owned(new CFontDesc("Segoe UI", 9));
SharedPointer<CFontDesc> fontValue = VSTGUI::owned(new CFontDesc("Segoe UI", 9, kBoldFace));
SharedPointer<CFontDesc> fontPad = VSTGUI::owned(new CFontDesc("Segoe UI", 12, kBoldFace));
SharedPointer<CFontDesc> fontPadSmall = VSTGUI::owned(new CFontDesc("Segoe UI", 8));
SharedPointer<CFontDesc> fontBig = VSTGUI::owned(new CFontDesc("Segoe UI", 13, kBoldFace));

void strokePoly(CDrawContext* context, const std::vector<std::pair<CCoord, CCoord>>& points,
                const CColor& color, CCoord width) {
    if (points.size() < 2) return;
    context->setFrameColor(color);
    context->setLineWidth(width);
    for (size_t i = 1; i < points.size(); ++i) {
        context->drawLine(CPoint(points[i - 1].first, points[i - 1].second),
                          CPoint(points[i].first, points[i].second));
    }
}

void drawArcPoly(CDrawContext* context, CCoord cx, CCoord cy, CCoord radius,
                 float startDeg, float endDeg, const CColor& color, CCoord width, int segments = 40) {
    std::vector<std::pair<CCoord, CCoord>> pts;
    pts.reserve(static_cast<size_t>(segments) + 1);
    for (int i = 0; i <= segments; ++i) {
        const float a = (startDeg + (endDeg - startDeg) * static_cast<float>(i) / segments) * kPi / 180.f;
        pts.emplace_back(cx + radius * std::cos(a), cy + radius * std::sin(a));
    }
    strokePoly(context, pts, color, width);
}

bool rectContains(const CRect& r, const CPoint& p) {
    return p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom;
}

// Pad-face artwork shipped in the bundle's Contents/Resources (see CMakeLists.txt
// and tools/convert_pad_assets.ps1). Pad index i uses face i % kNumPadFaces.
struct PadFace {
    const char* fileName;
    int frames;        // 1 = static image
    int framesPerRow;  // sprite-sheet column count for animated faces
};

constexpr int kFaceWidth = 202;   // 2x the 101x94 on-screen pad cell
constexpr int kFaceHeight = 188;

const PadFace kPadFaces[] = {
    {"face_blac_cat.png", 1, 1},
    {"face_cathi.png", 1, 1},
    {"face_cat_kitty.png", 53, 9},
    {"face_catlook.png", 1, 1},
    {"face_catstare.png", 1, 1},
    {"face_kitten.png", 10, 5},
};
constexpr int kNumPadFaces = static_cast<int>(sizeof(kPadFaces) / sizeof(kPadFaces[0]));
} // namespace

class Knob : public CControl {
public:
    Knob(const CRect& size, EditController* controller, ParamID id,
         const std::string& label, CColor accent)
    : CControl(size, nullptr, static_cast<int32_t>(id))
    , controller_(controller)
    , id_(id)
    , label_(label)
    , accent_(accent) {
        setMin(0.f);
        setMax(1.f);
        bind(id);
    }

    CLASS_METHODS_NOCOPY(Knob, CControl)

    void bind(ParamID id) {
        id_ = id;
        const float def = static_cast<float>(plainToNormalized(id_, paramInfo(id_).defaultPlain));
        suppressNotify_ = true;
        setDefaultValue(def);
        setValue(controller_ ? static_cast<float>(controller_->getParamNormalized(id_)) : def);
        suppressNotify_ = false;
        invalid();
    }

    void rebindPad(int pad) {
        if (isPadParam(id_)) bind(padParam(pad, paramIndex(id_)));
    }

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        const CCoord cx = (r.left + r.right) * 0.5f;
        const CCoord topLabel = r.top + 1;
        const CCoord bottomLabel = r.bottom - 14;
        const CCoord cy = (topLabel + 14 + bottomLabel) * 0.5f;
        const CCoord radius = std::min((bottomLabel - topLabel - 14) * 0.5f - 2.f,
                                       r.getWidth() * 0.34f);

        context->setFillColor(kPanel);
        context->drawRect(r, kDrawFilled);

        context->setFont(fontLabel);
        context->setFontColor(kDimText);
        context->drawString(label_.c_str(), CRect(r.left, topLabel, r.right, topLabel + 14), kCenterText);

        drawArcPoly(context, cx, cy, radius, 135.f, 405.f, kTrack, 3.f);
        const float t = std::clamp(getValue(), 0.f, 1.f);
        if (t > 0.001f) {
            drawArcPoly(context, cx, cy, radius, 135.f, 135.f + 270.f * t, accent_, 3.f,
                        std::max(2, static_cast<int>(40.f * t)));
        }
        const float angle = (135.f + 270.f * t) * kPi / 180.f;
        strokePoly(context,
                   {{cx + radius * 0.25f * std::cos(angle), cy + radius * 0.25f * std::sin(angle)},
                    {cx + radius * 0.85f * std::cos(angle), cy + radius * 0.85f * std::sin(angle)}},
                   kText, 2.f);
        const CRect knobCenter(cx - 3, cy - 3, cx + 3, cy + 3);
        context->setFillColor(kText);
        context->drawEllipse(knobCenter, kDrawFilled);

        const double plain = normalizedToPlain(id_, static_cast<double>(t));
        const std::string valueText = formatParamValue(id_, plain);
        context->setFont(fontValue);
        context->setFontColor(kText);
        context->drawString(valueText.c_str(), CRect(r.left, bottomLabel, r.right, bottomLabel + 13), kCenterText);

        if (isEditing()) {
            context->setFrameColor(accent_);
            context->setLineWidth(1.f);
            context->drawRect(r, kDrawStroked);
        }
    }

    void onMouseDownEvent(MouseDownEvent& event) override {
        if (event.buttonState.isLeft()) {
            if (!isEditing()) beginEdit();
            dragStartY_ = event.mousePosition.y;
            dragStartValue_ = getValue();
            event.consumed = true;
        } else if (event.buttonState.isRight()) {
            resetToDefault();
            event.consumed = true;
        }
    }

    void onMouseMoveEvent(MouseMoveEvent& event) override {
        if (isEditing() && event.buttonState.has(MouseButton::Left)) {
            const CCoord sensitivity = event.modifiers.is(ModifierKey::Shift) ? 600.f : 140.f;
            const float delta = static_cast<float>((dragStartY_ - event.mousePosition.y) / sensitivity);
            setValue(std::clamp(dragStartValue_ + delta, 0.f, 1.f));
            valueChanged();
            invalid();
            event.consumed = true;
        }
    }

    void onMouseUpEvent(MouseUpEvent& event) override {
        if (isEditing()) {
            endEdit();
            event.consumed = true;
        }
    }

    void onMouseCancelEvent(MouseCancelEvent& event) override {
        if (isEditing()) {
            suppressNotify_ = true;
            setValue(dragStartValue_);
            suppressNotify_ = false;
            valueChanged();
            endEdit();
            event.consumed = true;
        }
    }

    void onMouseWheelEvent(MouseWheelEvent& event) override {
        const float newValue =
            std::clamp(getValue() + static_cast<float>(event.deltaY) * 0.01f, 0.f, 1.f);
        if (!isEditing()) beginEdit();
        setValue(newValue);
        valueChanged();
        if (!isEditing()) endEdit();
        invalid();
        event.consumed = true;
    }

    void beginEdit() override {
        CControl::beginEdit();
        if (controller_) controller_->beginEdit(id_);
    }

    void endEdit() override {
        if (controller_) controller_->endEdit(id_);
        CControl::endEdit();
    }

    void valueChanged() override {
        if (suppressNotify_) return;
        if (controller_) {
            controller_->setParamNormalized(id_, getValue());
            controller_->performEdit(id_, getValue());
        }
    }

    void resetToDefault() {
        if (!isEditing()) beginEdit();
        suppressNotify_ = true;
        setValue(getDefaultValue());
        suppressNotify_ = false;
        valueChanged();
        if (isEditing()) endEdit();
        invalid();
    }

    void syncFromController() {
        if (!controller_ || isEditing()) return;
        const float norm = static_cast<float>(controller_->getParamNormalized(id_));
        if (std::abs(norm - getValue()) > 1e-5f) {
            suppressNotify_ = true;
            setValue(norm);
            suppressNotify_ = false;
            setDirty(true);
        }
    }

private:
    EditController* controller_;
    ParamID id_;
    std::string label_;
    CColor accent_;
    CCoord dragStartY_ = 0.f;
    float dragStartValue_ = 0.f;
    bool suppressNotify_ = false;
};

class ChoiceButton : public CControl {
public:
    ChoiceButton(const CRect& size, EditController* controller, ParamID id,
                 int valueIndex, const std::string& label, CColor accent)
    : CControl(size, nullptr, static_cast<int32_t>(id))
    , controller_(controller)
    , id_(id)
    , valueIndex_(valueIndex)
    , label_(label)
    , accent_(accent) {
        bind(id);
    }

    CLASS_METHODS_NOCOPY(ChoiceButton, CControl)

    void bind(ParamID id) {
        id_ = id;
        setValueNormalized(controller_
            ? static_cast<float>(controller_->getParamNormalized(id_))
            : static_cast<float>(plainToNormalized(id_, valueIndex_)));
        invalid();
    }

    void rebindPad(int pad) {
        if (isPadParam(id_)) bind(padParam(pad, paramIndex(id_)));
    }

    void draw(CDrawContext* context) override {
        const bool selected =
            static_cast<int>(std::lround(normalizedToPlain(id_, getValueNormalized()))) == valueIndex_;

        const CRect r = getViewSize();
        context->setFillColor(selected ? accent_ : CColor(38, 38, 48));
        context->drawRect(r, kDrawFilled);
        context->setFrameColor(selected ? kText : kPanelBorder);
        context->setLineWidth(1.f);
        context->drawRect(r, kDrawStroked);
        context->setFont(fontLabel);
        context->setFontColor(selected ? CColor(14, 14, 20) : kText);
        context->drawString(label_.c_str(), r, kCenterText);
    }

    void onMouseDownEvent(MouseDownEvent& event) override {
        if (!event.buttonState.isLeft()) return;
        const float norm = static_cast<float>(plainToNormalized(id_, valueIndex_));
        if (controller_) {
            controller_->beginEdit(id_);
            controller_->setParamNormalized(id_, norm);
            controller_->performEdit(id_, norm);
            controller_->endEdit(id_);
        }
        setValueNormalized(norm);
        invalid();
        if (getParentView()) getParentView()->invalid();
        event.consumed = true;
    }

    void syncFromController() {
        if (!controller_) return;
        const float norm = static_cast<float>(controller_->getParamNormalized(id_));
        if (std::abs(norm - getValueNormalized()) > 1e-5f) {
            setValueNormalized(norm);
            setDirty(true);
        }
    }

private:
    EditController* controller_;
    ParamID id_;
    int valueIndex_;
    std::string label_;
    CColor accent_;
};

class PadGrid : public CView {
public:
    PadGrid(const CRect& size, std::function<void(int, float)> onSelect)
    : CView(size), onSelect_(std::move(onSelect)) {
        for (int i = 0; i < kNumPadFaces; ++i) {
            faces_[static_cast<size_t>(i)] =
                VSTGUI::owned(new CBitmap(CResourceDescription(kPadFaces[i].fileName)));
        }
    }

    CLASS_METHODS_NOCOPY(PadGrid, CView)

    void setSelected(int pad) {
        if (selected_ != pad) {
            selected_ = pad;
            invalid();
        }
    }

    void setActivityMask(uint16_t mask) {
        if (activityMask_ == mask) return;
        activityMask_ = mask;
        invalid();
    }

    // Each parameter carries four 4-bit per-pad trigger counters. Every trigger
    // changes its pad's nibble, so retriggers are detected even while the pad is
    // still lit. Counters only ever increase, so a change means a new trigger.
    void setTriggerCounters(const std::array<uint16_t, kNumTriggerParams>& packed) {
        if (!triggerCountersValid_) {
            triggerCounters_ = packed;
            triggerCountersValid_ = true;
            return;
        }
        uint16_t triggered = 0;
        for (int g = 0; g < kNumTriggerParams; ++g) {
            const uint16_t before = triggerCounters_[static_cast<size_t>(g)];
            const uint16_t now = packed[static_cast<size_t>(g)];
            if (before == now) continue;
            for (int slot = 0; slot < kTriggerPadsPerParam; ++slot) {
                const int shift = slot * 4;
                if (((before >> shift) & 0x0Fu) != ((now >> shift) & 0x0Fu)) {
                    const int pad = g * kTriggerPadsPerParam + slot;
                    triggered = static_cast<uint16_t>(triggered | (1u << pad));
                }
            }
            triggerCounters_[static_cast<size_t>(g)] = now;
        }
        for (int i = 0; i < kNumPads; ++i) {
            if ((triggered & (1u << i)) != 0) startAnimation(i);
        }
    }

    void flash(int pad) {
        flashPad_ = pad;
        flashTicks_ = 8;
        startAnimation(pad);
        invalid();
    }

    void tick() {
        bool redraw = false;
        if (flashTicks_ > 0) {
            if (--flashTicks_ == 0) flashPad_ = -1;
            redraw = true;
        }
        for (int i = 0; i < kNumPads; ++i) {
            auto& state = animation_[static_cast<size_t>(i)];
            if (!state.playing) continue;
            if (state.frame + 1 >= faceForPad(i).frames) {
                state = PadAnimation{}; // finished: back to the rest frame
            } else {
                ++state.frame;
            }
            redraw = true;
        }
        if (redraw) invalid();
    }

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        context->setFillColor(kPanel);
        context->drawRect(r, kDrawFilled);
        context->setFrameColor(kPanelBorder);
        context->setLineWidth(1.f);
        context->drawRect(r, kDrawStroked);

        for (int i = 0; i < kNumPads; ++i) {
            const CRect cell = padRect(i);
            const bool selected = i == selected_;
            const bool flashing = i == flashPad_ && flashTicks_ > 0;
            const bool sounding = (activityMask_ & (1u << i)) != 0;
            const bool lit = selected || flashing || sounding;
            const CColor accent = selected ? kTransientAccent
                                           : (sounding ? kBodyAccent : kAccent);

            context->setFillColor(selected ? kTransientAccent
                                           : (sounding ? kBodyAccent
                                                       : (flashing ? kAccent : kPadIdle)));
            context->drawRect(cell, kDrawFilled);

            const int faceIndex = i % kNumPadFaces;
            const PadFace& face = kPadFaces[faceIndex];
            CBitmap* bitmap = faces_[static_cast<size_t>(faceIndex)];
            const bool hasFace = bitmap != nullptr && bitmap->isLoaded();
            if (hasFace) {
                const auto& state = animation_[static_cast<size_t>(i)];
                const int frame = state.playing ? state.frame : 0;
                const int col = frame % face.framesPerRow;
                const int row = frame / face.framesPerRow;
                const CPoint source(col * kFaceWidth, row * kFaceHeight);
                // The Win32/D2D backend draws bitmaps at natural pixel size and
                // ignores the dest rect size, so scale the 2x frame down onto the
                // cell with a draw transform.
                const CGraphicsTransform transform =
                    CGraphicsTransform()
                        .scale(cell.getWidth() / kFaceWidth, cell.getHeight() / kFaceHeight)
                        .translate(cell.left, cell.top);
                {
                    CDrawContext::Transform transformGuard(*context, transform);
                    context->drawBitmap(bitmap, CRect(0, 0, kFaceWidth, kFaceHeight), source);
                }
                if (lit) {
                    // Tint the artwork with the state color, like the plain pads.
                    context->setFillColor(CColor(accent.red, accent.green, accent.blue, 110));
                    context->drawRect(cell, kDrawFilled);
                }
            }

            context->setFrameColor(lit ? (hasFace ? accent : kText) : kPanelBorder);
            context->setLineWidth(lit ? 2.f : 1.f);
            context->drawRect(cell, kDrawStroked);

            char label[16];
            std::snprintf(label, sizeof(label), "PAD %d", i + 1);
            char note[24];
            std::snprintf(note, sizeof(note), "NOTE %d", kPadBaseNote + i);

            const CRect labelRect(cell.left, cell.top + 8, cell.right, cell.top + 28);
            const CRect noteRect(cell.left, cell.top + 28, cell.right, cell.top + 42);
            if (hasFace) {
                // White text with a dark drop shadow stays readable over the artwork.
                const CColor shadow(8, 8, 12, 190);
                context->setFont(fontPad);
                context->setFontColor(shadow);
                context->drawString(label, CRect(labelRect.left + 1, labelRect.top + 1,
                                                 labelRect.right + 1, labelRect.bottom + 1), kCenterText);
                context->setFontColor(kText);
                context->drawString(label, labelRect, kCenterText);

                context->setFont(fontPadSmall);
                context->setFontColor(shadow);
                context->drawString(note, CRect(noteRect.left + 1, noteRect.top + 1,
                                                noteRect.right + 1, noteRect.bottom + 1), kCenterText);
                context->setFontColor(CColor(222, 222, 234));
                context->drawString(note, noteRect, kCenterText);
            } else {
                context->setFont(fontPad);
                context->setFontColor(lit ? CColor(13, 13, 18) : kText);
                context->drawString(label, labelRect, kCenterText);
                context->setFont(fontPadSmall);
                context->setFontColor(lit ? CColor(13, 13, 18) : kDimText);
                context->drawString(note, noteRect, kCenterText);
            }
        }

        char footer[80];
        std::snprintf(footer, sizeof(footer), "EDITING PAD %d  -  MIDI NOTES %d..%d",
                      selected_ + 1, kPadBaseNote, kPadBaseNote + kNumPads - 1);
        context->setFont(fontSection);
        context->setFontColor(kDimText);
        context->drawString(footer, CRect(r.left + 8, r.bottom - 20, r.right - 8, r.bottom - 4), kLeftText);
    }

    void onMouseDownEvent(MouseDownEvent& event) override {
        if (!event.buttonState.isLeft()) return;
        for (int i = 0; i < kNumPads; ++i) {
            const CRect cell = padRect(i);
            if (rectContains(cell, event.mousePosition)) {
                selected_ = i;
                const float relative = static_cast<float>(
                    (event.mousePosition.y - cell.top) / std::max<CCoord>(1.0, cell.getHeight()));
                const float velocity = 0.35f + 0.65f * std::clamp(relative, 0.f, 1.f);
                flash(i);
                if (onSelect_) onSelect_(i, velocity);
                event.consumed = true;
                return;
            }
        }
    }

private:
    struct PadAnimation {
        int frame = 0;
        bool playing = false;
    };

    static const PadFace& faceForPad(int pad) {
        return kPadFaces[static_cast<size_t>(pad % kNumPadFaces)];
    }

    void startAnimation(int pad) {
        if (pad < 0 || pad >= kNumPads) return;
        if (faceForPad(pad).frames <= 1) return; // static faces do not animate
        animation_[static_cast<size_t>(pad)] = PadAnimation{0, true};
        invalid();
    }

    CRect padRect(int i) const {
        const CRect r = getViewSize();
        const CCoord gap = 8;
        const CCoord footer = 24;
        const CCoord cellW = (r.getWidth() - 3 * gap) / 4;
        const CCoord cellH = (r.getHeight() - footer - 3 * gap) / 4;
        const int col = i % 4;
        const int row = 3 - i / 4; // pad 1 bottom-left, pad 16 top-right
        const CCoord x = r.left + col * (cellW + gap);
        const CCoord y = r.top + row * (cellH + gap);
        return CRect(x, y, x + cellW, y + cellH);
    }

    int selected_ = 0;
    int flashPad_ = -1;
    int flashTicks_ = 0;
    uint16_t activityMask_ = 0;
    std::array<uint16_t, kNumTriggerParams> triggerCounters_{};
    bool triggerCountersValid_ = false;
    std::array<SharedPointer<CBitmap>, kNumPadFaces> faces_{};
    std::array<PadAnimation, kNumPads> animation_{};
    std::function<void(int, float)> onSelect_;
};

class BackgroundView : public CView {
public:
    BackgroundView(const CRect& size) : CView(size) { setMouseEnabled(false); }

    CLASS_METHODS_NOCOPY(BackgroundView, CView)

    void draw(CDrawContext* context) override {
        const CRect r = getViewSize();
        context->setFillColor(kBackground);
        context->drawRect(r, kDrawFilled);

        context->setFont(fontTitle);
        context->setFontColor(kText);
        context->drawString("BOOTYBLASTER", CRect(20, 8, 300, 40), kLeftText);
        context->setFont(fontLabel);
        context->setFontColor(kDimText);
        context->drawString("16-PAD DRUM SYNTHESIZER  /  BODY + INDEPENDENT TRANSIENT",
                            CRect(206, 20, 800, 38), kLeftText);
        context->drawString("Drag knobs vertically (Shift = fine, right-click = reset)",
                            CRect(680, 20, 1064, 38), kRightText);

        const CRect padsPanel(16, 62, 464, 744);
        const CRect bodyPanel(474, 62, 1064, 280);
        const CRect transientPanel(474, 290, 1064, 520);
        const CRect hotPanel(474, 530, 1064, 744);

        auto panel = [&](const CRect& pr, const char* title, CColor accent) {
            context->setFillColor(kPanel);
            context->drawRect(pr, kDrawFilled);
            context->setFrameColor(kPanelBorder);
            context->setLineWidth(1.f);
            context->drawRect(pr, kDrawStroked);
            context->setFont(fontSection);
            context->setFontColor(accent);
            context->drawString(title, CRect(pr.left + 10, pr.top + 5, pr.right - 10, pr.top + 22), kLeftText);
        };
        panel(padsPanel, "PADS", kAccent);
        panel(bodyPanel, "BODY OSCILLATOR", kBodyAccent);
        panel(transientPanel, "TRANSIENT GENERATOR  (INDEPENDENT)", kTransientAccent);
        panel(hotPanel, "HOT SAUCE", kHotSauce);

        context->setFont(fontLabel);
        context->setFontColor(kDimText);
        context->drawString("OSC SHAPE", CRect(486, 90, 620, 106), kLeftText);
        context->drawString("OSC SHAPE", CRect(486, 318, 620, 334), kLeftText);
        context->drawString("NOISE TYPE", CRect(486, 362, 620, 378), kLeftText);

        context->setFont(fontBig);
        context->setFontColor(kHotSauce);
        context->drawString("ULTRA LIMIT CLIP", CRect(770, 560, 1050, 584), kLeftText);
        context->setFont(fontLabel);
        context->setFontColor(kDimText);
        context->drawString("Folds the mix back on itself and", CRect(770, 590, 1050, 608), kLeftText);
        context->drawString("pins the result to the ceiling.", CRect(770, 608, 1050, 626), kLeftText);
        context->drawString("0 % = clean bypass", CRect(770, 636, 1050, 654), kLeftText);
        context->drawString("100 % = limit of destruction", CRect(770, 654, 1050, 672), kLeftText);

        context->setFont(fontLabel);
        context->setFontColor(kDimText);
        context->drawString("Click a pad to play it and edit it (click height = velocity).",
                            CRect(26, 664, 454, 682), kLeftText);
        context->drawString("MIDI notes 36-51 also trigger the pads. Mod wheel = Hot Sauce.",
                            CRect(26, 682, 454, 700), kLeftText);
        context->drawString("Animated cat pads play once each time the pad is triggered.",
                            CRect(26, 700, 454, 718), kLeftText);
    }
};

} // namespace bbeditor

using namespace bbeditor;

BootyBlasterEditor::BootyBlasterEditor(void* controllerPtr)
: VSTGUIEditor(controllerPtr, new ViewRect(0, 0, kEditorWidth, kEditorHeight)) {
    setIdleRate(50);
}

BootyBlasterEditor::~BootyBlasterEditor() {
    knobs_.clear();
    choiceButtons_.clear();
    padGrid_ = nullptr;
}

bool PLUGIN_API BootyBlasterEditor::open(void* parent, const PlatformType& platformType) {
    frame = new CFrame(CRect(0, 0, kEditorWidth, kEditorHeight), this);
    buildUI();
    frame->open(parent, platformType);
    return true;
}

void PLUGIN_API BootyBlasterEditor::close() {
    knobs_.clear();
    choiceButtons_.clear();
    padGrid_ = nullptr;
    if (frame) {
        frame->forget();
        frame = nullptr;
    }
}

CMessageResult BootyBlasterEditor::notify(CBaseObject* sender, const char* message) {
    if (message == CVSTGUITimer::kMsgTimer) {
        if (frame) {
            frame->idle();
            refreshControls();
        }
        return kMessageNotified;
    }
    return VSTGUIEditor::notify(sender, message);
}

void BootyBlasterEditor::buildUI() {
    if (!frame) return;

    frame->addView(new BackgroundView(CRect(0, 0, kEditorWidth, kEditorHeight)));

    padGrid_ = new PadGrid(CRect(26, 82, 454, 506), [this](int pad, float velocity) {
        selectPad(pad);
        previewPad(pad, velocity);
    });
    frame->addView(padGrid_);

    auto addKnob = [&](const CRect& rect, ParamID id, const char* label, CColor accent) {
        auto* knob = new Knob(rect, controller, id, label, accent);
        frame->addView(knob);
        knobs_.push_back(knob);
    };
    auto addChoice = [&](const CRect& rect, ParamID id, int index, const char* label, CColor accent) {
        auto* button = new ChoiceButton(rect, controller, id, index, label, accent);
        frame->addView(button);
        choiceButtons_.push_back(button);
    };

    // Pad FX + master.
    addKnob(CRect(30, 526, 170, 646), padParam(0, kFold), "Fold", kAccent);
    addKnob(CRect(170, 526, 310, 646), padParam(0, kCrush), "Crush", kAccent);
    addKnob(CRect(310, 526, 450, 646), pMasterVolume, "Master", kAccent);
    addKnob(CRect(494, 550, 754, 730), pHotSauce, "Hot Sauce", kHotSauce);

    // Body.
    static const char* const kShapeLabels[] = {"Sine", "Tri", "Saw", "Rev", "Sqr"};
    for (int i = 0; i < kNumShapes; ++i) {
        addChoice(CRect(486 + i * 56, 108, 486 + i * 56 + 52, 130),
                  padParam(0, kBShape), i, kShapeLabels[i], kBodyAccent);
    }
    addKnob(CRect(486, 140, 596, 270), padParam(0, kBPitch), "Pitch", kBodyAccent);
    addKnob(CRect(596, 140, 706, 270), padParam(0, kBSweep), "Sweep", kBodyAccent);
    addKnob(CRect(706, 140, 816, 270), padParam(0, kBDecay), "Decay", kBodyAccent);
    addKnob(CRect(816, 140, 926, 270), padParam(0, kBLevel), "Level", kBodyAccent);

    // Transient.
    for (int i = 0; i < kNumShapes; ++i) {
        addChoice(CRect(486 + i * 56, 336, 486 + i * 56 + 52, 358),
                  padParam(0, kTShape), i, kShapeLabels[i], kTransientAccent);
    }
    static const char* const kNoiseLabels[] = {"White", "Pink", "Brown"};
    for (int i = 0; i < kNumNoiseTypes; ++i) {
        addChoice(CRect(486 + i * 66, 380, 486 + i * 66 + 62, 402),
                  padParam(0, kTNoise), i, kNoiseLabels[i], kTransientAccent);
    }
    addKnob(CRect(486, 410, 590, 510), padParam(0, kTLength), "Length", kTransientAccent);
    addKnob(CRect(598, 410, 702, 510), padParam(0, kTPitch), "Pitch", kTransientAccent);
    addKnob(CRect(710, 410, 814, 510), padParam(0, kTMix), "Noise Mix", kTransientAccent);
    addKnob(CRect(822, 410, 926, 510), padParam(0, kTShaping), "Shaping", kTransientAccent);
    addKnob(CRect(934, 410, 1038, 510), padParam(0, kTLevel), "Level", kTransientAccent);

    refreshControls();
}

void BootyBlasterEditor::selectPad(int pad) {
    selectedPad_ = std::clamp(pad, 0, kNumPads - 1);
    if (padGrid_) padGrid_->setSelected(selectedPad_);
    for (auto* knob : knobs_) knob->rebindPad(selectedPad_);
    for (auto* button : choiceButtons_) button->rebindPad(selectedPad_);
}

void BootyBlasterEditor::previewPad(int pad, float velocity) {
    if (!controller) return;

    auto* component = static_cast<ComponentBase*>(controller);
    IMessage* message = component->allocateMessage();
    if (!message) return;

    message->setMessageID("BootyBlasterPadPreview");
    if (IAttributeList* attributes = message->getAttributes()) {
        attributes->setInt("pad", pad);
        attributes->setFloat("velocity", static_cast<double>(velocity));
    }

    component->sendMessage(message);
    message->release();
}

void BootyBlasterEditor::refreshControls() {
    if (!controller) return;
    for (auto* knob : knobs_) knob->syncFromController();
    for (auto* button : choiceButtons_) button->syncFromController();
    if (padGrid_) {
        const double activity = controller->getParamNormalized(pPadActivity);
        const auto mask = static_cast<uint16_t>(
            std::lround(normalizedToPlain(pPadActivity, activity)));
        std::array<uint16_t, kNumTriggerParams> triggers{};
        for (int g = 0; g < kNumTriggerParams; ++g) {
            const ParamID id = static_cast<ParamID>(pPadTrigger0 + g);
            const double norm = controller->getParamNormalized(id);
            triggers[static_cast<size_t>(g)] = static_cast<uint16_t>(
                std::lround(normalizedToPlain(id, norm)));
        }
        // Advance running animations first so a trigger detected below starts
        // on frame 0 and gets a full tick before it advances.
        padGrid_->tick();
        padGrid_->setActivityMask(mask);
        padGrid_->setTriggerCounters(triggers);
    }
}

} // namespace Vst
} // namespace Steinberg

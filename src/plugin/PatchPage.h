#pragma once

#include "LookAndFeel.h"
#include "core/Pedal.h"

namespace pilot::ui
{
// One effect slot: on/off, effect type, up to 9 knobs.
class SlotCard : public juce::Component, public juce::DragAndDropTarget, public juce::SettableTooltipClient
{
public:
    SlotCard (Pedal& pedal, int slot);
    void refresh (const PedalState& st, const std::vector<uint32_t>& choices);
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    // Drag an effect (by its card or its name) onto another slot to move it there.
    void mouseDrag (const juce::MouseEvent&) override;
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override { dropHover = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { dropHover = false; repaint(); }
    void itemDropped (const SourceDetails&) override;

private:
    struct Knob : juce::Component
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
        juce::Label name, value;
        Knob();
        void resized() override;
    };

    void chooseEffect();

    Pedal& pedal;
    const int slot;
    juce::TextButton onButton { "ON" }, effectButton, left { "<" }, right { ">" };
    std::array<std::unique_ptr<Knob>, numKnobs> knobs;
    std::vector<uint32_t> choices;
    uint32_t shownId = 0;
    bool on = false, hasPatch = false;
    bool refreshing = false;
    bool dropHover = false;
};

class DspMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    void set (float cost, bool unknown);
    void paint (juce::Graphics&) override;

private:
    float cost = 0;
    bool unknown = false;
};

// The current patch: choose it, rename it, save it, and edit its six slots.
class PatchPage : public juce::Component, public juce::DragAndDropContainer
{
public:
    explicit PatchPage (Pedal& pedal);
    void refresh (const PedalState& st);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void showPatchMenu();

    Pedal& pedal;
    juce::TextButton prev { "<" }, next { ">" }, patchButton, save { "Save to pedal" }, readNames { "Read all names" },
        reload { "Reload" }, lineSel { "Line Selector in 1" };
    juce::TextEditor name;
    DspMeter dsp;
    std::array<std::unique_ptr<SlotCard>, numSlots> slots;
    PedalState last;
    std::vector<uint32_t> choices;
};

// The effects one can put in a slot: what is installed on the pedal (in its own order), or every
// effect we know while the pedal has not been read.
std::vector<uint32_t> selectableEffects (const PedalState& st, const EffectDb& db);
} // namespace pilot::ui

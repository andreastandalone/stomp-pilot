#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace pilot::ui
{
// Colours of the Creative Sum family (dark panels, soft text), with this plugin's own accent.
namespace colours
{
inline const juce::Colour window { 0xff0c1017 };
inline const juce::Colour panel { 0xff10141c };
inline const juce::Colour control { 0xff1a202b };
inline const juce::Colour outline { 0xff2a3140 };
inline const juce::Colour separator { 0xff1c2230 };
inline const juce::Colour button { 0xff1f2633 };
inline const juce::Colour text { 0xffc9d1e0 };
inline const juce::Colour label { 0xff9aa3b5 };
inline const juce::Colour dim { 0xff7d879a };
inline const juce::Colour danger { 0xffff4d5e };
inline const juce::Colour accent { 0xff35d6a0 };
inline const juce::Colour accent2 { 0xff2fa8e8 };
inline const juce::Colour warning { 0xffffc04d };
} // namespace colours

juce::Font titleFont (float size);
juce::Font textFont (float size, bool bold = false);

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return textFont (13.0f); }
    juce::Font getPopupMenuFont() override { return textFont (13.5f); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return textFont (13.0f, true); }
    juce::Font getLabelFont (juce::Label&) override { return textFont (12.5f); }
    void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int w, int h) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
};

// A panel with a rounded border and an optional title, as used across the plugin.
void drawPanel (juce::Graphics&, juce::Rectangle<float>, const juce::String& title = {}, juce::Colour edge = colours::outline);
} // namespace pilot::ui

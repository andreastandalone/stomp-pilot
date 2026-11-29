#include "LookAndFeel.h"
#include <PilotResources.h>

namespace pilot::ui
{
namespace
{
juce::Typeface::Ptr typeface (const char* data, int size)
{
    return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
}

struct Faces
{
    juce::Typeface::Ptr title = typeface (PilotResources::OutfitSemiBold_ttf, PilotResources::OutfitSemiBold_ttfSize);
    juce::Typeface::Ptr regular = typeface (PilotResources::InterRegular_ttf, PilotResources::InterRegular_ttfSize);
    juce::Typeface::Ptr bold = typeface (PilotResources::InterSemiBold_ttf, PilotResources::InterSemiBold_ttfSize);
};

Faces& faces()
{
    static Faces f;
    return f;
}
} // namespace

juce::Font titleFont (float size) { return juce::Font (juce::FontOptions (faces().title).withHeight (size)); }
juce::Font textFont (float size, bool bold) { return juce::Font (juce::FontOptions (bold ? faces().bold : faces().regular).withHeight (size)); }

LookAndFeel::LookAndFeel()
{
    using namespace colours;
    setColour (juce::ResizableWindow::backgroundColourId, window);
    setColour (juce::TextButton::buttonColourId, button);
    setColour (juce::TextButton::buttonOnColourId, accent.withAlpha (0.25f));
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, accent);
    setColour (juce::ComboBox::backgroundColourId, control);
    setColour (juce::ComboBox::outlineColourId, outline);
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::arrowColourId, label);
    setColour (juce::PopupMenu::backgroundColourId, panel);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::headerTextColourId, accent);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.2f));
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::Label::textColourId, text);
    setColour (juce::TextEditor::backgroundColourId, control);
    setColour (juce::TextEditor::outlineColourId, outline);
    setColour (juce::TextEditor::focusedOutlineColourId, accent);
    setColour (juce::TextEditor::textColourId, text);
    setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.3f));
    setColour (juce::CaretComponent::caretColourId, accent);
    setColour (juce::ListBox::backgroundColourId, panel);
    setColour (juce::ListBox::outlineColourId, outline);
    setColour (juce::ScrollBar::thumbColourId, outline);
    setColour (juce::Slider::textBoxTextColourId, text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ToggleButton::textColourId, text);
    setColour (juce::ToggleButton::tickColourId, accent);
    setColour (juce::ToggleButton::tickDisabledColourId, outline);
    setColour (juce::TooltipWindow::backgroundColourId, panel);
    setColour (juce::TooltipWindow::textColourId, text);
    setColour (juce::TooltipWindow::outlineColourId, outline);
    setColour (juce::AlertWindow::backgroundColourId, panel);
    setColour (juce::AlertWindow::textColourId, text);
    setColour (juce::AlertWindow::outlineColourId, outline);
}

juce::Typeface::Ptr LookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    return f.isBold() ? faces().bold : faces().regular;
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (3.0f);
    const float r = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float ring = juce::jmax (2.5f, r * 0.11f);
    const float angle = start + pos * (end - start);
    const float alpha = s.isEnabled() ? 1.0f : 0.35f;

    juce::Path track;
    track.addCentredArc (c.x, c.y, r - ring * 0.5f, r - ring * 0.5f, 0.0f, start, end, true);
    g.setColour (colours::control.brighter (0.15f).withMultipliedAlpha (alpha));
    g.strokePath (track, juce::PathStrokeType (ring, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    if (pos > 0.001f)
    {
        juce::Path value;
        value.addCentredArc (c.x, c.y, r - ring * 0.5f, r - ring * 0.5f, 0.0f, start, angle, true);
        g.setGradientFill (juce::ColourGradient (colours::accent2.withMultipliedAlpha (alpha), c.x - r, c.y + r,
                                                 colours::accent.withMultipliedAlpha (alpha), c.x + r, c.y - r, false));
        g.strokePath (value, juce::PathStrokeType (ring, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    const float cap = (r - ring) * 0.78f;
    g.setColour (colours::button.withMultipliedAlpha (alpha));
    g.fillEllipse (c.x - cap, c.y - cap, cap * 2, cap * 2);
    g.setColour (colours::outline.withMultipliedAlpha (alpha));
    g.drawEllipse (c.x - cap, c.y - cap, cap * 2, cap * 2, 1.0f);
    juce::Path tick;
    tick.addRoundedRectangle (-1.25f, -cap * 0.92f, 2.5f, cap * 0.45f, 1.0f);
    g.setColour (colours::text.withMultipliedAlpha (alpha));
    g.fillPath (tick, juce::AffineTransform::rotation (angle).translated (c));
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& base, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto fill = b.getToggleState() ? findColour (juce::TextButton::buttonOnColourId) : base;
    if (down) fill = fill.brighter (0.15f);
    else if (over) fill = fill.brighter (0.07f);
    if (! b.isEnabled()) fill = fill.withMultipliedAlpha (0.5f);
    g.setColour (fill);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (b.getToggleState() ? colours::accent.withAlpha (0.7f) : colours::outline);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    auto c = b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
    g.setColour (b.isEnabled() ? c : c.withMultipliedAlpha (0.4f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 2), juce::Justification::centred, 1);
}

void LookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (box.findColour (juce::ComboBox::backgroundColourId).withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.5f));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (box.hasKeyboardFocus (true) ? colours::accent.withAlpha (0.6f) : colours::outline);
    g.drawRoundedRectangle (r, 5.0f, 1.0f);
    juce::Path arrow;
    const float ax = (float) w - 14.0f, ay = (float) h * 0.5f;
    arrow.addTriangle (ax - 4, ay - 2, ax + 4, ay - 2, ax, ay + 3);
    g.setColour (colours::label);
    g.fillPath (arrow);
}

void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    g.fillAll (colours::panel);
    g.setColour (colours::outline);
    g.drawRect (0, 0, w, h);
}

juce::Rectangle<int> LookAndFeel::getTooltipBounds (const juce::String& text, juce::Point<int> pos, juce::Rectangle<int> area)
{
    juce::AttributedString s;
    s.append (text, textFont (13.0f), colours::text);
    juce::TextLayout tl;
    tl.createLayoutWithBalancedLineLengths (s, 300.0f);
    const int w = (int) tl.getWidth() + 18, h = (int) tl.getHeight() + 12;
    return juce::Rectangle<int> (pos.x > area.getCentreX() ? pos.x - (w + 12) : pos.x + 12,
                                 pos.y > area.getCentreY() ? pos.y - (h + 6) : pos.y + 6, w, h)
        .constrainedWithin (area);
}

void LookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    g.setColour (colours::panel);
    g.fillRoundedRectangle (0, 0, (float) w, (float) h, 5.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (0.5f, 0.5f, (float) w - 1, (float) h - 1, 5.0f, 1.0f);
    juce::AttributedString s;
    s.append (text, textFont (13.0f), colours::text);
    juce::TextLayout tl;
    tl.createLayoutWithBalancedLineLengths (s, 300.0f);
    tl.draw (g, juce::Rectangle<float> (9, 6, (float) w - 18, (float) h - 12));
}

void drawPanel (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title, juce::Colour edge)
{
    g.setColour (colours::panel.withAlpha (0.85f));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (edge);
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
    if (title.isNotEmpty())
    {
        g.setColour (colours::label);
        g.setFont (textFont (12.0f, true));
        g.drawText (title.toUpperCase(), r.reduced (12, 8).removeFromTop (16), juce::Justification::centredLeft);
    }
}
} // namespace pilot::ui

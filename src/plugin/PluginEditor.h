#pragma once

#include "LibraryPage.h"
#include "LookAndFeel.h"
#include "PatchPage.h"
#include "PluginProcessor.h"

class StompPilotEditor : public juce::AudioProcessorEditor, private pilot::Pedal::Listener, private juce::Timer
{
public:
    explicit StompPilotEditor (StompPilotProcessor&);
    ~StompPilotEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // For the snapshot tool: show a page without clicking.
    void showPage (int index);
    void refreshNow() { pedalChanged(); }

    static constexpr int baseWidth = 1180, baseHeight = 740;

private:
    struct Content : juce::Component
    {
        explicit Content (StompPilotEditor& e) : editor (e) {}
        void paint (juce::Graphics& g) override { editor.paintContent (g); }
        void resized() override { editor.layoutContent(); }
        StompPilotEditor& editor;
    };

    void pedalChanged() override;
    void timerCallback() override;
    void paintContent (juce::Graphics&);
    void layoutContent();
    juce::String noticeText() const;

    StompPilotProcessor& owner;
    pilot::Pedal& pedal;
    pilot::ui::LookAndFeel lnf;
    Content content { *this };
    pilot::ui::PatchPage patchPage;
    pilot::ui::LibraryPage libraryPage;
    juce::TextButton patchTab { "Patch" }, effectsTab { "Effects" }, connectButton { "Connect" };
    juce::ToggleButton recall { "Recall with project" };
    juce::TextButton useButton, notNowButton { "Not now" };
    juce::Rectangle<int> noticeArea;
    bool noticeShown = false;
    juce::TooltipWindow tooltips { this, 600 };
    pilot::PedalState last;
    int page = 0;
};

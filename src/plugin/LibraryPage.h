#pragma once

#include "LookAndFeel.h"
#include "core/Pedal.h"

namespace pilot::ui
{
// What is installed on the pedal, and adding to it: effect files, NAM captures, cabinet IRs.
class LibraryPage : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    explicit LibraryPage (Pedal& pedal);
    ~LibraryPage() override;
    void refresh (const PedalState& st);
    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragging = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragging = false; repaint(); }

private:
    struct InstalledModel;
    struct RemovedModel;
    struct CommunityModel;
    struct CommunityEffect { juce::String file, name, category, credit; int bytes = 0; uint32_t id = 0; };

    void addFile (const juce::File& f);
    void pickFile (const juce::String& patterns, const juce::String& title);
    void removeSelected();
    void putBackSelected();
    std::vector<InstalledEffect> selectedInstalled() const;
    std::vector<RemovedEffect> selectedRemoved() const;
    juce::String usageText (uint32_t effectId, bool longForm) const;
    void installCommunity();
    void loadCommunityIndex();
    bool backupExists() const;
    void withBackupCheck (std::function<void()> action);

    Pedal& pedal;
    PedalState last;
    std::vector<CommunityEffect> community;
    std::vector<RemovedEffect> removed;

    std::unique_ptr<InstalledModel> installedModel;
    std::unique_ptr<RemovedModel> removedModel;
    std::unique_ptr<CommunityModel> communityModel;
    juce::ListBox installed, removedList, available;
    juce::Label usage, about;
    juce::TextButton removeButton { "Remove from pedal" }, rescan { "Read again" }, backup { "Back up pedal" },
        addZdl { "Effect file (.ZDL)" }, addNam { "NAM capture (.nam)" }, addCab { "Cabinet IR (.wav)" },
        installButton { "Install on pedal" }, openBackups { "Open backups" }, putBackButton { "Put back on pedal" };
    juce::TextEditor shortName;
    juce::ToggleButton eco { "Eco NAM (uses less DSP)" };
    std::unique_ptr<juce::FileChooser> chooser;
    bool dragging = false;
    juce::Rectangle<int> storageArea, dropArea, installedArea, removedArea, addArea, communityArea;
};
} // namespace pilot::ui

#include "LibraryPage.h"

namespace pilot::ui
{
namespace
{
juce::String kindOf (const std::optional<EffectInfo>& e)
{
    if (! e) return "unknown";
    if (e->namSlot) return "NAM";
    if (e->cabSlot) return "Cab IR";
    return e->stock ? "stock" : "custom";
}

void paintRow (juce::Graphics& g, int w, int h, bool selected, const juce::String& name, const juce::String& middle,
               const juce::String& right, juce::Colour tag)
{
    if (selected)
    {
        g.setColour (colours::accent.withAlpha (0.18f));
        g.fillRect (0, 0, w, h);
    }
    g.setColour (colours::text);
    g.setFont (textFont (13.0f, true));
    const int c1 = w * 36 / 100, c2 = w * 78 / 100;
    g.drawText (name, 10, 0, c1 - 14, h, juce::Justification::centredLeft);
    g.setColour (colours::label);
    g.setFont (textFont (12.0f));
    g.drawText (middle, c1, 0, c2 - c1 - 6, h, juce::Justification::centredLeft);
    g.setColour (tag);
    g.drawText (right, c2, 0, w - c2 - 10, h, juce::Justification::centredRight);
    g.setColour (colours::separator);
    g.drawHorizontalLine (h - 1, 0, (float) w);
}
} // namespace

struct LibraryPage::InstalledModel : juce::ListBoxModel
{
    explicit InstalledModel (LibraryPage& p) : page (p) {}
    int getNumRows() override { return (int) page.last.effects.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= getNumRows()) return;
        const auto& e = page.last.effects[(size_t) row];
        const auto info = page.pedal.effects().find (e.id);
        const auto kind = kindOf (info);
        paintRow (g, w, h, selected, info ? info->name : e.file,
                  (info ? info->category : juce::String ("?")) + juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  ")) + page.usageText (e.id, false),
                  kind + "  " + juce::String (PedalFiles::blocksFor (e.size)) + " bl.",
                  kind == "stock" ? colours::dim : colours::accent);
    }
    void selectedRowsChanged (int) override { page.refresh (page.last); }
    juce::String getTooltipForRow (int row) override
    {
        if (row < 0 || row >= getNumRows()) return {};
        const auto& e = page.last.effects[(size_t) row];
        return e.file + ", " + juce::String (e.size) + " bytes, version " + e.version + (e.listed ? "" : " (not in the effect list)");
    }
    LibraryPage& page;
};

struct LibraryPage::RemovedModel : juce::ListBoxModel
{
    explicit RemovedModel (LibraryPage& p) : page (p) {}
    int getNumRows() override { return (int) page.removed.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= getNumRows()) return;
        const auto& r = page.removed[(size_t) row];
        paintRow (g, w, h, selected, r.name,
                  r.category + juce::String (juce::CharPointer_UTF8 ("  \xc2\xb7  ")) + page.usageText (r.id, false),
                  juce::String (r.blocks) + " bl.", colours::dim);
    }
    void selectedRowsChanged (int) override { page.refresh (page.last); }
    juce::String getTooltipForRow (int row) override
    {
        if (row < 0 || row >= getNumRows()) return {};
        return page.removed[(size_t) row].file.getFullPathName();
    }
    LibraryPage& page;
};

struct LibraryPage::CommunityModel : juce::ListBoxModel
{
    explicit CommunityModel (LibraryPage& p) : page (p) {}
    int getNumRows() override { return (int) page.community.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= getNumRows()) return;
        const auto& c = page.community[(size_t) row];
        bool onPedal = false;
        for (auto& e : page.last.effects)
            onPedal = onPedal || e.file.equalsIgnoreCase (c.file);
        paintRow (g, w, h, selected, c.name, c.category, onPedal ? "on pedal" : juce::String (PedalFiles::blocksFor ((uint32_t) c.bytes)) + " bl.",
                  onPedal ? colours::accent : colours::dim);
    }
    void selectedRowsChanged (int) override { page.refresh (page.last); }
    juce::String getTooltipForRow (int row) override
    {
        if (row < 0 || row >= getNumRows()) return {};
        const auto& c = page.community[(size_t) row];
        return c.file + (c.credit.isNotEmpty() ? ", " + c.credit : juce::String());
    }
    LibraryPage& page;
};

LibraryPage::LibraryPage (Pedal& p) : pedal (p)
{
    installedModel = std::make_unique<InstalledModel> (*this);
    removedModel = std::make_unique<RemovedModel> (*this);
    communityModel = std::make_unique<CommunityModel> (*this);
    installed.setModel (installedModel.get());
    removedList.setModel (removedModel.get());
    available.setModel (communityModel.get());
    for (auto* l : { &installed, &removedList, &available })
    {
        l->setRowHeight (26);
        l->setColour (juce::ListBox::backgroundColourId, colours::panel);
        addAndMakeVisible (*l);
    }

    removeButton.setTooltip ("Removes the selected effect from the pedal. A copy goes to the backup folder, so you can put it back.");
    removeButton.onClick = [this] { removeSelected(); };
    putBackButton.setTooltip ("Installs the selected effect again, in the place it had in the pedal's effect list.");
    putBackButton.onClick = [this] { putBackSelected(); };
    usage.setFont (textFont (12.0f));
    usage.setColour (juce::Label::textColourId, colours::label);
    usage.setJustificationType (juce::Justification::centredLeft);
    usage.setMinimumHorizontalScale (1.0f);
    rescan.setTooltip ("Reads the list of effects on the pedal again.");
    rescan.onClick = [this] { pedal.scanEffects(); };
    backup.setTooltip ("Copies every file and all 50 patches from the pedal to your computer. Do this before installing or removing effects.");
    backup.onClick = [this] { pedal.backupAll(); };
    openBackups.setTooltip ("Shows the backup folder in the Finder.");
    openBackups.onClick = [this] { pedal.backupDir().createDirectory(); pedal.backupDir().revealToUser(); };
    addZdl.setTooltip ("Installs an effect file (.ZDL) on the pedal.");
    addZdl.onClick = [this] { pickFile ("*.zdl;*.ZDL", "Choose an effect file"); };
    addNam.setTooltip ("Turns a NAM capture (A2 Lite, 44.1 or 48 kHz) into an effect and installs it. It uses most of the pedal's DSP: one per patch.");
    addNam.onClick = [this] { pickFile ("*.nam", "Choose a NAM capture"); };
    addCab.setTooltip ("Turns a cabinet impulse response (.wav, 44.1 or 48 kHz) into an effect and installs it.");
    addCab.onClick = [this] { pickFile ("*.wav", "Choose a cabinet IR"); };
    installButton.setTooltip ("Installs the selected community effect on the pedal.");
    installButton.onClick = [this] { installCommunity(); };
    shortName.setTooltip ("Sets the name the pedal shows for a NAM capture or cabinet (up to 8 letters). Empty: taken from the file name.");
    shortName.setTextToShowWhenEmpty ("name on the pedal", colours::dim);
    shortName.setInputRestrictions (8, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_");
    eco.setTooltip ("Builds the NAM capture with the lighter engine: a bit less detail, more room for other effects.");
    for (auto* c : std::initializer_list<juce::Component*> { &removeButton, &putBackButton, &usage, &rescan, &backup, &openBackups, &addZdl, &addNam, &addCab,
                                                              &installButton, &shortName, &eco })
        addAndMakeVisible (c);
    loadCommunityIndex();
}

LibraryPage::~LibraryPage()
{
    installed.setModel (nullptr);
    removedList.setModel (nullptr);
    available.setModel (nullptr);
}

void LibraryPage::loadCommunityIndex()
{
    const auto dist = pedal.toolkit().getChildFile ("dist");
    const auto index = juce::JSON::parse (dist.getChildFile ("index.json"));
    if (auto* list = index["effects"].getArray())
        for (auto& v : *list)
        {
            CommunityEffect c;
            c.file = v["file"].toString();
            c.name = v["name"].toString();
            c.bytes = v["bytes"];
            c.id = patchEffectId ((int) v["fxid"], (int) v["gid"]);
            const auto info = pedal.effects().find (c.id);
            c.category = info ? info->category : categoryName (v["gid"]);
            c.credit = info ? info->credit : juce::String();
            if (dist.getChildFile (c.file).existsAsFile())
                community.push_back (c);
        }
    std::sort (community.begin(), community.end(), [] (auto& a, auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    available.updateContent();
}

void LibraryPage::refresh (const PedalState& st)
{
    bool listChanged = st.effects.size() != last.effects.size() || st.filesKnown != last.filesKnown;
    for (size_t i = 0; ! listChanged && i < st.effects.size(); ++i)
        listChanged = ! st.effects[i].file.equalsIgnoreCase (last.effects[i].file);
    last = st;
    if (listChanged)
    {
        const auto keep = removedList.getSelectedRow() >= 0 && removedList.getSelectedRow() < (int) removed.size()
                              ? removed[(size_t) removedList.getSelectedRow()].file : juce::File();
        removed = pedal.removedEffects (st);
        removedList.setVisible (! removed.empty()); // the panel shows a hint instead
        installed.updateContent();
        removedList.updateContent();
        available.updateContent();
        removedList.deselectAllRows();
        for (size_t i = 0; i < removed.size(); ++i)
            if (removed[i].file == keep)
                removedList.selectRow ((int) i, true, true);
    }
    installed.repaint();
    removedList.repaint();
    available.repaint();
    const bool idle = st.connected && st.busy.isEmpty();
    const int row = installed.getSelectedRow();
    const bool hasRow = row >= 0 && row < (int) st.effects.size();
    removeButton.setEnabled (idle && hasRow && st.effects[(size_t) row].listed);
    usage.setText (hasRow ? usageText (st.effects[(size_t) row].id, true) : juce::String ("Select an effect to see which patches use it."),
                   juce::dontSendNotification);
    const int rrow = removedList.getSelectedRow();
    putBackButton.setEnabled (idle && st.filesKnown && rrow >= 0 && rrow < (int) removed.size());
    installButton.setEnabled (idle && available.getSelectedRow() >= 0);
    for (auto* b : { &rescan, &backup, &addZdl, &addNam, &addCab })
        b->setEnabled (idle);
    repaint();
}

bool LibraryPage::backupExists() const
{
    for (auto& d : pedal.backupDir().findChildFiles (juce::File::findDirectories, false))
        if (d.getChildFile ("Patches.syx").existsAsFile())
            return true;
    return false;
}

void LibraryPage::withBackupCheck (std::function<void()> action)
{
    if (backupExists())
    {
        action();
        return;
    }
    auto options = juce::MessageBoxOptions::makeOptionsYesNoCancel (
        juce::MessageBoxIconType::WarningIcon, "Back up the pedal first?",
        "There is no backup of this pedal yet. A backup copies every effect and patch to your computer (it takes a few minutes), "
        "so anything can be put back.",
        "Back up, then continue", "Continue without backup", "Cancel", this);
    juce::AlertWindow::showAsync (options, [this, action] (int r) {
        if (r == 1)
        {
            pedal.backupAll();
            action(); // queued after the backup
        }
        else if (r == 2)
            action();
    });
}

void LibraryPage::pickFile (const juce::String& patterns, const juce::String& title)
{
    chooser = std::make_unique<juce::FileChooser> (title, juce::File::getSpecialLocation (juce::File::userHomeDirectory), patterns);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc) {
        if (fc.getResult().existsAsFile())
            addFile (fc.getResult());
    });
}

void LibraryPage::addFile (const juce::File& f)
{
    const auto ext = f.getFileExtension().toLowerCase();
    const auto name = shortName.getText().trim().isNotEmpty() ? shortName.getText().trim() : Converter::shortNameFrom (f.getFileName());
    if (ext == ".zdl")
        withBackupCheck ([this, f] { pedal.installEffectFile (f); });
    else if (ext == ".nam")
        withBackupCheck ([this, f, name] { pedal.installConverted (Converter::Kind::nam, f, name, eco.getToggleState()); });
    else if (ext == ".wav")
        withBackupCheck ([this, f, name] { pedal.installConverted (Converter::Kind::cab, f, name, false); });
}

juce::String LibraryPage::usageText (uint32_t effectId, bool longForm) const
{
    const auto patches = last.patchesUsing (effectId);
    if (! last.patchEffectsKnown() && patches.empty())
        return longForm ? "Patch use not known yet: Read all names on the Patch page reads it." : "patches: ?";
    if (patches.empty())
        return longForm ? "Not used in any patch." : "in no patch";
    if (! longForm)
        return "in " + juce::String ((int) patches.size()) + (patches.size() == 1 ? " patch" : " patches");
    juce::StringArray names;
    for (auto p : patches)
        names.add (juce::String (p + 1) + " " + last.names[(size_t) p].trim());
    return "Used in " + names.joinIntoString (", ");
}

void LibraryPage::putBackSelected()
{
    const int row = removedList.getSelectedRow();
    if (row < 0 || row >= (int) removed.size())
        return;
    const auto r = removed[(size_t) row];
    withBackupCheck ([this, f = r.file] { pedal.putBack (f); });
}

void LibraryPage::removeSelected()
{
    const int row = installed.getSelectedRow();
    if (row < 0 || row >= (int) last.effects.size())
        return;
    const auto e = last.effects[(size_t) row];
    const auto info = pedal.effects().find (e.id);
    const auto shown = info ? info->name : e.file;
    auto options = juce::MessageBoxOptions::makeOptionsOkCancel (
        juce::MessageBoxIconType::QuestionIcon, "Remove " + shown + "?",
        [&] {
            const auto patches = last.patchesUsing (e.id);
            juce::String usedBy = patches.empty() ? juce::String()
                                                  : usageText (e.id, true) + ".\n\nThose patches will show an empty slot until you put it back; "
                                                                             "don't save them in the meantime, or the empty slot stays.\n\n";
            return usedBy + "A copy of " + e.file + " stays on this computer: it appears under Removed, where Put back installs it again.";
        }(),
        "Remove", "Cancel", this);
    juce::AlertWindow::showAsync (options, [this, file = e.file] (int r) {
        if (r == 1)
            withBackupCheck ([this, file] { pedal.removeEffect (file); });
    });
}

void LibraryPage::installCommunity()
{
    const int row = available.getSelectedRow();
    if (row < 0 || row >= (int) community.size())
        return;
    const auto f = pedal.toolkit().getChildFile ("dist").getChildFile (community[(size_t) row].file);
    withBackupCheck ([this, f] { pedal.installEffectFile (f); });
}

bool LibraryPage::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (f.endsWithIgnoreCase (".zdl") || f.endsWithIgnoreCase (".nam") || f.endsWithIgnoreCase (".wav"))
            return true;
    return false;
}

void LibraryPage::filesDropped (const juce::StringArray& files, int, int)
{
    dragging = false;
    repaint();
    for (auto& f : files)
        addFile (juce::File (f));
}

void LibraryPage::paint (juce::Graphics& g)
{
    // Storage
    drawPanel (g, storageArea.toFloat(), "Storage on the pedal");
    auto s = storageArea.reduced (14, 10).withTrimmedTop (28);
    const int usable = PedalFiles::totalBlocks - PedalFiles::spareBlocks;
    const int freeBlocks = juce::jmax (0, usable - last.usedBlocks);
    auto text = s.removeFromTop (18);
    g.setFont (textFont (13.0f));
    g.setColour (colours::text);
    g.drawText (last.filesKnown ? juce::String (last.usedBlocks) + " of " + juce::String (PedalFiles::totalBlocks) + " blocks used, "
                                      + juce::String (freeBlocks) + " free (" + juce::String (freeBlocks * 4) + " KB).  A NAM capture needs 8, a cabinet 4."
                                : juce::String ("Not read yet."),
                text, juce::Justification::centredLeft);
    s.removeFromTop (6);
    auto bar = s.removeFromTop (8).toFloat();
    g.setColour (colours::control);
    g.fillRoundedRectangle (bar, 3.0f);
    g.setColour (freeBlocks < 8 ? colours::warning : colours::accent);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, (float) last.usedBlocks / (float) PedalFiles::totalBlocks)), 3.0f);
    if (last.restartNeeded)
    {
        g.setColour (colours::warning);
        g.setFont (textFont (12.5f, true));
        g.drawText ("Switch the pedal off and on to load the changed effects.", s, juce::Justification::centredLeft);
    }

    drawPanel (g, installedArea.toFloat(), "On the pedal (" + juce::String ((int) last.effects.size()) + ")");
    drawPanel (g, removedArea.toFloat(), "Removed, kept on this computer (" + juce::String ((int) removed.size()) + ")");
    if (removed.empty() && last.filesKnown)
    {
        g.setColour (colours::dim);
        g.setFont (textFont (12.5f));
        g.drawText ("Effects you remove appear here, ready to put back.", removedList.getBounds().withTrimmedBottom (-38), juce::Justification::centred);
    }
    drawPanel (g, addArea.toFloat(), "Add to the pedal");
    drawPanel (g, communityArea.toFloat(), "Community effects (MIT)");

    // Drop zone
    g.setColour (dragging ? colours::accent.withAlpha (0.15f) : colours::control.withAlpha (0.6f));
    g.fillRoundedRectangle (dropArea.toFloat(), 8.0f);
    g.setColour (dragging ? colours::accent : colours::outline);
    const float dash[] { 6.0f, 4.0f };
    juce::Path border;
    border.addRoundedRectangle (dropArea.toFloat().reduced (1.0f), 8.0f);
    juce::Path dashed;
    juce::PathStrokeType (1.5f).createDashedStroke (dashed, border, dash, 2);
    g.fillPath (dashed);
    g.setColour (colours::label);
    g.setFont (textFont (13.0f, true));
    g.drawText ("Drop .ZDL effects, .nam captures or .wav cabinet IRs here", dropArea.reduced (10), juce::Justification::centred);

    if (! last.filesKnown && last.connected)
    {
        g.setColour (colours::dim);
        g.setFont (textFont (13.0f));
        g.drawText ("Reading the pedal...", installedArea, juce::Justification::centred);
    }
}

void LibraryPage::resized()
{
    auto r = getLocalBounds();
    storageArea = r.removeFromTop (86);
    {
        auto b = storageArea.reduced (12, 8).removeFromTop (28).removeFromRight (390);
        openBackups.setBounds (b.removeFromRight (120));
        b.removeFromRight (8);
        backup.setBounds (b.removeFromRight (130));
        b.removeFromRight (8);
        rescan.setBounds (b.removeFromRight (110));
    }
    r.removeFromTop (12);
    auto left = r.removeFromLeft (r.getWidth() / 2 - 6);
    r.removeFromLeft (12);
    removedArea = left.removeFromBottom (left.getHeight() * 36 / 100);
    left.removeFromBottom (12);
    installedArea = left;
    {
        auto in = installedArea.reduced (10).withTrimmedTop (24);
        auto bottom = in.removeFromBottom (30);
        removeButton.setBounds (bottom.removeFromRight (170));
        bottom.removeFromRight (10);
        usage.setBounds (bottom);
        in.removeFromBottom (8);
        installed.setBounds (in);
    }
    {
        auto in = removedArea.reduced (10).withTrimmedTop (24);
        putBackButton.setBounds (in.removeFromBottom (30).removeFromRight (170));
        in.removeFromBottom (8);
        removedList.setBounds (in);
    }
    addArea = r.removeFromTop (196);
    {
        auto a = addArea.reduced (12).withTrimmedTop (24);
        dropArea = a.removeFromTop (64);
        a.removeFromTop (10);
        auto row = a.removeFromTop (30);
        const int w = (row.getWidth() - 16) / 3;
        addZdl.setBounds (row.removeFromLeft (w));
        row.removeFromLeft (8);
        addNam.setBounds (row.removeFromLeft (w));
        row.removeFromLeft (8);
        addCab.setBounds (row);
        a.removeFromTop (10);
        auto opts = a.removeFromTop (28);
        shortName.setBounds (opts.removeFromLeft (170));
        opts.removeFromLeft (14);
        eco.setBounds (opts.removeFromLeft (220));
    }
    r.removeFromTop (12);
    communityArea = r;
    {
        auto c = communityArea.reduced (10).withTrimmedTop (24);
        installButton.setBounds (c.removeFromBottom (30).removeFromRight (150));
        c.removeFromBottom (8);
        available.setBounds (c);
    }
}
} // namespace pilot::ui

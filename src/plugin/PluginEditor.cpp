#include "PluginEditor.h"

using namespace pilot;
using namespace pilot::ui;

StompPilotEditor::StompPilotEditor (StompPilotProcessor& p)
    : AudioProcessorEditor (p), owner (p), pedal (p.getPedal()), patchPage (pedal), libraryPage (pedal)
{
    setLookAndFeel (&lnf);
    tooltips.setLookAndFeel (&lnf);
    addAndMakeVisible (content);
    for (auto* c : std::initializer_list<juce::Component*> { &patchPage, &libraryPage, &patchTab, &effectsTab, &connectButton, &recall })
        content.addAndMakeVisible (c);
    content.addChildComponent (useButton);
    content.addChildComponent (notNowButton);
    useButton.onClick = [this] {
        if (! last.ready.empty())
            pedal.useReadyEffect (last.ready.front());
        showPage (0);
    };
    notNowButton.onClick = [this] { pedal.dismissReady(); };

    patchTab.setRadioGroupId (1);
    effectsTab.setRadioGroupId (1);
    patchTab.setTooltip ("Edits the patch the pedal is playing.");
    effectsTab.setTooltip ("Shows the effects installed on the pedal and adds new ones: effect files, NAM captures, cabinet IRs.");
    patchTab.onClick = [this] { showPage (0); };
    effectsTab.onClick = [this] { showPage (1); };
    connectButton.setTooltip ("Connects to the pedal over USB.");
    connectButton.onClick = [this] { pedal.connect(); };
    recall.setTooltip ("Sends the patch saved in this project to the pedal when the project opens.");
    recall.setToggleState (owner.recallWithProject, juce::dontSendNotification);
    recall.onClick = [this] { owner.recallWithProject = recall.getToggleState(); };

    pedal.addListener (this);
    showPage (0);

    setResizable (true, true);
    setResizeLimits (baseWidth * 7 / 10, baseHeight * 7 / 10, baseWidth * 2, baseHeight * 2);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) baseWidth / baseHeight);
    setSize (baseWidth, baseHeight);
    pedalChanged();
    startTimerHz (4);
}

StompPilotEditor::~StompPilotEditor()
{
    pedal.removeListener (this);
    tooltips.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void StompPilotEditor::showPage (int index)
{
    page = index;
    patchTab.setToggleState (page == 0, juce::dontSendNotification);
    effectsTab.setToggleState (page == 1, juce::dontSendNotification);
    patchPage.setVisible (page == 0);
    libraryPage.setVisible (page == 1);
}

void StompPilotEditor::pedalChanged()
{
    last = pedal.state();
    patchPage.refresh (last);
    libraryPage.refresh (last);
    connectButton.setVisible (! last.connected);
    connectButton.setEnabled (last.busy.isEmpty());

    // The notice bar: power-cycle reminder, then the offer to use what was installed.
    const bool offer = last.connected && ! last.ready.empty();
    const int freeSlot = offer ? pedal.firstFreeSlot() : -1;
    useButton.setVisible (offer && freeSlot >= 0);
    useButton.setButtonText ("Put it in slot " + juce::String (freeSlot + 1));
    useButton.setEnabled (last.busy.isEmpty());
    notNowButton.setVisible (offer);
    notNowButton.setButtonText (freeSlot >= 0 ? "Not now" : "OK");
    const bool show = offer || last.restartNeeded;
    if (show != noticeShown)
    {
        noticeShown = show;
        layoutContent();
    }
    content.repaint();
}

void StompPilotEditor::timerCallback()
{
    // The busy line animates while a long job runs.
    if (last.busy.isNotEmpty())
        content.repaint (0, 0, baseWidth, 60);
}

void StompPilotEditor::paint (juce::Graphics& g) { g.fillAll (colours::window); }

void StompPilotEditor::resized()
{
    const float scale = (float) getWidth() / (float) baseWidth;
    content.setTransform (juce::AffineTransform::scale (scale));
    content.setBounds (0, 0, baseWidth, baseHeight);
}

void StompPilotEditor::paintContent (juce::Graphics& g)
{
    const auto bounds = content.getLocalBounds();
    // Window material: a soft light in the plugin's colour on the dark base.
    g.fillAll (colours::window);
    g.setGradientFill (juce::ColourGradient (colours::accent.withAlpha (0.07f), (float) bounds.getWidth() * 0.26f, (float) bounds.getHeight() * 0.32f,
                                             colours::window.withAlpha (0.0f), (float) bounds.getWidth() * 0.75f, (float) bounds.getHeight(), true));
    g.fillRect (bounds);

    // Header: logo and connection.
    auto header = bounds.withHeight (60).reduced (20, 0);
    g.setGradientFill (juce::ColourGradient (colours::accent, (float) header.getX(), 0, colours::accent2, (float) header.getX() + 190, 0, false));
    g.setFont (titleFont (24.0f).withExtraKerningFactor (0.12f));
    g.drawText ("STOMP PILOT", header.removeFromLeft (200), juce::Justification::centredLeft);
    g.setColour (colours::dim);
    g.setFont (textFont (12.0f));
    g.drawText (juce::String (juce::CharPointer_UTF8 ("MS-70CDR editor  \xc2\xb7  Creative Sum Labs")), header.removeFromLeft (230), juce::Justification::centredLeft);

    auto status = juce::Rectangle<int> (bounds.getWidth() - 420, 0, 400, 60);
    const auto dotColour = last.connected ? colours::accent : colours::danger;
    g.setColour (dotColour);
    g.fillEllipse ((float) status.getRight() - 10, 26, 8, 8);
    g.setColour (colours::label);
    g.setFont (textFont (12.5f));
    juce::String text;
    if (last.busy.isNotEmpty())
    {
        const auto dots = juce::String::repeatedString (".", (int) (juce::Time::getMillisecondCounter() / 400) % 4);
        text = last.busy + (last.progress >= 0 ? "  " + juce::String (juce::roundToInt (last.progress * 100)) + "%" : dots);
    }
    else
        text = last.connected ? juce::String (juce::CharPointer_UTF8 ("Connected  \xc2\xb7  firmware ")) + last.firmware : juce::String ("Pedal not connected");
    g.drawText (text, status.withTrimmedRight (18), juce::Justification::centredRight);

    // Notice bar.
    if (! noticeArea.isEmpty())
    {
        const bool offer = last.connected && ! last.ready.empty();
        const auto tint = offer ? colours::accent : colours::warning;
        g.setColour (tint.withAlpha (0.13f));
        g.fillRoundedRectangle (noticeArea.toFloat(), 8.0f);
        g.setColour (tint.withAlpha (0.6f));
        g.drawRoundedRectangle (noticeArea.toFloat().reduced (0.5f), 8.0f, 1.0f);
        g.setColour (colours::text);
        g.setFont (textFont (13.0f, true));
        auto t = noticeArea.reduced (14, 0);
        if (useButton.isVisible())
            t.setRight (useButton.getX() - 10);
        else if (notNowButton.isVisible())
            t.setRight (notNowButton.getX() - 10);
        g.drawText (noticeText(), t, juce::Justification::centredLeft, true);
    }

    // Footer: the last message.
    auto footer = bounds.withTop (bounds.getBottom() - 30).reduced (20, 0);
    g.setColour (colours::separator);
    g.drawHorizontalLine (bounds.getBottom() - 30, 0, (float) bounds.getWidth());
    g.setColour (last.messageIsError ? colours::danger : colours::label);
    g.setFont (textFont (12.5f));
    g.drawText (last.message, footer.withTrimmedRight (200), juce::Justification::centredLeft);
}

juce::String StompPilotEditor::noticeText() const
{
    auto nameOf = [this] (uint32_t id) {
        const auto e = pedal.effects().find (id);
        return e ? e->name : juce::String ("The new effect");
    };
    if (last.connected && ! last.ready.empty())
        return "The pedal has restarted: " + nameOf (last.ready.front()) + " is ready to use."
               + (pedal.firstFreeSlot() >= 0 ? juce::String() : juce::String (" This patch has no empty slot: choose it in a slot's menu."));
    if (last.restartNeeded)
    {
        juce::StringArray names;
        for (auto id : last.installedSinceRestart)
            names.addIfNotAlreadyThere (nameOf (id));
        return "Switch the pedal off and on: it loads effects only when it starts."
               + (names.isEmpty() ? juce::String() : " Then " + names.joinIntoString (", ") + " can go in a slot.");
    }
    return {};
}

void StompPilotEditor::layoutContent()
{
    auto r = content.getLocalBounds();
    auto header = r.removeFromTop (60);
    noticeArea = {};
    if (noticeShown)
    {
        noticeArea = r.removeFromTop (44).reduced (20, 4);
        auto b = noticeArea.reduced (8, 5);
        notNowButton.setBounds (b.removeFromRight (90));
        b.removeFromRight (8);
        useButton.setBounds (b.removeFromRight (150));
    }
    auto tabs = header.withSizeKeepingCentre (220, 30).translated (-40, 0);
    patchTab.setBounds (tabs.removeFromLeft (105));
    tabs.removeFromLeft (10);
    effectsTab.setBounds (tabs);
    connectButton.setBounds (header.getRight() - 540, 15, 100, 30);
    auto footer = r.removeFromBottom (30);
    recall.setBounds (footer.removeFromRight (190).reduced (0, 4));
    r = r.reduced (20, 4);
    patchPage.setBounds (r);
    libraryPage.setBounds (r);
}

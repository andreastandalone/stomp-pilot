#include "PatchPage.h"

namespace pilot::ui
{
std::vector<uint32_t> selectableEffects (const PedalState& st, const EffectDb& db)
{
    std::vector<uint32_t> ids;
    if (st.filesKnown)
    {
        for (auto& e : st.effects)
            if (e.listed && e.id != 0 && db.find (e.id).has_value())
                ids.push_back (e.id);
    }
    return ids;
}

namespace
{
juce::String effectName (const EffectDb& db, uint32_t id)
{
    if (id == 0)
        return "Empty";
    if (const auto e = db.find (id))
        return e->name;
    return "Unknown effect";
}
} // namespace

//==============================================================================
SlotCard::Knob::Knob()
{
    addAndMakeVisible (slider);
    addAndMakeVisible (name);
    addAndMakeVisible (value);
    name.setJustificationType (juce::Justification::centred);
    value.setJustificationType (juce::Justification::centred);
    name.setFont (textFont (11.0f, true));
    value.setFont (textFont (11.5f));
    name.setColour (juce::Label::textColourId, colours::label);
    name.setInterceptsMouseClicks (false, false);
    value.setInterceptsMouseClicks (false, false);
    slider.setSliderSnapsToMousePosition (false);
    slider.setMouseDragSensitivity (180);
}

void SlotCard::Knob::resized()
{
    auto r = getLocalBounds();
    r.removeFromBottom (8); // air before the next knob's name
    name.setBounds (r.removeFromTop (15));
    value.setBounds (r.removeFromBottom (15));
    slider.setBounds (r.reduced (2, 1));
}

SlotCard::SlotCard (Pedal& p, int s) : pedal (p), slot (s)
{
    onButton.setClickingTogglesState (false);
    onButton.setTooltip ("Switches this effect on or off.");
    onButton.onClick = [this] { pedal.setSlotOn (slot, ! on); };
    addAndMakeVisible (onButton);

    effectButton.setTooltip ("Chooses the effect in this slot. The list shows the effects installed on the pedal.");
    effectButton.onClick = [this] { chooseEffect(); };
    effectButton.addMouseListener (this, false); // dragging the name moves the effect
    setTooltip ("Drag this effect onto another slot to move it there.");
    addAndMakeVisible (effectButton);

    // Slots are laid out as on the pedal's screen: 6 on the left, 1 on the right.
    left.setTooltip ("Swaps this effect with the one on its left.");
    right.setTooltip ("Swaps this effect with the one on its right.");
    left.onClick = [this] { pedal.moveSlot (slot, slot + 1); };
    right.onClick = [this] { pedal.moveSlot (slot, slot - 1); };
    addAndMakeVisible (left);
    addAndMakeVisible (right);

    for (int k = 0; k < numKnobs; ++k)
    {
        auto knob = std::make_unique<Knob>();
        knob->slider.onValueChange = [this, k] {
            if (! refreshing)
                pedal.setKnob (slot, k, juce::roundToInt (knobs[(size_t) k]->slider.getValue()));
            knobs[(size_t) k]->value.setText (juce::String (juce::roundToInt (knobs[(size_t) k]->slider.getValue())), juce::dontSendNotification);
        };
        addChildComponent (*knob);
        knobs[(size_t) k] = std::move (knob);
    }
}

void SlotCard::refresh (const PedalState& st, const std::vector<uint32_t>& c)
{
    const juce::ScopedValueSetter<bool> guard (refreshing, true);
    choices = c;
    hasPatch = st.hasPatch;
    const auto id = st.hasPatch ? st.patch.effectId (slot) : 0u;
    on = st.hasPatch && st.patch.slotOn (slot) && id != 0;
    shownId = id;
    effectButton.setButtonText (st.hasPatch ? effectName (pedal.effects(), id) : "-");
    effectButton.setEnabled (st.hasPatch && st.connected);
    onButton.setToggleState (on, juce::dontSendNotification);
    onButton.setButtonText (on ? "ON" : "OFF");
    onButton.setEnabled (st.hasPatch && id != 0);
    left.setEnabled (st.hasPatch && slot < numSlots - 1);
    right.setEnabled (st.hasPatch && slot > 0);

    const auto e = pedal.effects().find (id);
    for (int k = 0; k < numKnobs; ++k)
    {
        auto& knob = *knobs[(size_t) k];
        const bool used = e && k < (int) e->knobs.size();
        knob.setVisible (used);
        if (! used)
            continue;
        const auto& info = e->knobs[(size_t) k];
        knob.name.setText (info.name, juce::dontSendNotification);
        knob.slider.setRange (0, juce::jmax (1, info.max), 1);
        knob.slider.setDoubleClickReturnValue (true, info.def);
        if (! knob.slider.isMouseButtonDown())
            knob.slider.setValue (st.patch.knob (slot, k), juce::dontSendNotification);
        knob.value.setText (juce::String (juce::roundToInt (knob.slider.getValue())), juce::dontSendNotification);
        knob.slider.setTooltip (info.name + ": 0 to " + juce::String (info.max) + ". Double-click for the default ("
                                + juce::String (info.def) + ").");
        knob.setAlpha (on ? 1.0f : 0.55f);
    }
    repaint();
}

void SlotCard::chooseEffect()
{
    juce::PopupMenu menu;
    menu.addItem (1, "Empty", true, shownId == 0);
    std::map<juce::String, juce::PopupMenu> byCategory;
    std::vector<juce::String> order;
    // Your own NAM captures and cabinets get their own menus, first; the pedal files them under
    // Delay, where they are hard to find.
    order = { "NAM captures", "Cabinets" };
    for (size_t i = 0; i < choices.size(); ++i)
        if (const auto e = pedal.effects().find (choices[i]))
        {
            const auto category = e->namSlot > 0 ? juce::String ("NAM captures") : e->cabSlot > 0 ? juce::String ("Cabinets") : e->category;
            if (byCategory.count (category) == 0 && std::find (order.begin(), order.end(), category) == order.end())
                order.push_back (category);
            auto label = e->name;
            if (e->cost > 0)
                label << "   " << juce::String (juce::roundToInt (e->cost / dspBudget * 100)) << "%";
            byCategory[category].addItem ((int) i + 2, label, true, choices[i] == shownId);
        }
    if (choices.empty())
        menu.addItem (-1, "Read the pedal's effects first (Effects page)", false);
    for (auto& c : order)
        if (byCategory.count (c) > 0)
            menu.addSubMenu (c, byCategory[c]);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (effectButton), [this] (int r) {
        if (r == 1)
            pedal.setEffect (slot, 0);
        else if (r >= 2 && (size_t) (r - 2) < choices.size())
            pedal.setEffect (slot, choices[(size_t) (r - 2)]);
    });
}

void SlotCard::mouseDrag (const juce::MouseEvent& e)
{
    if (! hasPatch || shownId == 0 || e.getDistanceFromDragStart() < 8)
        return;
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this); container != nullptr && ! container->isDragAndDropActive())
    {
        auto image = createComponentSnapshot (getLocalBounds()).convertedToFormat (juce::Image::ARGB);
        image.multiplyAllAlphas (0.7f);
        container->startDragging (juce::var (slot), this, juce::ScaledImage (image), true);
    }
}

bool SlotCard::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description.isInt() && (int) d.description != slot && dynamic_cast<SlotCard*> (d.sourceComponent.get()) != nullptr;
}

void SlotCard::itemDropped (const SourceDetails& d)
{
    dropHover = false;
    repaint();
    pedal.moveSlot ((int) d.description, slot);
}

void SlotCard::paintOverChildren (juce::Graphics& g)
{
    if (! dropHover)
        return;
    g.setColour (colours::accent.withAlpha (0.12f));
    g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 8.0f);
    g.setColour (colours::accent);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.5f), 8.0f, 2.0f);
}

void SlotCard::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().toFloat(), {}, on ? colours::accent.withAlpha (0.45f) : colours::outline);
    g.setColour (on ? colours::accent : colours::dim);
    g.setFont (titleFont (20.0f));
    g.drawText (juce::String (slot + 1), getLocalBounds().reduced (12, 10).removeFromTop (26), juce::Justification::centredLeft);
    if (hasPatch && slot >= 3 && shownId != 0)
    {
        g.setColour (colours::dim);
        g.setFont (textFont (10.5f));
        g.drawText ("brief dropout while turning", getLocalBounds().reduced (10).withTrimmedBottom (32).removeFromBottom (14),
                    juce::Justification::centred);
    }
}

void SlotCard::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto top = r.removeFromTop (26);
    top.removeFromLeft (26);
    onButton.setBounds (top.removeFromRight (52));
    r.removeFromTop (8);
    effectButton.setBounds (r.removeFromTop (30));
    r.removeFromTop (10);
    auto bottom = r.removeFromBottom (24);
    left.setBounds (bottom.removeFromLeft (34));
    right.setBounds (bottom.removeFromRight (34));
    r.removeFromBottom (26);
    const int cols = 2;
    const int rows = 5;
    const int w = r.getWidth() / cols, h = juce::jmin (90, r.getHeight() / rows);
    for (int k = 0; k < numKnobs; ++k)
        knobs[(size_t) k]->setBounds (r.getX() + (k % cols) * w, r.getY() + (k / cols) * h, w, h);
}

//==============================================================================
void DspMeter::set (float c, bool u)
{
    if (! juce::approximatelyEqual (c, cost) || u != unknown)
    {
        cost = c;
        unknown = u;
        repaint();
    }
}

void DspMeter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const float pct = cost / dspBudget;
    g.setColour (colours::label);
    g.setFont (textFont (11.0f, true));
    g.drawText ("DSP " + juce::String (juce::roundToInt (pct * 100)) + "%" + (unknown ? " +?" : ""), r.removeFromTop (15),
                juce::Justification::centredLeft);
    auto bar = r.removeFromTop (8);
    g.setColour (colours::control);
    g.fillRoundedRectangle (bar, 3.0f);
    g.setColour (pct > 1.0f ? colours::danger : pct > 0.85f ? colours::warning : colours::accent);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, pct)), 3.0f);
}

//==============================================================================
PatchPage::PatchPage (Pedal& p) : pedal (p)
{
    prev.setTooltip ("Goes to the previous patch.");
    next.setTooltip ("Goes to the next patch.");
    prev.onClick = [this] { pedal.selectProgram ((last.program + numPatches - 1) % numPatches); };
    next.onClick = [this] { pedal.selectProgram ((last.program + 1) % numPatches); };
    patchButton.setTooltip ("Chooses a patch on the pedal.");
    patchButton.onClick = [this] { showPatchMenu(); };
    name.setTooltip ("Renames the patch (10 characters). Save to pedal keeps the new name.");
    name.setInputRestrictions (10);
    name.setFont (textFont (14.0f, true));
    name.setJustification (juce::Justification::centredLeft);
    name.onReturnKey = [this] { pedal.rename (name.getText()); };
    name.onFocusLost = [this] { if (last.hasPatch && name.getText() != juce::String (last.patch.name)) pedal.rename (name.getText()); };
    save.setTooltip ("Saves the edited patch into its memory on the pedal. Until then, changes are lost when you change patch.");
    save.onClick = [this] { pedal.store(); };
    readNames.setTooltip ("Reads the names of all 50 patches. The pedal plays each patch for a moment: turn your amp down.");
    readNames.onClick = [this] { pedal.readAllNames(); };
    reload.setTooltip ("Reads the patch from the pedal again, dropping changes you have not saved.");
    reload.onClick = [this] { pedal.reloadPatch(); };
    lineSel.setTooltip ("Puts the Line Selector in slot 1 (the other effects move up one slot). "
                        "On the pedal, its footswitch then turns every effect after it on and off at once.");
    lineSel.onClick = [this] { pedal.startWithLineSelector(); };
    dsp.setTooltip ("Shows how much of the pedal's processing power this patch uses. Above 100% the pedal refuses the patch.");
    for (auto* c : std::initializer_list<juce::Component*> { &prev, &next, &patchButton, &name, &save, &readNames, &reload, &lineSel, &dsp })
        addAndMakeVisible (c);
    for (int s = 0; s < numSlots; ++s)
    {
        slots[(size_t) s] = std::make_unique<SlotCard> (pedal, s);
        addAndMakeVisible (*slots[(size_t) s]);
    }
}

void PatchPage::refresh (const PedalState& st)
{
    last = st;
    choices = selectableEffects (st, pedal.effects());
    const bool ready = st.connected && st.hasPatch;
    for (auto* c : std::initializer_list<juce::Component*> { &prev, &next, &patchButton, &name, &save, &reload, &lineSel })
        c->setEnabled (ready);
    readNames.setEnabled (st.connected);
    patchButton.setButtonText (st.program >= 0 ? juce::String (st.program + 1).paddedLeft ('0', 2) + "   "
                                                     + (st.names[(size_t) st.program].isNotEmpty() ? st.names[(size_t) st.program] : juce::String ("Patch"))
                                               : "-");
    if (! name.hasKeyboardFocus (true))
        name.setText (st.hasPatch ? juce::String (st.patch.name) : juce::String(), juce::dontSendNotification);

    float cost = 0;
    bool unknown = false;
    if (st.hasPatch)
        for (int s = 0; s < numSlots; ++s)
            if (const auto id = st.patch.effectId (s); id != 0)
            {
                if (const auto e = pedal.effects().find (id); e && e->cost > 0)
                    cost += e->cost;
                else
                    unknown = true;
            }
    dsp.set (cost, unknown);
    for (auto& s : slots)
        s->refresh (st, choices);
}

void PatchPage::showPatchMenu()
{
    juce::PopupMenu menu;
    for (int i = 0; i < numPatches; ++i)
        menu.addItem (i + 1, juce::String (i + 1).paddedLeft ('0', 2) + "   " + last.names[(size_t) i], true, i == last.program);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (patchButton).withMinimumNumColumns (2), [this] (int r) {
        if (r > 0)
            pedal.selectProgram (r - 1);
    });
}

void PatchPage::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().removeFromTop (64).toFloat());
}

void PatchPage::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (64).reduced (12, 16);
    prev.setBounds (bar.removeFromLeft (32));
    bar.removeFromLeft (6);
    patchButton.setBounds (bar.removeFromLeft (190));
    bar.removeFromLeft (6);
    next.setBounds (bar.removeFromLeft (32));
    bar.removeFromLeft (16);
    name.setBounds (bar.removeFromLeft (150));
    bar.removeFromLeft (8);
    save.setBounds (bar.removeFromLeft (120));
    dsp.setBounds (bar.removeFromRight (150).withTrimmedTop (2));
    bar.removeFromRight (16);
    readNames.setBounds (bar.removeFromRight (120));
    bar.removeFromRight (8);
    reload.setBounds (bar.removeFromRight (80));
    bar.removeFromRight (8);
    lineSel.setBounds (bar.removeFromRight (140));

    r.removeFromTop (12);
    const int gap = 8, w = (r.getWidth() - gap * (numSlots - 1)) / numSlots;
    for (int s = 0; s < numSlots; ++s)
        slots[(size_t) s]->setBounds (r.getX() + (numSlots - 1 - s) * (w + gap), r.getY(), w, r.getHeight()); // as on the pedal
}
} // namespace pilot::ui

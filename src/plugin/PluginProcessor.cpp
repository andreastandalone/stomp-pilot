#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace pilot;

namespace
{
juce::File dataDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Application Support/Creative Sum/Stomp Pilot");
}

// The community toolkit (effect list, NAM and cab engines): a copy next to the user data wins,
// otherwise the one this build came from.
juce::File toolkitDirectory()
{
    const auto local = dataDirectory().getChildFile ("Toolkit");
    if (local.getChildFile ("tools/effects_db.json").existsAsFile())
        return local;
    return juce::File (PILOT_TOOLKIT_DIR);
}

int indexOf (const juce::String& id)
{
    if (id == "program")
        return 0;
    const int slot = id.substring (1, 2).getIntValue() - 1;
    if (id.endsWith ("on"))
        return 1 + slot * 10;
    return 1 + slot * 10 + id.fromFirstOccurrenceOf ("k", false, false).getIntValue();
}

bool pedalPortPresent()
{
    for (auto& d : juce::MidiOutput::getAvailableDevices())
        if (d.name.containsIgnoreCase ("ZOOM MS"))
            return true;
    return false;
}
} // namespace

StompPilotProcessor::StompPilotProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      pedal (std::make_unique<Pedal> (dataDirectory(), toolkitDirectory())),
      params (*this, nullptr, "StompPilot", createLayout())
{
    for (auto& v : hostValues) v = 0.0f;
    for (auto& d : hostDirty) d = false;
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            params.addParameterListener (rp->getParameterID(), this);
    pedal->addListener (this);
#if ! PILOT_SNAPSHOT
    pedal->connect();
    startTimerHz (30);
#endif
}

StompPilotProcessor::~StompPilotProcessor()
{
    stopTimer();
    pedal->removeListener (this);
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            params.removeParameterListener (rp->getParameterID(), this);
}

juce::AudioProcessorValueTreeState::ParameterLayout StompPilotProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { "program", 1 }, "Patch", 1, numPatches, 1));
    for (int s = 0; s < numSlots; ++s)
    {
        const auto slot = "Slot " + juce::String (s + 1);
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { onId (s), 1 }, slot + " On", true));
        for (int k = 0; k < numKnobs; ++k)
            layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { knobId (s, k), 1 },
                                                                     slot + " Knob " + juce::String (k + 1),
                                                                     juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f));
    }
    return layout;
}

bool StompPilotProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo()) && l.getMainInputChannelSet() == out;
}

juce::AudioProcessorEditor* StompPilotProcessor::createEditor() { return new StompPilotEditor (*this); }

//==============================================================================
void StompPilotProcessor::parameterChanged (const juce::String& id, float value)
{
    if (updatingFromPedal)
        return;
    const int i = indexOf (id);
    if (i < 0 || i >= numParams)
        return;
    hostValues[(size_t) i] = value;
    hostDirty[(size_t) i] = true;
    anyHostDirty = true;
}

void StompPilotProcessor::timerCallback()
{
    // Reconnect when the pedal is plugged in again.
    if (++connectRetry >= 60)
    {
        connectRetry = 0;
        const auto st = pedal->state();
        const bool present = pedalPortPresent();
        if (! st.connected && present && pedal->isIdle())
            pedal->connect();
        else if (st.connected && ! present)
            pedal->disconnect();
    }

    if (! anyHostDirty.exchange (false))
        return;
    const auto st = pedal->state();
    if (! st.connected || ! st.hasPatch)
        return;

    if (hostDirty[0].exchange (false))
    {
        const int program = juce::roundToInt (hostValues[0].load()); // AudioParameterInt reports 1..50
        if (program - 1 != st.program)
            pedal->selectProgram (program - 1);
        return; // the knobs below belong to the new patch
    }
    for (int s = 0; s < numSlots; ++s)
    {
        const int base = 1 + s * 10;
        if (hostDirty[(size_t) base].exchange (false))
            pedal->setSlotOn (s, hostValues[(size_t) base] > 0.5f);
        const auto* e = pedal->effects().find (st.patch.effectId (s));
        for (int k = 0; k < numKnobs; ++k)
            if (hostDirty[(size_t) (base + 1 + k)].exchange (false) && e != nullptr && k < (int) e->knobs.size())
                pedal->setKnob (s, k, juce::roundToInt (hostValues[(size_t) (base + 1 + k)] * (float) e->knobs[(size_t) k].max));
    }
}

void StompPilotProcessor::pedalChanged()
{
    const auto st = pedal->state();
    if (pendingRestore && st.connected && st.hasPatch && pedal->isIdle())
    {
        auto r = *pendingRestore;
        if (r.program >= 0 && r.program != st.program)
            pedal->selectProgram (r.program);
        else
        {
            pendingRestore.reset();
            if (r.raw.size() == patchDumpSize)
                pedal->writePatch (r.raw);
        }
        return;
    }
    pushPedalToParameters();
}

void StompPilotProcessor::pushPedalToParameters()
{
    const auto st = pedal->state();
    if (! st.hasPatch)
        return;
    const juce::ScopedValueSetter<bool> guard (updatingFromPedal, true);
    auto set = [this] (const juce::String& id, float normalised)
    {
        if (auto* p = params.getParameter (id); p != nullptr && std::abs (p->getValue() - normalised) > 1.0e-4f)
            p->setValueNotifyingHost (normalised);
    };
    if (auto* p = params.getParameter ("program"))
        set ("program", p->convertTo0to1 ((float) st.program + 1));
    for (int s = 0; s < numSlots; ++s)
    {
        set (onId (s), st.patch.slotOn (s) ? 1.0f : 0.0f);
        if (const auto* e = pedal->effects().find (st.patch.effectId (s)))
            for (int k = 0; k < (int) e->knobs.size() && k < numKnobs; ++k)
                if (e->knobs[(size_t) k].max > 0)
                    set (knobId (s, k), juce::jlimit (0.0f, 1.0f, (float) st.patch.knob (s, k) / (float) e->knobs[(size_t) k].max));
    }
}

//==============================================================================
void StompPilotProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement xml ("StompPilot");
    xml.setAttribute ("version", 1);
    xml.setAttribute ("recall", recallWithProject);
    const auto st = pedal->state();
    if (st.hasPatch)
    {
        xml.setAttribute ("program", st.program);
        xml.setAttribute ("patch", juce::String (toHex (st.raw)));
    }
    else if (pendingRestore)
    {
        xml.setAttribute ("program", pendingRestore->program);
        xml.setAttribute ("patch", juce::String (toHex (pendingRestore->raw)));
    }
    copyXmlToBinary (xml, dest);
}

void StompPilotProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("StompPilot"))
        return;
    recallWithProject = xml->getBoolAttribute ("recall", true);
    Restore r;
    r.program = xml->getIntAttribute ("program", -1);
    for (auto& t : juce::StringArray::fromTokens (xml->getStringAttribute ("patch"), " ", ""))
        if (t.isNotEmpty())
            r.raw.push_back ((uint8_t) t.getHexValue32());
    if (recallWithProject && r.program >= 0)
    {
        pendingRestore = r;
        juce::MessageManager::callAsync ([safe = juce::WeakReference<StompPilotProcessor> (this), this] {
            if (safe != nullptr)
                pedalChanged();
        });
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new StompPilotProcessor(); }

#pragma once

#include "core/Pedal.h"
#include <juce_audio_processors/juce_audio_processors.h>

// The plugin passes audio through untouched: the pedal sits in the signal path through the audio
// interface (in Live: External Audio Effect). The plugin drives the pedal over USB, exposes its
// knobs as automatable parameters and keeps the patch with the project.
class StompPilotProcessor : public juce::AudioProcessor,
                            private pilot::Pedal::Listener,
                            private juce::AudioProcessorValueTreeState::Listener,
                            private juce::Timer
{
public:
    StompPilotProcessor();
    ~StompPilotProcessor() override;

    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Stomp Pilot"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    pilot::Pedal& getPedal() { return *pedal; }
    juce::AudioProcessorValueTreeState& getParams() { return params; }

    // Send the patch saved in the project to the pedal when the project opens.
    bool recallWithProject = true;

    static juce::String knobId (int slot, int knob) { return "s" + juce::String (slot + 1) + "k" + juce::String (knob + 1); }
    static juce::String onId (int slot) { return "s" + juce::String (slot + 1) + "on"; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void pedalChanged() override;
    void parameterChanged (const juce::String& id, float value) override;
    void timerCallback() override;
    void pushPedalToParameters();

    std::unique_ptr<pilot::Pedal> pedal;
    juce::AudioProcessorValueTreeState params;

    // Host -> pedal: parameter moves are collected here (any thread) and sent from the timer.
    static constexpr int numParams = 1 + pilot::numSlots * (1 + pilot::numKnobs);
    std::array<std::atomic<float>, numParams> hostValues;
    std::array<std::atomic<bool>, numParams> hostDirty;
    std::atomic<bool> anyHostDirty { false };
    bool updatingFromPedal = false;

    struct Restore { int program = -1; pilot::Bytes raw; };
    std::optional<Restore> pendingRestore;
    int connectRetry = 0;

    JUCE_DECLARE_WEAK_REFERENCEABLE (StompPilotProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StompPilotProcessor)
};

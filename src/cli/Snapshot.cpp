// StompPilotSnapshot out.png [page=patch|effects] [pixels=2] [live=1] [notice=restart|ready]
// Renders the editor to a PNG without a DAW. With live=1 it connects to the pedal first.
#include "plugin/PluginEditor.h"
#include <iostream>

namespace
{
void pump (StompPilotProcessor& p, int ms)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (ms);
    while (! p.getPedal().isIdle())
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
}

uint32_t pedalKnob (StompPilotProcessor& p, int slot, int knob)
{
    p.getPedal().reloadPatch();
    pump (p, 300);
    return p.getPedal().state().patch.knob (slot, knob);
}

// Host automation -> pedal, and project recall, on the real pedal. Leaves the patch as it was.
int runSelfTest (StompPilotProcessor& p)
{
    int failures = 0;
    auto check = [&] (bool ok, const juce::String& what) { std::cout << (ok ? "  ok   " : "  FAIL ") << what << "\n"; failures += ok ? 0 : 1; };
    auto& params = p.getParams();
    const auto st = p.getPedal().state();
    if (! st.hasPatch) { std::cout << "no pedal\n"; return 1; }
    std::cout << "patch " << st.program + 1 << " " << st.patch.name << "\n";

    for (int slot : { 1, 3 })
    {
        const auto e = p.getPedal().effects().find (st.patch.effectId (slot));
        int k = -1;
        for (int i = 0; e && i < (int) e->knobs.size() && k < 0; ++i)
            if (e->knobs[(size_t) i].max >= 20)
                k = i;
        if (k < 0) { std::cout << "  skip slot " << slot + 1 << "\n"; continue; }
        const int max = e->knobs[(size_t) k].max, original = (int) st.patch.knob (slot, k);
        const int target = original > max / 2 ? original - 5 : original + 5;
        auto* param = params.getParameter (StompPilotProcessor::knobId (slot, k));
        param->setValueNotifyingHost ((float) target / (float) max);
        pump (p, 400);
        check ((int) pedalKnob (p, slot, k) == target, "automation moves slot " + juce::String (slot + 1) + " " + e->knobs[(size_t) k].name
                                                          + " to " + juce::String (target));
        param->setValueNotifyingHost ((float) original / (float) max);
        pump (p, 400);
        check ((int) pedalKnob (p, slot, k) == original, "and back to " + juce::String (original));
    }

    // Project recall: save the state, change a knob on the pedal, load the state again.
    juce::MemoryBlock saved;
    p.getStateInformation (saved);
    const int original = (int) st.patch.knob (1, 2);
    p.getPedal().setKnob (1, 2, original > 50 ? original - 10 : original + 10);
    pump (p, 300);
    p.setStateInformation (saved.getData(), (int) saved.getSize());
    pump (p, 800);
    pump (p, 400);
    check ((int) pedalKnob (p, 1, 2) == original, "project recall puts the saved patch back");

    // Patch selection from the host.
    auto* program = params.getParameter ("program");
    const int start = st.program;
    const int other = start == 0 ? 1 : start - 1;
    program->setValueNotifyingHost (program->convertTo0to1 ((float) other + 1));
    pump (p, 600);
    check (p.getPedal().state().program == other && p.getPedal().state().hasPatch, "automation selects patch " + juce::String (other + 1)
                                                                                         + " (" + p.getPedal().state().patch.name + ")");
    program->setValueNotifyingHost (program->convertTo0to1 ((float) start + 1));
    pump (p, 600);
    check (p.getPedal().state().program == start, "and back to patch " + juce::String (start + 1));
    std::cout << (failures ? "FAILED\n" : "all passed\n");
    return failures ? 1 : 0;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2)
    {
        std::cout << "usage: StompPilotSnapshot out.png [page=patch|effects] [pixels=2] [live=1]\n";
        return 1;
    }
    juce::String page = "patch";
    float pixels = 1.0f;
    bool live = false, selftest = false;
    juce::String notice; // restart | ready: show the notice bar as after installing an effect
    for (int i = 2; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (a.startsWith ("page=")) page = a.fromFirstOccurrenceOf ("=", false, false);
        if (a.startsWith ("pixels=")) pixels = a.fromFirstOccurrenceOf ("=", false, false).getFloatValue();
        if (a.startsWith ("live=")) live = a.endsWith ("1");
        if (a.startsWith ("selftest=")) selftest = live = a.endsWith ("1");
        if (a.startsWith ("notice=")) notice = a.fromFirstOccurrenceOf ("=", false, false);
    }

    StompPilotProcessor processor;
    if (live)
    {
        processor.getPedal().connect();
        for (int i = 0; i < 600 && ! (processor.getPedal().state().hasPatch && processor.getPedal().isIdle()); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    }
    if (selftest)
        return runSelfTest (processor);
    if (notice.isNotEmpty())
        processor.getPedal().showNoticeForSnapshot (pilot::patchEffectId (900, 8), notice == "ready");
    std::unique_ptr<StompPilotEditor> editor (dynamic_cast<StompPilotEditor*> (processor.createEditor()));
    editor->showPage (page == "effects" ? 1 : 0);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    editor->refreshNow();
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, pixels);
    juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    out.deleteFile();
    juce::FileOutputStream stream (out);
    juce::PNGImageFormat().writeImageToStream (image, stream);
    std::cout << "wrote " << out.getFullPathName() << "\n";
    return 0;
}

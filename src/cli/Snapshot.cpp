// StompPilotSnapshot out.png [page=patch|effects] [pixels=2] [live=1]
// Renders the editor to a PNG without a DAW. With live=1 it connects to the pedal first.
#include "plugin/PluginEditor.h"
#include <iostream>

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
    bool live = false;
    for (int i = 2; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (a.startsWith ("page=")) page = a.fromFirstOccurrenceOf ("=", false, false);
        if (a.startsWith ("pixels=")) pixels = a.fromFirstOccurrenceOf ("=", false, false).getFloatValue();
        if (a.startsWith ("live=")) live = a.endsWith ("1");
    }

    StompPilotProcessor processor;
    if (live)
    {
        processor.getPedal().connect();
        for (int i = 0; i < 600 && ! (processor.getPedal().state().hasPatch && processor.getPedal().isIdle()); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    }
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

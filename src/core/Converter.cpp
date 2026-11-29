#include "Converter.h"
#include "PedalFiles.h"
#include <PilotResources.h>

namespace pilot
{
juce::File Converter::findNode()
{
    for (auto path : { "/usr/local/bin/node", "/opt/homebrew/bin/node", "/usr/bin/node" })
        if (juce::File (path).existsAsFile())
            return juce::File (path);

    // Installed some other way (nvm, asdf...): ask a login shell, which loads the user's PATH.
    juce::ChildProcess shell;
    if (shell.start (juce::StringArray { "/bin/zsh", "-lc", "command -v node" }))
    {
        const auto out = shell.readAllProcessOutput().trim();
        if (juce::File::isAbsolutePath (out) && juce::File (out).existsAsFile())
            return juce::File (out);
    }
    return {};
}

juce::String Converter::shortNameFrom (const juce::String& fileName)
{
    juce::String s;
    for (auto c : juce::File (fileName).getFileNameWithoutExtension())
        if (juce::CharacterFunctions::isLetterOrDigit (c) || c == '-' || c == '_')
            if (c < 128 && (s.isNotEmpty() || juce::CharacterFunctions::isLetter (c)))
                s << juce::String::charToString (c);
    s = s.substring (0, 8);
    return s.isEmpty() ? juce::String ("capture") : s;
}

Converted Converter::convert (Kind kind, const juce::File& input, int slot, const juce::String& shortName,
                              const juce::File& toolkitDir, bool eco)
{
    const auto node = findNode();
    if (! node.existsAsFile())
        throw PedalError ("Converting needs Node.js. Install it from nodejs.org (or with Homebrew: brew install node), then try again.");
    if (! toolkitDir.getChildFile ("tools/nam_loader.js").existsAsFile())
        throw PedalError ("The community toolkit is missing: " + toolkitDir.getFullPathName().toStdString());

    auto work = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("StompPilot");
    work.createDirectory();
    const auto script = work.getChildFile ("convert.cjs");
    script.replaceWithData (PilotResources::convert_cjs, (size_t) PilotResources::convert_cjsSize);
    const auto out = work.getChildFile ("out.ZDL");
    out.deleteFile();

    juce::StringArray args { node.getFullPathName(), script.getFullPathName(), kind == Kind::nam ? "nam" : "cab",
                             input.getFullPathName(), juce::String (slot), shortName, toolkitDir.getFullPathName(),
                             out.getFullPathName() };
    if (eco)
        args.add ("eco");

    juce::ChildProcess p;
    if (! p.start (args, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr))
        throw PedalError ("Could not start Node.js at " + node.getFullPathName().toStdString());
    const auto text = p.readAllProcessOutput();
    p.waitForProcessToFinish (120000);

    const auto lastLine = juce::StringArray::fromLines (text.trim()).strings.getLast();
    const auto report = juce::JSON::parse (lastLine);
    if (! (bool) report["ok"])
    {
        auto why = report["error"].toString();
        throw PedalError ((why.isNotEmpty() ? why : "Conversion failed: " + text.trim()).toStdString());
    }

    juce::MemoryBlock mb;
    if (! out.loadFileAsData (mb) || mb.getSize() == 0)
        throw PedalError ("The converter wrote no effect file.");

    Converted c;
    c.data.assign ((const uint8_t*) mb.getData(), (const uint8_t*) mb.getData() + mb.getSize());
    c.fileName = report["fileName"].toString();
    c.displayName = report["displayName"].toString();
    c.slot = report["slot"];
    c.fxid = report["fxid"];
    if (kind == Kind::cab)
        c.info = "fit error " + juce::String ((double) report["fitRmsDb"], 1) + " dB rms";
    else
        c.info = report["capture"].toString();
    return c;
}
} // namespace pilot

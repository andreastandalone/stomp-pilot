// stomp-pilot: the plugin's pedal code from the command line, for hardware checks and backups.
//
//   stomp-pilot info                 firmware, current patch and its slots
//   stomp-pilot scan                 effects on the pedal and storage
//   stomp-pilot names                read the names of all 50 patches (cycles through them)
//   stomp-pilot backup               every file and patch into the backup folder
//   stomp-pilot select <1-50>
//   stomp-pilot knob <slot 1-6> <knob 1-9> <value>
//   stomp-pilot on <slot 1-6> <0|1>
//   stomp-pilot effect <slot 1-6> <effect id>
//   stomp-pilot write <bank.syx> <1-50>   one patch of a backup into the edit buffer
//   stomp-pilot get <NAME> <out>          copy one file from the pedal
//   stomp-pilot install <file.ZDL> | remove <NAME.ZDL>
//   stomp-pilot nam <capture.nam> [name] | cab <ir.wav> [name]
//   stomp-pilot convert <nam|cab> <input> <slot> <name> <out.ZDL>   (no pedal needed)
#include "core/Pedal.h"
#include <iostream>

using namespace pilot;

namespace
{
void waitIdle (Pedal& pedal)
{
    juce::String lastBusy;
    for (;;)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        const auto st = pedal.state();
        if (st.busy != lastBusy && st.busy.isNotEmpty())
            std::cerr << "  ... " << st.busy << std::endl;
        lastBusy = st.busy;
        if (pedal.isIdle())
            break;
    }
}

void printPatch (Pedal& pedal)
{
    const auto st = pedal.state();
    std::cout << "patch " << st.program + 1 << " \"" << st.patch.name << "\"  maxfx " << st.patch.maxfx
              << "  shown slot " << st.patch.curfx << "\n";
    float cost = 0;
    for (int s = 0; s < numSlots; ++s)
    {
        const auto id = st.patch.effectId (s);
        const auto e = pedal.effects().find (id);
        std::cout << "  " << s + 1 << (st.patch.slotOn (s) ? " ON  " : " off ") << (e ? e->name : (id ? "unknown" : "-"))
                  << " (id " << id << ")";
        if (e)
        {
            cost += e->cost;
            for (size_t k = 0; k < e->knobs.size(); ++k)
                std::cout << "  " << e->knobs[k].name << "=" << st.patch.knob (s, (int) k);
        }
        std::cout << "\n";
    }
    std::cout << "  DSP " << cost << " of " << dspBudget << "\n";
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (argv[i]);
    if (args.isEmpty())
    {
        std::cout << "usage: stomp-pilot info|scan|names|backup|select|knob|on|effect|install|remove|removed|putback|nam|cab|convert ...\n";
        return 1;
    }

    const juce::File toolkit (PILOT_TOOLKIT_DIR);
    if (args[0] == "convert")
    {
        try
        {
            const auto c = Converter::convert (args[1] == "cab" ? Converter::Kind::cab : Converter::Kind::nam, juce::File (args[2]),
                                               args[3].getIntValue(), args[4], toolkit);
            juce::File (args[5]).replaceWithData (c.data.data(), c.data.size());
            std::cout << c.fileName << " " << c.displayName << " slot " << c.slot << " fxid " << c.fxid << " " << c.data.size()
                      << " bytes " << c.info << "\n";
            return 0;
        }
        catch (const std::exception& e)
        {
            std::cerr << "error: " << e.what() << "\n";
            return 1;
        }
    }

    const auto dataDir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                             .getChildFile ("Application Support/Creative Sum/Stomp Pilot");
    Pedal pedal (dataDir, toolkit);
    pedal.connect();
    waitIdle (pedal);
    auto st = pedal.state();
    if (! st.connected)
    {
        std::cerr << "error: " << st.message << "\n";
        return 1;
    }
    std::cout << "connected: " << st.portName << ", firmware " << st.firmware << "\n";

    const auto cmd = args[0];
    const int a = args[1].getIntValue(), b = args[2].getIntValue(), c = args[3].getIntValue();
    if (cmd == "info")
        printPatch (pedal);
    else if (cmd == "scan")
    {
        st = pedal.state();
        for (auto& e : st.effects)
        {
            const auto info = pedal.effects().find (e.id);
            std::cout << (e.listed ? "  " : "x ") << e.file.paddedRight (' ', 13) << juce::String (e.size).paddedLeft (' ', 6)
                      << "  gid " << e.gid << " fxid " << e.fxid << " v" << e.version << "  " << (info ? info->name : "?")
                      << (info && info->stock ? "" : "  [custom]") << "\n";
        }
        std::cout << st.effects.size() << " effect files, " << st.fileCount << " files, " << st.usedBlocks << " of "
                  << PedalFiles::totalBlocks << " blocks, free bytes " << (st.freeBytes ? (int) *st.freeBytes : -1) << "\n";
    }
    else if (cmd == "names")
    {
        pedal.readAllNames();
        waitIdle (pedal);
        st = pedal.state();
        for (int i = 0; i < numPatches; ++i)
            std::cout << "  " << i + 1 << " " << st.names[(size_t) i] << "\n";
    }
    else if (cmd == "backup")
        pedal.backupAll();
    else if (cmd == "select")
        pedal.selectProgram (a - 1);
    else if (cmd == "knob")
        pedal.setKnob (a - 1, b - 1, c);
    else if (cmd == "on")
        pedal.setSlotOn (a - 1, b != 0);
    else if (cmd == "effect")
        pedal.setEffect (a - 1, (uint32_t) args[2].getLargeIntValue());
    else if (cmd == "write")
    {
        // write <bank.syx> <patch 1-50>: puts one patch of a backup into the edit buffer.
        juce::MemoryBlock mb;
        juce::File (args[1]).loadFileAsData (mb);
        const auto at = (size_t) (b - 1) * patchDumpSize;
        if (b >= 1 && at + patchDumpSize <= mb.getSize())
            pedal.writePatch (Bytes ((const uint8_t*) mb.getData() + at, (const uint8_t*) mb.getData() + at + patchDumpSize));
    }
    else if (cmd == "compare")
    {
        // compare <bank.syx> <1-50>: is the edit buffer the same patch as in the backup?
        juce::MemoryBlock mb;
        juce::File (args[1]).loadFileAsData (mb);
        const auto at = (size_t) (b - 1) * patchDumpSize;
        const Bytes saved ((const uint8_t*) mb.getData() + at, (const uint8_t*) mb.getData() + at + patchDumpSize);
        const auto now = pedal.state().raw;
        std::cout << (decodePatch (saved).fx == decodePatch (now).fx && decodePatch (saved).name == decodePatch (now).name
                          ? "same patch as the backup" : "DIFFERENT from the backup")
                  << (saved == now ? " (byte for byte)" : "") << "\n";
    }
    else if (cmd == "get")
        pedal.downloadFile (args[1], juce::File (args[2]));
    else if (cmd == "install")
        pedal.installEffectFile (juce::File (args[1]));
    else if (cmd == "remove")
    {
        auto names = args;
        names.remove (0);
        pedal.removeEffects (names);
    }
    else if (cmd == "putback")
    {
        for (auto& r : pedal.removedEffects (pedal.state()))
            if (r.file.getFileName().equalsIgnoreCase (args[1]))
            {
                pedal.putBack (r.file);
                break;
            }
    }
    else if (cmd == "removed")
    {
        for (auto& r : pedal.removedEffects (pedal.state()))
            std::cout << r.file.getFileName() << "  " << r.name << " (" << r.category << ")  " << r.file.getFullPathName() << "\n";
    }
    else if (cmd == "nam" || cmd == "cab")
        pedal.installConverted (cmd == "nam" ? Converter::Kind::nam : Converter::Kind::cab, juce::File (args[1]),
                                args[2].isNotEmpty() ? args[2] : Converter::shortNameFrom (args[1]), false);
    waitIdle (pedal);
    if (cmd == "select" || cmd == "knob" || cmd == "on" || cmd == "effect" || cmd == "write")
    {
        juce::Thread::sleep (300);
        pedal.reloadPatch();
        waitIdle (pedal);
        printPatch (pedal);
    }
    st = pedal.state();
    if (st.message.isNotEmpty())
        std::cout << (st.messageIsError ? "error: " : "") << st.message << "\n";
    pedal.disconnect();
    waitIdle (pedal);
    return st.messageIsError ? 1 : 0;
}

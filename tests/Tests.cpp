// Tests that need no pedal: codecs, effect files, effect list edits, NAM and cab conversion.
#include "core/Converter.h"
#include "core/EffectDb.h"
#include "core/Patch.h"
#include "core/PedalFiles.h"
#include <iostream>

using namespace pilot;

namespace
{
int failures = 0;

void check (bool ok, const std::string& what)
{
    std::cout << (ok ? "  ok   " : "  FAIL ") << what << "\n";
    if (! ok)
        ++failures;
}

Bytes fromHex (const juce::String& hex)
{
    Bytes b;
    for (auto& t : juce::StringArray::fromTokens (hex, " ", ""))
        if (t.isNotEmpty())
            b.push_back ((uint8_t) t.getHexValue32());
    return b;
}

Bytes load (const juce::File& f)
{
    juce::MemoryBlock mb;
    f.loadFileAsData (mb);
    return Bytes ((const uint8_t*) mb.getData(), (const uint8_t*) mb.getData() + mb.getSize());
}

// A patch the pedal sent (patch 49 of a factory bank).
const char* dumpHex =
    "F0 52 00 61 28 0A 10 00 00 04 0C 0C 01 00 00 00 00 00 00 00 00 00 00 00 00 00 21 03 00 12 12 05 10 01 00 40 03 "
    "00 00 00 00 00 00 00 00 24 00 41 00 00 32 03 2C 10 00 32 00 40 06 00 00 00 00 00 00 00 00 61 00 01 00 30 3A 08 "
    "01 14 00 00 10 40 06 00 00 00 00 12 00 00 41 00 00 32 03 00 00 00 19 70 40 06 00 00 00 00 00 00 00 00 01 00 00 "
    "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 40 15 0F 50 00 61 72 74 69 63 6C 65 00 56 72 00 F7";
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File toolkit (PILOT_TOOLKIT_DIR);

    std::cout << "SysEx helpers\n";
    {
        juce::Random r (1);
        Bytes data (1000);
        for (auto& b : data)
            b = (uint8_t) r.nextInt (256);
        const auto packed = pack7 (data);
        bool seven = true;
        for (auto b : packed)
            seven = seven && b < 0x80;
        check (seven, "packed bytes are 7-bit");
        check (unpack7 (packed.data(), packed.size()) == data, "pack/unpack round trip");
        const Bytes nine { '1', '2', '3', '4', '5', '6', '7', '8', '9' };
        check (crc32 (nine) == 0xcbf43926u, "CRC-32 check value");
    }

    std::cout << "Patch codec\n";
    {
        const auto d = fromHex (dumpHex);
        check (isPatchDump (d), "146-byte dump recognised");
        const auto p = decodePatch (d);
        std::cout << "       name \"" << p.name << "\" maxfx " << p.maxfx << " ids";
        for (int s = 0; s < numSlots; ++s)
            std::cout << " " << p.effectId (s);
        std::cout << "\n";
        check (encodePatch (p, d) == d, "decode then encode gives the same bytes");

        for (int s = 0; s < numSlots; ++s)
            for (int k = 0; k < numKnobs; ++k)
                for (uint32_t v : { 0u, 1u, 77u, 127u, 150u })
                {
                    if (s == 4 && k == 8 && v > 127)
                        continue; // that field is 7 bits in the table
                    auto q = p;
                    q.fx[(size_t) s][(size_t) k + 2] = v;
                    const auto back = decodePatch (encodePatch (q, d));
                    if (back.fx != q.fx)
                    {
                        check (false, "knob " + std::to_string (k + 1) + " of slot " + std::to_string (s + 1) + " = " + std::to_string (v));
                        goto knobsDone;
                    }
                }
        check (true, "every knob of every slot round-trips");
    knobsDone:
        auto q = p;
        q.name = "Hello";
        check (decodePatch (encodePatch (q, d)).name == "Hello", "rename");
        q.fx[3][1] = patchEffectId (473, 8);
        check (decodePatch (encodePatch (q, d)).effectId (3) == patchEffectId (473, 8), "effect id in slot 4");
    }

    std::cout << "Effect files\n";
    {
        const auto zdl = load (toolkit.getChildFile ("dist/Arrakis.ZDL"));
        const auto h = readZdlHeader (zdl);
        check (h && h->gid == 8 && h->fxid == 473, "header of Arrakis.ZDL");
        const auto info = parseZdl (zdl);
        check (info && info->name == "Arrakis" && info->knobs.size() == 2 && info->knobs[0].name == "Detun", "knob table of Arrakis.ZDL");
        check (info && info->id == 1077019408u, "patch id from the header");

        EffectDb db;
        check (db.loadCommunityDb (toolkit.getChildFile ("tools/effects_db.json")).wasOk(), "community effect list loads");
        check (db.size() > 500, "with stock, custom and generated slots (" + std::to_string (db.size()) + ")");
        const auto nam20 = db.find (patchEffectId (namFxid (20), 8));
        check (nam20 && nam20->namSlot == 20 && nam20->knobs.size() == 7, "generated NAM slot 20");
        db.loadDescriptions (toolkit.getChildFile ("EFFECTS.md"));
        const auto chimera = db.find (patchEffectId (418, 8));
        check (chimera && chimera->category == "Filter" && chimera->about.containsIgnoreCase ("talkbox"), "Chimera is a Filter, with its description");
        {
            const auto index = juce::JSON::parse (toolkit.getChildFile ("dist/index.json"));
            int described = 0, total = 0;
            if (auto* list = index["effects"].getArray())
                for (auto& v : *list)
                    if (auto e = db.find (patchEffectId ((int) v["fxid"], (int) v["gid"])))
                    {
                        ++total;
                        described += e->about.isNotEmpty() ? 1 : 0;
                    }
            check (total > 40 && described == total, "every community effect has a description (" + std::to_string (described) + " of " + std::to_string (total) + ")");
        }
        check (namSlotOf (namFxid (5)) == 5 && namSlotOf (namFxid (150)) == 150 && cabSlotOf (cabFxid (40)) == 40, "slot <-> effect number");
    }

    std::cout << "Effect list\n";
    {
        Bytes list (PedalFiles::effectListSize, 0);
        size_t at = 0;
        auto put = [&] (const std::string& s) { for (auto c : s) list[at++] = (uint8_t) c; };
        for (int g : { 6, 8 })
        {
            put (">>>");
            list[at++] = 0;
            list[at++] = (uint8_t) g;
            at += 8;
            for (auto n : { "AAA.ZDL", "BBB.ZDL" })
            {
                put (n);
                at += 13 - strlen (n);
            }
            put ("<<<");
            at += 10;
        }
        check (PedalFiles::records (list).size() == 4, "records found");
        const auto added = PedalFiles::listWith (list, 8, "NAM1TEST.ZDL");
        const auto recs = PedalFiles::records (added);
        check (added.size() == list.size() && recs.size() == 5 && recs[4].name == "NAM1TEST.ZDL", "record added at the end of its group");
        check (PedalFiles::listWithout (added, "NAM1TEST.ZDL") == list, "and removed again");
        const auto between = PedalFiles::records (PedalFiles::listWith (list, 8, "PUTBACK.ZDL", "AAA.ZDL"));
        check (between.size() == 5 && between[3].name == "PUTBACK.ZDL" && between[3].gid == 8 && between[4].name == "BBB.ZDL",
               "put back after a named record of its group");
        const auto first = PedalFiles::records (PedalFiles::listWith (list, 8, "PUTBACK.ZDL", "<first>"));
        check (first.size() == 5 && first[2].name == "PUTBACK.ZDL" && first[3].name == "AAA.ZDL", "put back first in its group");
        const auto unknown = PedalFiles::records (PedalFiles::listWith (list, 6, "PUTBACK.ZDL", "NOPE.ZDL"));
        check (unknown.size() == 5 && unknown[2].name == "PUTBACK.ZDL" && unknown[2].gid == 6, "an unknown record falls back to the end of the group");
    }

    std::cout << "Conversion (Node.js)\n";
    if (! Converter::findNode().existsAsFile())
        std::cout << "  skip: Node.js not installed\n";
    else
    {
        const juce::File fixtures (PILOT_TEST_DIR "/fixtures");
        try
        {
            const auto c = Converter::convert (Converter::Kind::nam, fixtures.getChildFile ("synthetic.nam"), 20, "Synth", toolkit);
            const auto h = readZdlHeader (c.data);
            check (h && h->fxid == namFxid (20) && c.fileName == "NAM20Syn.ZDL", "NAM capture -> " + c.fileName.toStdString());
        }
        catch (const std::exception& e) { check (false, std::string ("NAM conversion: ") + e.what()); }
        try
        {
            const auto c = Converter::convert (Converter::Kind::cab, fixtures.getChildFile ("synthetic-cab.wav"), 3, "Box", toolkit);
            const auto h = readZdlHeader (c.data);
            check (h && h->fxid == cabFxid (3), "cab IR -> " + c.fileName.toStdString() + ", " + c.info.toStdString());
        }
        catch (const std::exception& e) { check (false, std::string ("cab conversion: ") + e.what()); }
        try
        {
            Converter::convert (Converter::Kind::nam, fixtures.getChildFile ("synthetic-cab.wav"), 20, "Bad", toolkit);
            check (false, "a WAV given as a NAM capture is refused");
        }
        catch (const std::exception&) { check (true, "a WAV given as a NAM capture is refused"); }
    }

    std::cout << (failures ? std::to_string (failures) + " FAILED\n" : "all passed\n");
    return failures ? 1 : 0;
}

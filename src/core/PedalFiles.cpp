#include "PedalFiles.h"

namespace pilot
{
namespace
{
uint32_t from7 (const Bytes& m, size_t at, int groups)
{
    uint32_t v = 0;
    for (int i = 0; i < groups; ++i)
        v |= (uint32_t) (m[at + (size_t) i] & 0x7f) << (7 * i);
    return v;
}

// A reply to a file command: F0 52 00 61 60 04 <sub> ...
bool isFileReply (const std::optional<Bytes>& r, uint8_t sub)
{
    return r && r->size() > 7 && (*r)[4] == 0x60 && (*r)[5] == 0x04 && (sub == 0 || (*r)[6] == sub);
}

Bytes cat (Bytes a, const Bytes& b)
{
    a.insert (a.end(), b.begin(), b.end());
    return a;
}
} // namespace

Bytes PedalFiles::nameBytes (const juce::String& n)
{
    Bytes b;
    for (auto c : n.toStdString())
        b.push_back ((uint8_t) c);
    b.push_back (0);
    return b;
}

void PedalFiles::closeFile()
{
    ask ({ 0x60, 0x21, 0x40, 0, 0, 0, 0 });
    ask ({ 0x60, 0x09 });
}

std::vector<PedalFile> PedalFiles::list()
{
    std::vector<PedalFile> files;
    auto r = ask (cat ({ 0x60, 0x25, 0, 0 }, nameBytes ("*")));
    for (int g = 0; g < 600 && isFileReply (r, 0); ++g)
    {
        const auto& m = *r;
        if (m.size() < 36)
            break;
        juce::String name;
        for (size_t i = 15; i < 27 && m[i] != 0; ++i)
            name << juce::String::charToString ((juce::juce_wchar) m[i]);
        if (name.isEmpty())
            break;
        files.push_back ({ name, from7 (m, 30, 5), std::nullopt, false });
        r = ask (cat ({ 0x60, 0x26, 0, 0 }, nameBytes ("*")));
    }
    closeFile();
    if (files.empty())
        throw PedalError ("The pedal listed no files.");
    return files;
}

std::optional<uint32_t> PedalFiles::freeBytes()
{
    const auto r = ask ({ 0x60, 0x29, 0, 0, 0, 0, 0 });
    if (! r || r->size() < 22 || (*r)[4] != 0x60 || (*r)[5] != 0x04)
        return std::nullopt;
    return from7 (*r, 16, 5);
}

Bytes PedalFiles::read (const juce::String& name, int maxBlocks, const Progress& progress)
{
    Bytes out;
    ask (cat ({ 0x60, 0x20, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, nameBytes (name)));
    for (int b = 0; b < maxBlocks; ++b)
    {
        ask ({ 0x60, 0x05, 0 });
        ask ({ 0x60, 0x22, 0x14, 0x2f, 0x60, 0, 0x0c, 0, 0x04, 0, 0, 0 });
        // The data block comes in the reply to the step after the read request.
        const auto r = ask ({ 0x60, 0x05, 0 });
        if (! isFileReply (r, 0x22) || r->size() < 17)
            break;
        const auto& m = *r;
        const size_t len = (size_t) (m[9] + m[10] * 128);
        if (len == 0)
            break;
        const size_t packed = len + len / 7 + 1;
        if (11 + packed > m.size())
        {
            closeFile();
            throw PedalError ("Reading " + name.toStdString() + ": a block came back short.");
        }
        auto data = unpack7 (&m[11], std::min (packed, m.size() - 11 - 6));
        data.resize (std::min (data.size(), len));
        const uint32_t stored = from7 (m, m.size() - 6, 5);
        if ((stored ^ 0xffffffffu) != crc32 (data))
        {
            closeFile();
            throw PedalError ("Reading " + name.toStdString() + ": a block failed its checksum.");
        }
        out.insert (out.end(), data.begin(), data.end());
        if (progress)
            progress (out.size());
    }
    closeFile();
    return out;
}

void PedalFiles::write (const juce::String& name, const Bytes& data, const Progress& progress)
{
    for (const auto& body : { cat ({ 0x60, 0x25, 0, 0 }, nameBytes (name)),
                              Bytes { 0x60, 0x05, 0 },
                              Bytes { 0x60, 0x27 },
                              cat ({ 0x60, 0x24 }, nameBytes (name)),
                              cat ({ 0x60, 0x20, 0x01, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, nameBytes (name)),
                              Bytes { 0x60, 0x05, 0 } })
        if (! ask (body))
        {
            closeFile();
            throw PedalError ("No reply from the pedal before writing " + name.toStdString() + "; nothing was written.");
        }

    for (size_t at = 0; at < data.size(); at += 512)
    {
        const Bytes part (data.begin() + (long) at, data.begin() + (long) std::min (data.size(), at + 512));
        const uint32_t crc = crc32 (part) ^ 0xffffffffu;
        Bytes block { 0x60, 0x23, 0x40, 0, 0, 0, 0, (uint8_t) (part.size() & 0x7f), (uint8_t) ((part.size() >> 7) & 0x7f), 0, 0, 0 };
        const auto packed = pack7 (part);
        block.insert (block.end(), packed.begin(), packed.end());
        for (int i = 0; i < 5; ++i)
            block.push_back ((uint8_t) ((crc >> (7 * i)) & (i == 4 ? 0x0f : 0x7f)));
        if (! ask (block, 3000) || ! ask ({ 0x60, 0x05, 0 }))
        {
            closeFile();
            throw PedalError ("The pedal stopped answering while writing " + name.toStdString() + ".");
        }
        if (progress)
            progress (at + part.size());
    }
    closeFile();

    const auto back = read (name);
    if (back != data)
        throw PedalError (name.toStdString() + " read back different from what was written.");
}

void PedalFiles::remove (const juce::String& name)
{
    ask (cat ({ 0x60, 0x25, 0, 0 }, nameBytes (name)));
    ask ({ 0x60, 0x05, 0 });
    ask ({ 0x60, 0x27 });
    ask (cat ({ 0x60, 0x24 }, nameBytes (name)));
    closeFile();
}

std::vector<PedalFiles::Record> PedalFiles::records (const Bytes& list)
{
    std::vector<Record> out;
    auto isOpen = [&] (size_t at) { return list[at] == 0x3e && list[at + 1] == 0x3e && list[at + 2] == 0x3e && list[at + 3] == 0; };
    auto isClose = [&] (size_t at) { return list[at] == 0x3c && list[at + 1] == 0x3c && list[at + 2] == 0x3c && list[at + 3] == 0; };
    for (size_t at = 0; at + 13 <= list.size();)
    {
        if (! isOpen (at)) { ++at; continue; }
        const int gid = at + 4 < list.size() ? list[at + 4] : 0;
        size_t r = at + 13;
        for (; r + 13 <= list.size() && ! isClose (r); r += 13)
        {
            juce::String name;
            for (size_t i = 0; i < 12 && list[r + i] != 0; ++i)
                name << juce::String::charToString ((juce::juce_wchar) list[r + i]);
            out.push_back ({ r, name, gid });
        }
        at = r + 13;
    }
    return out;
}

bool PedalFiles::listHas (const Bytes& list, const juce::String& name)
{
    for (auto& r : records (list))
        if (r.name.equalsIgnoreCase (name))
            return true;
    return false;
}

Bytes PedalFiles::listWith (const Bytes& list, int gid, const juce::String& name, const juce::String& after)
{
    for (size_t at = 0; at + 4 < list.size(); ++at)
    {
        if (! (list[at] == 0x3e && list[at + 1] == 0x3e && list[at + 2] == 0x3e && list[at + 3] == 0 && list[at + 4] == gid))
            continue;
        for (size_t end = at + 13; end + 3 < list.size(); end += 13)
            if (list[end] == 0x3c && list[end + 1] == 0x3c && list[end + 2] == 0x3c && list[end + 3] == 0)
            {
                for (size_t i = list.size() - 13; i < list.size(); ++i)
                    if (list[i] != 0)
                        throw PedalError ("The pedal's effect list is full.");
                if (after == "<first>")
                    end = at + 13;
                else if (after.isNotEmpty())
                    for (auto& r : records (list))
                        if (r.gid == gid && r.at > at && r.at < end && r.name.equalsIgnoreCase (after))
                            end = r.at + 13;
                Bytes out (list.begin(), list.begin() + (long) end);
                for (int i = 0; i < 13; ++i)
                    out.push_back (i < name.length() ? (uint8_t) name[i] : 0);
                out.insert (out.end(), list.begin() + (long) end, list.end() - 13);
                return out;
            }
        break;
    }
    throw PedalError ("The effect list has no section for group " + std::to_string (gid) + ".");
}

Bytes PedalFiles::listWithout (const Bytes& list, const juce::String& name)
{
    for (auto& r : records (list))
        if (r.name.equalsIgnoreCase (name))
        {
            Bytes out (list.begin(), list.begin() + (long) r.at);
            out.insert (out.end(), list.begin() + (long) r.at + 13, list.end());
            out.resize (list.size(), 0);
            return out;
        }
    return {};
}
} // namespace pilot

#pragma once

#include "EffectDb.h"
#include "PedalLink.h"
#include <stdexcept>

namespace pilot
{
struct PedalError : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

struct PedalFile
{
    juce::String name;
    uint32_t size = 0;
    std::optional<ZdlHeader> header; // read on demand, for effect files
    bool headerRead = false;
};

// The pedal's own file commands (SysEx 0x60), in normal mode: list, read, write and delete
// single files. Installing an effect is "write the .ZDL, then add it to FLST_SEQ.ZDT".
class PedalFiles
{
public:
    using Progress = std::function<void (size_t done)>;

    explicit PedalFiles (PedalLink& l) : link (l) {}

    std::vector<PedalFile> list();
    std::optional<uint32_t> freeBytes();
    Bytes read (const juce::String& name, int maxBlocks = 256, const Progress& progress = {});
    // Writes and reads back; throws PedalError if anything differs.
    void write (const juce::String& name, const Bytes& data, const Progress& progress = {});
    void remove (const juce::String& name);

    static inline const juce::String effectList { "FLST_SEQ.ZDT" };
    static constexpr size_t effectListSize = 4108;

    // FLST_SEQ.ZDT: sections '>>>' 00 <group> + 8 x 00, 13-byte records (name padded to 12, then
    // 00), closed by '<<<' 00. The record order is the order the pedal lists effects in.
    struct Record { size_t at; juce::String name; int gid; };
    static std::vector<Record> records (const Bytes& list);
    static bool listHas (const Bytes& list, const juce::String& name);
    // Adds `name` to group `gid`: right after the record `after` when that is in the group,
    // first in the group when `after` is "<first>", otherwise at the end of the group.
    static Bytes listWith (const Bytes& list, int gid, const juce::String& name, const juce::String& after = {});
    static Bytes listWithout (const Bytes& list, const juce::String& name);

    // Storage: 700 blocks of 4090 data bytes and 200 file slots on firmware 2.10.
    static constexpr int totalBlocks = 700, maxFiles = 200, spareBlocks = 3, blockData = 4090;
    static int blocksFor (uint32_t bytes) { return std::max (1, (int) ((bytes + blockData - 1) / blockData)); }

private:
    std::optional<Bytes> ask (const Bytes& body, int timeoutMs = 1500) { return link.askCommand (body, timeoutMs); }
    void closeFile();
    static Bytes nameBytes (const juce::String& n);

    PedalLink& link;
};
} // namespace pilot

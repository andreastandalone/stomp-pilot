#pragma once

#include "Bytes.h"
#include <array>
#include <string>

namespace pilot
{
inline constexpr int numSlots = 6;
inline constexpr int numKnobs = 9;
inline constexpr int numPatches = 50;
inline constexpr size_t patchDumpSize = 146;

// One effect slot as the patch stores it: field 0 = on/off, 1 = effect id, 2..10 = knobs 1..9.
using SlotFields = std::array<uint32_t, 11>;

// A patch decoded from the pedal's 146-byte dump (SysEx command 0x28).
struct Patch
{
    std::string name;
    std::array<SlotFields, numSlots> fx {};
    int maxfx = 0; // how many slots the pedal honours
    int curfx = 0; // the slot on the pedal's screen
    int dsp = 0;

    bool slotOn (int s) const { return fx[(size_t) s][0] != 0; }
    uint32_t effectId (int s) const { return fx[(size_t) s][1]; }
    uint32_t knob (int s, int k) const { return fx[(size_t) s][(size_t) k + 2]; }
};

bool isPatchDump (const Bytes& sysex);
Patch decodePatch (const Bytes& dump);

// Writes `p` on top of `base` (the last dump the pedal sent): the tables cover only part of the
// 146 bytes, and the rest must survive untouched or the pedal ignores the edit.
Bytes encodePatch (const Patch& p, const Bytes& base);

// Effect id inside a patch, from the ZDL header's group id and effect number.
inline uint32_t patchEffectId (int fxid, int gid)
{
    return (uint32_t) (((fxid & 0x3f) << 17) | (((fxid >> 6) & 1) << 30) | (((fxid >> 7) & 7) << 8) | (gid << 1));
}
} // namespace pilot

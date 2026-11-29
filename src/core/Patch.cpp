#include "Patch.h"
#include "PatchBits.h"
#include <algorithm>
#include <cassert>

namespace pilot
{
namespace
{
constexpr int nameBytes[10] { 132, 134, 135, 136, 137, 138, 139, 140, 142, 143 };
constexpr int nonZeroFlag = 999;

uint32_t getField (const Bytes& d, const bits::Field& f)
{
    uint32_t v = 0;
    for (int i = 0; i < f.count; ++i)
    {
        const auto& p = f.pieces[i];
        if (p.shift == nonZeroFlag || (size_t) p.byte >= d.size())
            continue;
        const uint32_t x = d[(size_t) p.byte] & (uint32_t) p.mask;
        v |= p.shift >= 0 ? (x << p.shift) : (x >> -p.shift);
    }
    return v;
}

void setField (Bytes& d, const bits::Field& f, uint32_t value)
{
    for (int i = 0; i < f.count; ++i)
    {
        const auto& p = f.pieces[i];
        if ((size_t) p.byte >= d.size())
            continue;
        auto& b = d[(size_t) p.byte];
        if (p.shift == nonZeroFlag)
        {
            b = (uint8_t) ((b & ~p.mask) | (value ? p.mask : 0));
            continue;
        }
        const uint32_t x = p.shift >= 0 ? (value >> p.shift) : (value << -p.shift);
        b = (uint8_t) ((b & ~p.mask) | (x & (uint32_t) p.mask));
    }
}
} // namespace

bool isPatchDump (const Bytes& s)
{
    return s.size() == patchDumpSize && s[0] == 0xf0 && s[1] == 0x52 && s[4] == 0x28 && s.back() == 0xf7;
}

Patch decodePatch (const Bytes& d)
{
    Patch p;
    for (int i : nameBytes)
    {
        const auto c = (size_t) i < d.size() ? d[(size_t) i] : 0;
        p.name += (c >= 0x20 && c <= 0x7e) ? (char) c : ' ';
    }
    while (! p.name.empty() && p.name.back() == ' ')
        p.name.pop_back();

    for (size_t s = 0; s < numSlots; ++s)
        for (size_t k = 0; k < 11; ++k)
            p.fx[s][k] = getField (d, bits::table[s][k]);

    if (d.size() >= patchDumpSize)
    {
        p.maxfx = (d[130] & 0x1c) >> 2;
        p.curfx = 6 - (((d[130] & 1) << 2) + ((d[125] & 8) >> 2) + ((d[129] & 0x40) >> 6));
        p.dsp = d[129] & 0x3f;
    }
    return p;
}

Bytes encodePatch (const Patch& p, const Bytes& base)
{
    assert (base.size() == patchDumpSize);
    Bytes d = base;
    const auto old = decodePatch (base);

    if (p.name != old.name)
    {
        std::string nm = p.name.substr (0, 10);
        nm.resize (10, ' ');
        for (size_t i = 0; i < 10; ++i)
            d[(size_t) nameBytes[i]] = (uint8_t) (nm[i] & 0x7f);
        // Bytes 125 bit 6, 133 and 141 bits 0-1 carry bit 7 of the name characters.
        d[125] &= (uint8_t) ~0x40;
        d[133] = 0;
        d[141] &= (uint8_t) ~0x03;
    }

    for (size_t s = 0; s < numSlots; ++s)
        for (size_t k = 0; k < 11; ++k)
            setField (d, bits::table[s][k], p.fx[s][k]);

    // Non-zero flags are write-only: keep the pedal's own bit rather than guess it.
    for (const auto& slot : bits::table)
        for (const auto& f : slot)
            for (int i = 0; i < f.count; ++i)
                if (f.pieces[i].shift == nonZeroFlag)
                {
                    const auto byte = (size_t) f.pieces[i].byte, mask = (size_t) f.pieces[i].mask;
                    d[byte] = (uint8_t) ((d[byte] & ~mask) | (base[byte] & mask));
                }

    // maxfx tells the pedal how many slots to honour: only ever raise it, never lower it below
    // what the pedal reported, or it drops the later slots.
    int hi = 5;
    while (hi > 0 && p.fx[(size_t) hi][1] == 0)
        --hi;
    const int wantMax = p.fx[(size_t) hi][1] == 0 ? 0 : std::min (6, hi + 1);
    const int newMax = std::max (wantMax, (base[130] & 0x1c) >> 2);
    if (newMax > 0)
        d[130] = (uint8_t) ((d[130] & ~0x1c) | (newMax << 2));

    const int c = std::max (0, 6 - std::min (p.curfx, 6));
    d[129] = (uint8_t) ((d[129] & ~0x40) | ((c & 1) << 6));
    d[125] = (uint8_t) ((d[125] & ~0x08) | ((c & 2) << 2));
    d[130] = (uint8_t) ((d[130] & ~0x01) | ((c & 4) >> 2));
    return d;
}
} // namespace pilot

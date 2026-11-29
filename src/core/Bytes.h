#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pilot
{
using Bytes = std::vector<uint8_t>;

// SysEx can only carry 7-bit bytes. The pedal's file transfers pack every 7 bytes into 8: a
// leading byte collects the high bits (first byte's bit in bit 6), then the 7 low halves.
inline Bytes pack7 (const Bytes& in)
{
    Bytes out;
    out.reserve (in.size() + in.size() / 7 + 1);
    for (size_t i = 0; i < in.size(); i += 7)
    {
        uint8_t hi = 0;
        const size_t n = std::min<size_t> (7, in.size() - i);
        for (size_t j = 0; j < n; ++j)
            if (in[i + j] & 0x80)
                hi |= (uint8_t) (1 << (6 - j));
        out.push_back (hi);
        for (size_t j = 0; j < n; ++j)
            out.push_back (in[i + j] & 0x7f);
    }
    return out;
}

inline Bytes unpack7 (const uint8_t* in, size_t size)
{
    Bytes out;
    out.reserve (size);
    for (size_t i = 0; i < size; i += 8)
        for (size_t j = 1; j < 8 && i + j < size; ++j)
            out.push_back ((uint8_t) (in[i + j] | ((in[i] & (1 << (7 - j))) ? 0x80 : 0)));
    return out;
}

inline uint32_t crc32 (const uint8_t* data, size_t size)
{
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < size; ++i)
    {
        c ^= data[i];
        for (int k = 0; k < 8; ++k)
            c = (c & 1) ? (c >> 1) ^ 0xedb88320u : c >> 1;
    }
    return c ^ 0xffffffffu;
}

inline uint32_t crc32 (const Bytes& b) { return crc32 (b.data(), b.size()); }

inline uint32_t readU32le (const uint8_t* p) { return (uint32_t) p[0] | (uint32_t) p[1] << 8 | (uint32_t) p[2] << 16 | (uint32_t) p[3] << 24; }

inline std::string toHex (const Bytes& b)
{
    static const char* digits = "0123456789ABCDEF";
    std::string s;
    for (size_t i = 0; i < b.size(); ++i)
    {
        if (i) s += ' ';
        s += digits[b[i] >> 4];
        s += digits[b[i] & 15];
    }
    return s;
}
} // namespace pilot

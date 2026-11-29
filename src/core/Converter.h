#pragma once

#include "Bytes.h"
#include <juce_core/juce_core.h>

namespace pilot
{
// NAM captures and cabinet IRs become effect files through the community toolkit's loaders,
// run with Node.js (tools/convert.cjs).
struct Converted
{
    Bytes data;
    juce::String fileName, displayName, info;
    int slot = 0, fxid = 0;
};

class Converter
{
public:
    enum class Kind { nam, cab };

    static juce::File findNode();
    // A short name the pedal can show: 1-8 letters, digits, '-' or '_', starting with a letter.
    static juce::String shortNameFrom (const juce::String& fileName);
    // Throws PedalError with a readable message on failure.
    static Converted convert (Kind kind, const juce::File& input, int slot, const juce::String& shortName,
                              const juce::File& toolkitDir, bool eco = false);
};
} // namespace pilot

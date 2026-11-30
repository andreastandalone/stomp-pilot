#pragma once

#include "Bytes.h"
#include "Patch.h"
#include <juce_core/juce_core.h>
#include <map>
#include <shared_mutex>
#include <optional>

namespace pilot
{
struct KnobInfo
{
    juce::String name;
    int max = 100;
    int def = 0;
};

struct EffectInfo
{
    uint32_t id = 0; // as stored in a patch
    int gid = 0, fxid = 0;
    juce::String name, category, credit;
    juce::String about; // what it does, in a sentence (community effects)
    std::vector<KnobInfo> knobs;
    float cost = 0.0f; // declared DSP cost; the pedal refuses a patch above about 228
    bool stock = false;
    int namSlot = 0, cabSlot = 0;
};

// The header of an effect file (.ZDL): group, effect number and version.
struct ZdlHeader
{
    int gid = 0, fxid = 0;
    juce::String version;
    uint32_t id() const;
};

std::optional<ZdlHeader> readZdlHeader (const Bytes& file);

// Reads the knob table straight out of a whole effect file (the 0x30-byte descriptor entries
// that start with "OnOff"), so effects nobody listed still get their knob names and ranges.
std::optional<EffectInfo> parseZdl (const Bytes& file);

juce::String categoryName (int gid);

inline constexpr float dspBudget = 228.0f;

// Every effect we know by its patch id: the community database first, then whatever the pedal's
// own files add (parsed from the ZDLs and cached).
class EffectDb
{
public:
    // effects_db.json from the community toolkit.
    juce::Result loadCommunityDb (const juce::File& json);
    void add (const EffectInfo& e);
    // The community effects all sit in the pedal's Delay group, whatever they do. EFFECTS.md
    // says what each one is: take the kind of effect and its description from there.
    void loadDescriptions (const juce::File& effectsMd);
    // A copy: the pedal's thread adds effects while the interface reads them.
    std::optional<EffectInfo> find (uint32_t id) const;
    size_t size() const;

    juce::var toVar (const std::vector<uint32_t>& ids) const;
    void addFromVar (const juce::var& v);

private:
    mutable std::shared_mutex lock;
    std::map<uint32_t, EffectInfo> byId;
};

// Capture and cabinet slots of the community NAM / cab engines, from their effect numbers.
int namSlotOf (int fxid);
int cabSlotOf (int fxid);
int namFxid (int slot);
int cabFxid (int slot);
} // namespace pilot

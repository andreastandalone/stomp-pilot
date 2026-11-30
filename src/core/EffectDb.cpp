#include "EffectDb.h"

namespace pilot
{
uint32_t ZdlHeader::id() const { return patchEffectId (fxid, gid); }

juce::String categoryName (int gid)
{
    switch (gid)
    {
        case 1: return "Dynamics";
        case 2: return "Filter";
        case 3: return "Drive";
        case 4: return "Amp";
        case 5: return "Pedal";
        case 6: return "Modulation";
        case 7: return "SFX";
        case 8: return "Delay";
        case 9: return "Reverb";
        default: return "Group " + juce::String (gid);
    }
}

std::optional<ZdlHeader> readZdlHeader (const Bytes& b)
{
    if (b.size() < 0x50 || std::string (b.begin() + 4, b.begin() + 8) != "SIZE")
        return std::nullopt;
    // The ELF follows the header, whose length is the word at 0x0C plus 0x14.
    const size_t e = 0x14 + readU32le (&b[12]);
    if (e < 0x4c || e + 4 > b.size() || b[e] != 0x7f || std::string (b.begin() + (long) e + 1, b.begin() + (long) e + 4) != "ELF")
        return std::nullopt;
    ZdlHeader h;
    h.gid = b[0x3c];
    h.fxid = b[0x40] | (b[0x41] << 8);
    h.version = juce::String (std::string (b.begin() + 0x44, b.begin() + 0x48)).trim();
    return h;
}

std::optional<EffectInfo> parseZdl (const Bytes& data)
{
    const auto header = readZdlHeader (data);
    if (! header)
        return std::nullopt;

    struct Entry { juce::String name; uint32_t max, def, flags; };
    auto walk = [&] (size_t off) -> std::vector<Entry>
    {
        std::vector<Entry> entries;
        for (;;)
        {
            if (off + 0x30 > data.size())
                return {};
            juce::String nm;
            for (size_t i = 0; i < 10 && data[off + i] != 0; ++i)
            {
                const auto c = data[off + i];
                if (c == 0x1f) { nm << "Hz"; continue; } // a glyph in the pedal's font
                if (c < 0x20 || c > 0x7e) return {};
                nm << juce::String::charToString ((juce::juce_wchar) c);
            }
            Entry e { nm, readU32le (&data[off + 0x0c]), readU32le (&data[off + 0x10]), readU32le (&data[off + 0x2c]) };
            entries.push_back (e);
            off += 0x30;
            if (e.flags & 0x04)
                return entries;
            if (entries.size() > 12)
                return {};
        }
    };

    static const char onOff[] = "OnOff";
    for (size_t i = 0; i + 6 <= data.size(); ++i)
    {
        if (std::memcmp (&data[i], onOff, 6) != 0)
            continue;
        auto entries = walk (i);
        if (entries.size() < 2 || entries[1].max != 0xffffffffu)
            continue;
        EffectInfo info;
        info.gid = header->gid;
        info.fxid = header->fxid;
        info.id = header->id();
        info.name = entries[1].name;
        info.category = categoryName (info.gid);
        float cost = 0;
        if (i + 0x30 + 0x2c <= data.size())
            std::memcpy (&cost, &data[i + 0x30 + 0x28], 4);
        info.cost = (cost > 0 && cost < 1000) ? cost : 0.0f;
        for (size_t k = 2; k < entries.size(); ++k)
            if (entries[k].name.isNotEmpty() && entries[k].max != 0xffffffffu)
                info.knobs.push_back ({ entries[k].name, (int) entries[k].max, (int) entries[k].def });
        info.namSlot = header->gid == 8 ? namSlotOf (header->fxid) : 0;
        info.cabSlot = header->gid == 8 ? cabSlotOf (header->fxid) : 0;
        return info;
    }
    return std::nullopt;
}

int namSlotOf (int f) { return f >= 900 && f <= 907 ? f - 899 : f >= 950 && f <= 957 ? f - 941 : f >= 500 && f <= 699 ? f - 483 : 0; }
int cabSlotOf (int f) { return f >= 930 && f <= 945 ? f - 929 : f >= 700 && f <= 899 ? f - 683 : 0; }
int namFxid (int s) { return s <= 8 ? 899 + s : s <= 16 ? 941 + s : 483 + s; }
int cabFxid (int s) { return s <= 16 ? 929 + s : 683 + s; }

namespace
{
EffectInfo fromVar (const juce::var& v, bool stock)
{
    EffectInfo e;
    e.id = (uint32_t) (juce::int64) v["id"];
    e.gid = v["gid"];
    e.fxid = v["fxid"];
    e.name = v["name"].toString();
    e.category = v["category"].toString();
    e.credit = v["credit"].toString();
    e.about = v["about"].toString();
    e.cost = (float) (double) v["cost"];
    e.namSlot = v["namSlot"];
    e.cabSlot = v["cabSlot"];
    e.stock = stock || (bool) v["stock"];
    if (auto* ps = v["params"].getArray())
        for (auto& p : *ps)
            e.knobs.push_back ({ p["name"].toString(), (int) p["max"], (int) p["default"] });
    return e;
}
} // namespace

juce::Result EffectDb::loadCommunityDb (const juce::File& json)
{
    const auto root = juce::JSON::parse (json.loadFileAsString());
    if (! root.isObject())
        return juce::Result::fail ("Could not read the effect list " + json.getFullPathName());

    for (const char* group : { "stock", "custom" })
        if (auto* list = root[group].getArray())
            for (auto& v : *list)
                add (fromVar (v, juce::String (group) == "stock"));

    // NAM and cab slots past the first 16 are made from slot 1's entry.
    if (auto* gen = root["generated"].getDynamicObject())
        for (auto& g : gen->getProperties())
        {
            const auto key = g.value["key"].toString();
            const int first = g.value["first"], last = g.value["last"], offset = g.value["fxidOffset"], proto = g.value["proto"];
            const auto label = g.value["label"].toString();
            std::optional<EffectInfo> model;
            {
                std::shared_lock<std::shared_mutex> readLock (lock);
                for (auto& [id, e] : byId)
                    if ((key == "namSlot" ? e.namSlot : e.cabSlot) == proto)
                        model = e;
            }
            if (! model)
                continue;
            const auto base = *model;
            for (int s = first; s <= last; ++s)
            {
                auto e = base;
                e.fxid = offset + s;
                e.id = patchEffectId (e.fxid, 8);
                (key == "namSlot" ? e.namSlot : e.cabSlot) = s;
                e.name = label.replace ("%d", juce::String (s));
                if (! find (e.id))
                    add (e);
            }
        }
    return juce::Result::ok();
}

void EffectDb::loadDescriptions (const juce::File& effectsMd)
{
    // EFFECTS.md sections, as the pedal's own categories.
    const std::map<juce::String, juce::String> family {
        { "Delays and loopers", "Delay" }, { "Reverbs", "Reverb" }, { "Pitch, modulation and texture", "Modulation" },
        { "Drive and lo-fi", "Drive" }, { "Filters, resonators and voices", "Filter" }, { "Live screens", "SFX" } };
    // The Matujuice pack is one section; sorted here by what each effect does.
    const std::map<juce::String, juce::String> matujuice {
        { "wavefold", "Drive" }, { "dualshft", "Modulation" }, { "choral", "Modulation" }, { "eugate", "Dynamics" },
        { "dubsiren", "SFX" }, { "sgnl", "Drive" }, { "scrub", "Delay" }, { "griddly", "Delay" }, { "synceq", "Filter" },
        { "breather", "Dynamics" }, { "dirtbox", "Drive" }, { "sweep", "Modulation" } };
    auto key = [] (const juce::String& n) { return n.retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789").toLowerCase(); };

    struct Found { juce::String category, about; };
    std::map<juce::String, Found> found;
    juce::StringArray lines;
    lines.addLines (effectsMd.loadFileAsString());
    juce::String section;
    for (int i = 0; i < lines.size(); ++i)
    {
        const auto line = lines[i].trim();
        if (line.startsWith ("## "))
            section = line.substring (3).trim();
        else if (line.startsWith ("### "))
        {
            auto name = line.substring (4).trim();
            if (name.startsWith ("["))
                name = name.fromFirstOccurrenceOf ("[", false, false).upToFirstOccurrenceOf ("]", false, false);
            juce::String about;
            for (int j = i + 1; j < lines.size() && about.isEmpty(); ++j)
            {
                const auto t = lines[j].trim();
                if (t.startsWith ("#"))
                    break;
                if (t.isNotEmpty() && ! t.startsWith ("<"))
                    about = t;
            }
            const auto k = key (name);
            juce::String category;
            if (auto it = family.find (section); it != family.end())
                category = it->second;
            else if (auto m = matujuice.find (k); m != matujuice.end())
                category = m->second;
            found[k] = { category, about };
        }
    }

    std::unique_lock<std::shared_mutex> g (lock);
    for (auto& [id, e] : byId)
    {
        if (e.stock || e.namSlot > 0 || e.cabSlot > 0)
            continue;
        if (auto it = found.find (key (e.name)); it != found.end())
        {
            if (it->second.category.isNotEmpty())
                e.category = it->second.category;
            e.about = it->second.about;
        }
    }
}

void EffectDb::add (const EffectInfo& e)
{
    std::unique_lock<std::shared_mutex> g (lock);
    byId[e.id] = e;
}

std::optional<EffectInfo> EffectDb::find (uint32_t id) const
{
    std::shared_lock<std::shared_mutex> g (lock);
    auto it = byId.find (id);
    if (it == byId.end())
        return std::nullopt;
    return it->second;
}

size_t EffectDb::size() const
{
    std::shared_lock<std::shared_mutex> g (lock);
    return byId.size();
}

juce::var EffectDb::toVar (const std::vector<uint32_t>& ids) const
{
    juce::Array<juce::var> out;
    for (auto id : ids)
        if (auto e = find (id))
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("id", (juce::int64) e->id);
            o->setProperty ("gid", e->gid);
            o->setProperty ("fxid", e->fxid);
            o->setProperty ("name", e->name);
            o->setProperty ("category", e->category);
            o->setProperty ("about", e->about);
            o->setProperty ("cost", e->cost);
            o->setProperty ("stock", e->stock);
            o->setProperty ("namSlot", e->namSlot);
            o->setProperty ("cabSlot", e->cabSlot);
            juce::Array<juce::var> ps;
            for (auto& k : e->knobs)
            {
                auto* p = new juce::DynamicObject();
                p->setProperty ("name", k.name);
                p->setProperty ("max", k.max);
                p->setProperty ("default", k.def);
                ps.add (p);
            }
            o->setProperty ("params", ps);
            out.add (o);
        }
    return out;
}

void EffectDb::addFromVar (const juce::var& v)
{
    if (auto* list = v.getArray())
        for (auto& e : *list)
            add (fromVar (e, false));
}
} // namespace pilot

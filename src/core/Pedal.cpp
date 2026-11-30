#include "Pedal.h"

namespace pilot
{
namespace
{
constexpr int liveSlots = 3; // the pedal takes live knob edits (0x31) only on slots 1-3
constexpr int bounceMs = 20;

bool isProgramChange (const Bytes& m) { return m.size() == 2 && (m[0] & 0xf0) == 0xc0; }

juce::String timestamp() { return juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S"); }

bool validEffectFileName (const juce::String& n)
{
    if (! n.endsWithIgnoreCase (".ZDL"))
        return false;
    const auto base = n.dropLastCharacters (4);
    return base.isNotEmpty() && base.length() <= 8 && base.containsOnly ("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-");
}
} // namespace

Pedal::Pedal (juce::File data, juce::File toolkit)
    : juce::Thread ("Stomp Pilot pedal"), dataDir (std::move (data)), toolkitDir (std::move (toolkit))
{
    dataDir.createDirectory();
    db.loadCommunityDb (toolkitDir.getChildFile ("tools/effects_db.json"));
    loadCaches();
    db.loadDescriptions (toolkitDir.getChildFile ("EFFECTS.md"));
    link.onUnsolicited = [this] (const Bytes& m) { onMidi (m); };
    startThread();

    // Switching the pedal off removes its USB port; switching it on brings it back. Follow that
    // at once, so a power cycle after installing effects is noticed.
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        deviceWatch = std::make_unique<juce::MidiDeviceListConnection> (juce::MidiDeviceListConnection::make ([this] {
            bool present = false;
            for (auto& d : juce::MidiInput::getAvailableDevices())
                present = present || d.name.containsIgnoreCase ("ZOOM MS");
            const auto st = state();
            if (! present && st.connected)
                disconnect();
            else if (present && ! st.connected && st.busy.isEmpty())
                connect();
        }));
}

Pedal::~Pedal()
{
    signalThreadShouldExit();
    wake.signal();
    stopThread (4000);
    if (link.isOpen())
        link.sendCommand ({ 0x51 });
    link.close();
    cancelPendingUpdate();
}

PedalState Pedal::state() const
{
    std::lock_guard<std::mutex> g (stateLock);
    return s;
}

bool Pedal::isBusy() const
{
    std::lock_guard<std::mutex> g (stateLock);
    return s.busy.isNotEmpty();
}

void Pedal::post (const juce::String& label, Job job)
{
    {
        std::lock_guard<std::mutex> g (jobLock);
        jobs.emplace_back (label, std::move (job));
    }
    wake.signal();
}

void Pedal::run()
{
    while (! threadShouldExit())
    {
        std::pair<juce::String, Job> next;
        {
            std::lock_guard<std::mutex> g (jobLock);
            if (! jobs.empty())
            {
                next = std::move (jobs.front());
                jobs.pop_front();
                running = true;
            }
        }
        if (! next.second)
        {
            wake.wait (500);
            continue;
        }
        if (next.first.isNotEmpty())
            setBusy (next.first);
        try
        {
            next.second();
        }
        catch (const std::exception& e)
        {
            report (e.what(), true);
        }
        if (next.first.isNotEmpty())
            setBusy ({});
        running = false;
    }
}

bool Pedal::isIdle()
{
    std::lock_guard<std::mutex> g (jobLock);
    return jobs.empty() && ! running;
}

void Pedal::handleAsyncUpdate()
{
    listeners.call ([] (Listener& l) { l.pedalChanged(); });
}

void Pedal::setBusy (const juce::String& label, float progress)
{
    {
        std::lock_guard<std::mutex> g (stateLock);
        s.busy = label;
        s.progress = progress;
    }
    changed();
}

void Pedal::report (const juce::String& text, bool error)
{
    {
        std::lock_guard<std::mutex> g (stateLock);
        s.message = text;
        s.messageIsError = error;
    }
    changed();
}

//==============================================================================
void Pedal::connect()
{
    post ("Connecting", [this] { doConnect(); });
}

void Pedal::disconnect()
{
    post ({}, [this] {
        if (link.isOpen())
            link.sendCommand ({ 0x51 });
        link.close();
        lostPedal = true;
        std::lock_guard<std::mutex> g (stateLock);
        s.connected = false;
        s.hasPatch = false;
        changed();
    });
}

void Pedal::doConnect()
{
    if (link.isOpen())
        return;
    if (auto err = link.open(); err.isNotEmpty())
    {
        report (err, true);
        return;
    }
    const auto id = link.ask ({ 0xf0, 0x7e, 0x00, 0x06, 0x01, 0xf7 },
                              [] (const Bytes& m) { return m.size() >= 14 && m[0] == 0xf0 && m[1] == 0x7e && m[4] == 0x02; }, 1500);
    if (! id || (*id)[5] != 0x52 || (*id)[6] != PedalLink::deviceId)
    {
        link.close();
        report (id ? "This pedal is not an MS-70CDR." : "The pedal did not answer. Unplug it and plug it back in.", true);
        return;
    }
    juce::String fw;
    for (size_t i = 10; i + 1 < id->size(); ++i)
        fw << juce::String::charToString ((juce::juce_wchar) (*id)[i]);

    editEnable();
    const auto pc = link.ask (PedalLink::command ({ 0x33 }), isProgramChange, 1000);
    {
        std::lock_guard<std::mutex> g (stateLock);
        s.connected = true;
        s.portName = link.portName();
        s.firmware = fw;
        s.program = pc ? (*pc)[1] : 0;
        if (lostPedal && s.restartNeeded)
        {
            // It was switched off and on: it has loaded the changed effects.
            s.restartNeeded = false;
            s.ready = s.installedSinceRestart;
            s.installedSinceRestart.clear();
        }
        lostPedal = false;
    }
    report ("Connected, firmware " + fw + (fw == "2.10" ? "" : " (tested only on 2.10)"));
    readPatch();
    doScan (true);
}

void Pedal::editEnable()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastEnable > 1000)
    {
        link.sendCommand ({ 0x50 });
        lastEnable = now;
        juce::Thread::sleep (10);
    }
}

bool Pedal::readPatch()
{
    lastEnable = 0;
    editEnable();
    const auto dump = link.ask (PedalLink::command ({ 0x29 }), isPatchDump, 1500);
    if (! dump)
    {
        report ("The pedal did not send its patch.", true);
        return false;
    }
    // In editor mode the pedal plays default knob values until it is sent the patch again.
    link.send (*dump);
    std::lock_guard<std::mutex> g (stateLock);
    s.raw = *dump;
    s.patch = decodePatch (*dump);
    s.hasPatch = true;
    if (s.program >= 0 && s.program < numPatches)
    {
        s.names[(size_t) s.program] = s.patch.name;
        notePatch (s.program, s.patch);
    }
    changed();
    return true;
}

void Pedal::sendBuffer (const Bytes& raw)
{
    editEnable();
    link.send (raw);
}

void Pedal::onMidi (const Bytes& m)
{
    if (isProgramChange (m))
    {
        {
            std::lock_guard<std::mutex> g (stateLock);
            if (s.program == m[1])
                return;
            s.program = m[1];
        }
        changed();
        post ({}, [this] { readPatch(); });
        return;
    }
    if (! PedalLink::isFromPedal (m))
        return;
    if (m.size() == 10 && m[4] == 0x31 && m[5] < numSlots && m[6] <= 10)
    {
        // A knob or switch turned on the pedal itself.
        std::lock_guard<std::mutex> g (stateLock);
        s.patch.fx[m[5]][m[6]] = (uint32_t) (m[7] | (m[8] << 7));
        if (s.hasPatch)
            s.raw = encodePatch (s.patch, s.raw);
        changed();
        return;
    }
    if (isPatchDump (m))
    {
        std::lock_guard<std::mutex> g (stateLock);
        s.raw = m;
        s.patch = decodePatch (m);
        s.hasPatch = true;
        changed();
    }
}

//==============================================================================
void Pedal::selectProgram (int program)
{
    program = juce::jlimit (0, numPatches - 1, program);
    {
        std::lock_guard<std::mutex> g (stateLock);
        if (! s.connected)
            return;
        s.program = program;
        s.hasPatch = false;
    }
    changed();
    {
        std::lock_guard<std::mutex> g (editLock);
        pendingProgram = program;
        pendingKnobs.clear();
    }
    post ({}, [this] {
        int p;
        {
            std::lock_guard<std::mutex> g (editLock);
            p = pendingProgram;
            pendingProgram = -1;
        }
        if (p < 0)
            return; // a later selection already ran
        link.send ({ (uint8_t) 0xc0, (uint8_t) p });
        juce::Thread::sleep (40);
        readPatch();
    });
}

void Pedal::reloadPatch()
{
    post ("Reading the patch", [this] { readPatch(); });
}

void Pedal::readAllNames()
{
    post ("Reading all patches", [this] {
        int original;
        {
            std::lock_guard<std::mutex> g (stateLock);
            original = s.program;
        }
        for (int i = 0; i < numPatches && ! threadShouldExit(); ++i)
        {
            setBusy ("Reading all patches", (float) i / numPatches);
            link.send ({ 0xc0, (uint8_t) i });
            juce::Thread::sleep (60);
            lastEnable = 0;
            editEnable();
            if (auto d = link.ask (PedalLink::command ({ 0x29 }), isPatchDump, 1500))
            {
                const auto p = decodePatch (*d);
                std::lock_guard<std::mutex> g (stateLock);
                s.names[(size_t) i] = p.name;
                notePatch (i, p);
            }
        }
        link.send ({ 0xc0, (uint8_t) juce::jmax (0, original) });
        juce::Thread::sleep (60);
        {
            std::lock_guard<std::mutex> g (stateLock);
            s.program = juce::jmax (0, original);
        }
        readPatch();
        saveCaches();
        report ("Read all 50 patches: names and the effects they use.");
    });
}

void Pedal::setKnob (int slot, int knob, int value)
{
    {
        std::lock_guard<std::mutex> g (stateLock);
        if (! s.hasPatch || slot < 0 || slot >= numSlots || knob < 0 || knob >= numKnobs)
            return;
        if (auto e = db.find (s.patch.effectId (slot)); e && knob < (int) e->knobs.size())
            value = juce::jlimit (0, e->knobs[(size_t) knob].max, value);
        if ((int) s.patch.fx[(size_t) slot][(size_t) knob + 2] == value)
            return;
        s.patch.fx[(size_t) slot][(size_t) knob + 2] = (uint32_t) value;
    }
    changed();
    {
        std::lock_guard<std::mutex> g (editLock);
        pendingKnobs[{ slot, knob }] = value;
    }
    if (! knobJobQueued.exchange (true))
        post ({}, [this] { applyKnobEdits(); });
}

void Pedal::applyKnobEdits()
{
    knobJobQueued = false;
    std::map<std::pair<int, int>, int> edits;
    {
        std::lock_guard<std::mutex> g (editLock);
        edits.swap (pendingKnobs);
    }
    if (edits.empty())
        return;

    std::set<int> bounce;
    for (auto& [key, value] : edits)
    {
        if (key.first < liveSlots)
        {
            editEnable();
            link.sendCommand ({ 0x31, (uint8_t) key.first, (uint8_t) (key.second + 2), (uint8_t) (value & 0x7f), (uint8_t) ((value >> 7) & 0x7f) });
        }
        else
            bounce.insert (key.first);
    }
    if (bounce.empty())
        return;

    // Slots 4-6 ignore live edits: write the patch with those slots off, then on again, which
    // makes the pedal re-read their knobs. Only they drop out, for about 20 ms.
    Bytes off, on;
    {
        std::lock_guard<std::mutex> g (stateLock);
        if (! s.hasPatch)
            return;
        auto p = s.patch;
        on = encodePatch (p, s.raw);
        for (int sl : bounce)
            p.fx[(size_t) sl][0] = 0;
        off = encodePatch (p, s.raw);
        s.raw = on;
    }
    bool anyOn = false;
    for (int sl : bounce)
        anyOn = anyOn || state().patch.slotOn (sl);
    if (anyOn)
    {
        sendBuffer (off);
        juce::Thread::sleep (bounceMs);
    }
    sendBuffer (on);
    juce::Thread::sleep (30); // pace: a drag would otherwise flood the pedal with full patches
}

namespace
{
template <typename Fn>
Bytes editPatch (std::mutex& lock, PedalState& s, Fn&& fn)
{
    std::lock_guard<std::mutex> g (lock);
    if (! s.hasPatch)
        return {};
    fn (s.patch);
    s.raw = encodePatch (s.patch, s.raw);
    return s.raw;
}
} // namespace

void Pedal::setSlotOn (int slot, bool on)
{
    auto raw = editPatch (stateLock, s, [&] (Patch& p) { p.fx[(size_t) slot][0] = on ? 1 : 0; });
    changed();
    if (! raw.empty())
        post ({}, [this, raw] { sendBuffer (raw); });
}

void Pedal::setEffect (int slot, uint32_t effectId)
{
    const auto e = db.find (effectId);
    auto raw = editPatch (stateLock, s, [&] (Patch& p) {
        auto& f = p.fx[(size_t) slot];
        p.curfx = slot + 1; // the pedal's screen goes to this slot
        f[1] = effectId;
        f[0] = effectId != 0 ? 1 : 0;
        for (size_t k = 0; k < numKnobs; ++k)
            f[k + 2] = (e && k < e->knobs.size()) ? (uint32_t) e->knobs[k].def : 0;
        // NAM captures and cabs ship with Mix at 0, where the model does not run at all:
        // start them fully on, so choosing one is heard at once.
        if (e && (e->namSlot > 0 || e->cabSlot > 0))
            for (size_t k = 0; k < e->knobs.size() && k < numKnobs; ++k)
                if (e->knobs[k].name.equalsIgnoreCase ("Mix"))
                    f[k + 2] = (uint32_t) e->knobs[k].max;
    });
    changed();
    if (raw.empty())
        return;
    post ("Changing the effect", [this, raw, effectId, slot] {
        sendBuffer (raw);
        juce::Thread::sleep (60);
        sendBuffer (raw);
        juce::Thread::sleep (120);
        if (readPatch() && state().patch.effectId (slot) != effectId)
            report ("The pedal did not take that effect (not installed, or the patch is over the DSP limit).", true);
    });
}

void Pedal::startWithLineSelector()
{
    const auto st = state();
    if (! st.hasPatch)
        return;
    const auto lineSel = patchEffectId (8, 2);
    if (st.patch.effectId (0) == lineSel)
    {
        report ("Slot 1 already has the Line Selector.");
        return;
    }
    if (st.filesKnown && std::none_of (st.effects.begin(), st.effects.end(), [&] (auto& e) { return e.id == lineSel; }))
    {
        report ("The Line Selector (LINESEL.ZDL) is not on the pedal: put it back on the Effects page first.", true);
        return;
    }
    int freeSlot = -1;
    for (int sl = 0; sl < numSlots && freeSlot < 0; ++sl)
        if (st.patch.effectId (sl) == 0)
            freeSlot = sl;
    if (freeSlot < 0)
    {
        report ("All six slots are full: empty one first, then the Line Selector goes in slot 1 and the others move up.", true);
        return;
    }
    const auto info = db.find (lineSel);
    auto raw = editPatch (stateLock, s, [&] (Patch& p) {
        // Everything below the first free slot moves up one place; slot 1 gets the Line Selector.
        for (int sl = freeSlot; sl > 0; --sl)
            p.fx[(size_t) sl] = p.fx[(size_t) sl - 1];
        auto& f = p.fx[0];
        f.fill (0);
        f[0] = 1;
        f[1] = lineSel;
        for (size_t k = 0; info && k < info->knobs.size() && k < numKnobs; ++k)
            f[k + 2] = (uint32_t) info->knobs[k].def;
        p.curfx = 1;
    });
    changed();
    if (raw.empty())
        return;
    post ("Adding the Line Selector", [this, raw] {
        sendBuffer (raw);
        juce::Thread::sleep (60);
        sendBuffer (raw);
        juce::Thread::sleep (120);
        if (readPatch())
            report ("Line Selector in slot 1: its footswitch now turns everything after it on and off. Save to pedal keeps it.");
    });
}

void Pedal::moveSlot (int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= numSlots || to >= numSlots)
        return;
    // The effect goes to `to`; the ones in between move one place towards `from`.
    auto raw = editPatch (stateLock, s, [&] (Patch& p) {
        const auto moved = p.fx[(size_t) from];
        for (int sl = from; sl != to; sl += (to > from ? 1 : -1))
            p.fx[(size_t) sl] = p.fx[(size_t) (sl + (to > from ? 1 : -1))];
        p.fx[(size_t) to] = moved;
        p.curfx = to + 1;
    });
    changed();
    if (! raw.empty())
        post ("Moving the effect", [this, raw] {
            sendBuffer (raw);
            juce::Thread::sleep (60);
            sendBuffer (raw);
            juce::Thread::sleep (120);
            readPatch();
        });
}

void Pedal::rename (const juce::String& name)
{
    juce::String clean;
    for (auto c : name)
        clean << juce::String::charToString (c >= 0x20 && c <= 0x7e ? c : '_');
    auto raw = editPatch (stateLock, s, [&] (Patch& p) { p.name = clean.substring (0, 10).toStdString(); });
    changed();
    if (! raw.empty())
        post ({}, [this, raw] { sendBuffer (raw); });
}

void Pedal::store()
{
    post ("Saving the patch", [this] {
        int program;
        {
            std::lock_guard<std::mutex> g (stateLock);
            program = s.program;
            if (! s.hasPatch || program < 0)
                return;
            s.names[(size_t) program] = s.patch.name;
            notePatch (program, s.patch);
        }
        editEnable();
        link.sendCommand ({ 0x32, 0x01, 0x00, 0x00, (uint8_t) program, 0, 0, 0, 0, 0 });
        juce::Thread::sleep (300);
        saveCaches();
        report ("Saved in patch " + juce::String (program + 1) + ".");
    });
}

void Pedal::writePatch (const Bytes& raw)
{
    if (! isPatchDump (raw))
        return;
    auto copy = raw;
    copy[3] = PedalLink::deviceId;
    {
        std::lock_guard<std::mutex> g (stateLock);
        if (! s.connected)
            return;
        s.raw = copy;
        s.patch = decodePatch (copy);
        s.hasPatch = true;
    }
    changed();
    post ("Restoring the patch", [this, copy] {
        sendBuffer (copy);
        juce::Thread::sleep (60);
        sendBuffer (copy);
    });
}

//==============================================================================
void Pedal::scanEffects()
{
    post ("Reading the effects on the pedal", [this] { doScan (true); });
}

void Pedal::doScan (bool withHeaders)
{
    auto list = files.list();
    const auto freeB = files.freeBytes();

    std::vector<InstalledEffect> found;
    int used = 0;
    size_t done = 0;
    for (auto& f : list)
    {
        used += PedalFiles::blocksFor (f.size);
        if (! f.name.endsWithIgnoreCase (".ZDL") || ! withHeaders)
            continue;
        const auto key = f.name.toUpperCase() + ":" + juce::String (f.size);
        if (headerCache.count (key) == 0)
        {
            setBusy ("Reading the effects on the pedal", (float) done / (float) list.size());
            if (auto h = readZdlHeader (files.read (f.name, 1)))
                headerCache[key] = *h;
        }
        ++done;
        InstalledEffect e;
        e.file = f.name;
        e.size = f.size;
        if (auto it = headerCache.find (key); it != headerCache.end())
        {
            e.gid = it->second.gid;
            e.fxid = it->second.fxid;
            e.version = it->second.version;
            e.id = it->second.id();
        }
        found.push_back (e);
    }

    // Effects nobody described: read the whole file once for its knob names.
    for (auto& e : found)
        if (e.id != 0 && ! db.find (e.id))
        {
            setBusy ("Reading " + e.file);
            if (auto info = parseZdl (files.read (e.file)))
                db.add (*info);
        }

    const auto flst = files.read (PedalFiles::effectList);
    std::vector<InstalledEffect> ordered;
    for (auto& r : PedalFiles::records (flst))
        for (auto& e : found)
            if (e.file.equalsIgnoreCase (r.name) && ! e.listed)
            {
                e.listed = true;
                ordered.push_back (e);
            }
    for (auto& e : found)
        if (! e.listed)
            ordered.push_back (e);

    {
        std::lock_guard<std::mutex> g (stateLock);
        s.effects = ordered;
        s.usedBlocks = used;
        s.fileCount = (int) list.size();
        s.freeBytes = freeB;
        s.filesKnown = true;
    }
    saveCaches();
    changed();
}

std::vector<uint32_t> Pedal::idsInUse()
{
    std::vector<uint32_t> ids;
    for (auto& e : state().effects)
        ids.push_back (e.id);
    return ids;
}

Bytes Pedal::keepList()
{
    const auto list = files.read (PedalFiles::effectList);
    if (list.size() != PedalFiles::effectListSize)
        throw PedalError ("Could not read the pedal's effect list; nothing was changed.");
    // Every change starts from a saved copy of the list.
    const auto dir = backupDir().getChildFile ("Effect lists");
    dir.createDirectory();
    dir.getChildFile (timestamp() + " FLST_SEQ.ZDT").replaceWithData (list.data(), list.size());
    return list;
}

void Pedal::installEffectFile (const juce::File& zdl)
{
    juce::MemoryBlock mb;
    if (! zdl.loadFileAsData (mb))
    {
        report ("Could not read " + zdl.getFileName(), true);
        return;
    }
    installEffect (zdl.getFileName(), Bytes ((const uint8_t*) mb.getData(), (const uint8_t*) mb.getData() + mb.getSize()));
}

void Pedal::installEffect (const juce::String& fileName, const Bytes& data)
{
    post ("Installing " + fileName, [this, fileName, data] { doInstall (fileName, data); });
}

void Pedal::doInstall (const juce::String& fileNameIn, const Bytes& data, const juce::String& after)
{
    const auto header = readZdlHeader (data);
    if (! header)
        throw PedalError (fileNameIn.toStdString() + " is not an effect file.");
    const auto name = fileNameIn.toUpperCase();
    if (! validEffectFileName (name))
        throw PedalError (fileNameIn.toStdString() + ": the pedal needs a name of at most 8 letters, digits, '-' or '_', plus .ZDL.");
    if (data.size() > 32 * 1024)
        throw PedalError (fileNameIn.toStdString() + " is larger than 32 KB; files that big freeze the pedal at boot.");

    if (! state().filesKnown)
        doScan (true);
    const auto st = state();

    const InstalledEffect* existing = nullptr;
    for (auto& e : st.effects)
        if (e.file.equalsIgnoreCase (name))
            existing = &e;

    const int need = PedalFiles::blocksFor ((uint32_t) data.size()) - (existing ? PedalFiles::blocksFor (existing->size) : 0);
    if (! existing && st.fileCount + 1 > PedalFiles::maxFiles)
        throw PedalError ("The pedal has no free file slot. Remove an effect first.");
    if (st.usedBlocks + need > PedalFiles::totalBlocks - PedalFiles::spareBlocks)
        throw PedalError ("Not enough room on the pedal for " + name.toStdString() + " (" + std::to_string (PedalFiles::blocksFor ((uint32_t) data.size()))
                          + " blocks needed, " + std::to_string (PedalFiles::totalBlocks - PedalFiles::spareBlocks - st.usedBlocks)
                          + " free). Remove an effect you don't use first.");

    if (existing)
    {
        if (existing->gid != header->gid || existing->fxid != header->fxid)
            throw PedalError ("The pedal's " + existing->file.toStdString() + " is a different effect; not replacing it.");
        const auto current = files.read (existing->file);
        if (current == data)
        {
            report (existing->file + " is already on the pedal.");
            return;
        }
        const auto dir = backupDir().getChildFile ("Replaced effects");
        dir.createDirectory();
        dir.getChildFile (timestamp() + " " + existing->file).replaceWithData (current.data(), current.size());
        files.write (existing->file, data, [&] (size_t done) { setBusy ("Writing " + name, (float) done / (float) data.size()); });
    }
    else
    {
        for (auto& e : st.effects)
            if (e.gid == header->gid && e.fxid == header->fxid)
                throw PedalError (e.file.toStdString() + " on the pedal already uses this effect's ID; not installing.");
        auto list = keepList();
        if (PedalFiles::listHas (list, name))
            throw PedalError ("The effect list already names " + name.toStdString() + " although the file is missing. Nothing was changed.");
        const auto updated = PedalFiles::listWith (list, header->gid, name, after);
        files.write (name, data, [&] (size_t done) { setBusy ("Writing " + name, (float) done / (float) data.size()); });
        try
        {
            files.write (PedalFiles::effectList, updated);
        }
        catch (const PedalError& e)
        {
            files.write (PedalFiles::effectList, list);
            throw PedalError (std::string (e.what()) + " The original effect list was written back.");
        }
    }

    if (auto info = parseZdl (data); info && ! db.find (info->id))
        db.add (*info);
    {
        std::lock_guard<std::mutex> g (stateLock);
        s.restartNeeded = true;
        s.installedSinceRestart.push_back (header->id());
    }
    doScan (true);
    report (name + " is installed. Switch the pedal off and on (it loads effects only when it starts), then choose it in a slot.");
}

void Pedal::removeEffect (const juce::String& fileName) { removeEffects (juce::StringArray (fileName)); }

void Pedal::removeEffects (const juce::StringArray& fileNames)
{
    if (fileNames.isEmpty())
        return;
    post (fileNames.size() == 1 ? "Removing " + fileNames[0] : "Removing " + juce::String (fileNames.size()) + " effects",
          [this, fileNames] { doRemove (fileNames); });
}

void Pedal::doRemove (const juce::StringArray& fileNames)
{
    if (! state().filesKnown)
        doScan (true);
    const auto st = state();
    std::vector<InstalledEffect> chosen;
    for (auto& name : fileNames)
    {
        auto it = std::find_if (st.effects.begin(), st.effects.end(), [&] (auto& e) { return e.file.equalsIgnoreCase (name); });
        if (it == st.effects.end())
            throw PedalError (name.toStdString() + " is not on the pedal. Nothing was removed.");
        if (! it->listed)
            throw PedalError (name.toStdString() + " is not in the pedal's effect list (the pedal may need it itself). Nothing was removed.");
        chosen.push_back (*it);
    }

    auto list = keepList();
    auto updated = list;
    for (auto& f : chosen)
        updated = PedalFiles::listWithout (updated, f.file);
    if (PedalFiles::records (updated).empty())
        throw PedalError ("That would leave the pedal with no effects at all. Nothing was removed.");

    // Keep every file first, so each one can go back on later.
    const auto dir = backupDir().getChildFile ("Removed effects");
    dir.createDirectory();
    for (size_t i = 0; i < chosen.size(); ++i)
    {
        setBusy ("Keeping a copy of " + chosen[i].file, (float) i / (float) chosen.size());
        const auto content = files.read (chosen[i].file);
        if (content.size() != chosen[i].size)
            throw PedalError ("Could not read " + chosen[i].file.toStdString() + " whole. Nothing was removed.");
        dir.getChildFile (chosen[i].file).replaceWithData (content.data(), content.size());
    }

    // The list first (the pedal then no longer loads them), then the files.
    files.write (PedalFiles::effectList, updated);
    for (size_t i = 0; i < chosen.size(); ++i)
    {
        setBusy ("Removing " + chosen[i].file, (float) i / (float) chosen.size());
        files.remove (chosen[i].file);
    }
    {
        std::lock_guard<std::mutex> g (stateLock);
        s.restartNeeded = true;
    }
    doScan (true);
    report ((chosen.size() == 1 ? chosen[0].file + " removed" : juce::String ((int) chosen.size()) + " effects removed")
            + " (kept on this computer, under Removed). Switch the pedal off and on.");
}

void Pedal::putBack (const juce::Array<juce::File>& zdls)
{
    for (auto& f : zdls)
        putBack (f);
}

void Pedal::downloadFile (const juce::String& fileName, const juce::File& dest)
{
    post ("Reading " + fileName, [this, fileName, dest] {
        const auto data = files.read (fileName);
        dest.replaceWithData (data.data(), data.size());
        report ("Saved " + fileName + " (" + juce::String ((int) data.size()) + " bytes).");
    });
}

void Pedal::installConverted (Converter::Kind kind, const juce::File& input, const juce::String& shortName, bool eco)
{
    post (kind == Converter::Kind::nam ? "Converting the NAM capture" : "Fitting the cabinet IR", [=, this] {
        if (! state().filesKnown)
            doScan (true);
        std::set<int> used;
        for (auto& e : state().effects)
            if (e.gid == 8)
                used.insert (e.fxid);
        int slot = 0;
        for (int sl = 1; sl <= 216 && slot == 0; ++sl)
            if (used.count (kind == Converter::Kind::nam ? namFxid (sl) : cabFxid (sl)) == 0)
                slot = sl;
        if (slot == 0)
            throw PedalError ("Every capture slot is taken. Remove one first.");

        const auto c = Converter::convert (kind, input, slot, shortName, toolkitDir, eco);
        if (auto proto = db.find (patchEffectId (c.fxid, 8)))
        {
            auto e = *proto;
            e.name = c.displayName;
            db.add (e);
        }
        setBusy ("Installing " + c.fileName);
        doInstall (c.fileName, c.data);
        saveCaches();
    });
}

void Pedal::backupAll()
{
    post ("Backing up the pedal", [this] {
        const auto dir = backupDir().getChildFile (timestamp());
        dir.getChildFile ("Files").createDirectory();
        auto list = files.list();
        size_t total = 0, done = 0;
        for (auto& f : list)
            total += f.size;
        for (auto& f : list)
        {
            const auto data = files.read (f.name, 256, [&] (size_t n) { setBusy ("Backing up " + f.name, (float) (done + n) / (float) total); });
            if (data.size() != f.size)
                throw PedalError ("Reading " + f.name.toStdString() + " gave " + std::to_string (data.size()) + " bytes instead of " + std::to_string (f.size) + ".");
            dir.getChildFile ("Files").getChildFile (f.name).replaceWithData (data.data(), data.size());
            done += f.size;
        }
        // The 50 patches too: this cycles through every patch on the pedal.
        int original;
        {
            std::lock_guard<std::mutex> g (stateLock);
            original = s.program;
        }
        juce::MemoryOutputStream bank;
        for (int i = 0; i < numPatches; ++i)
        {
            setBusy ("Backing up the patches", (float) i / numPatches);
            link.send ({ 0xc0, (uint8_t) i });
            juce::Thread::sleep (60);
            lastEnable = 0;
            editEnable();
            const auto d = link.ask (PedalLink::command ({ 0x29 }), isPatchDump, 1500);
            if (! d)
                throw PedalError ("Patch " + std::to_string (i + 1) + " did not come back; the file backup is complete.");
            bank.write (d->data(), d->size());
            const auto p = decodePatch (*d);
            std::lock_guard<std::mutex> g (stateLock);
            s.names[(size_t) i] = p.name;
            notePatch (i, p);
        }
        dir.getChildFile ("Patches.syx").replaceWithData (bank.getData(), bank.getDataSize());
        link.send ({ 0xc0, (uint8_t) juce::jmax (0, original) });
        juce::Thread::sleep (60);
        readPatch();
        saveCaches();
        report ("Backup saved: " + juce::String (list.size()) + " files and 50 patches in " + dir.getFullPathName());
    });
}

int Pedal::firstFreeSlot() const
{
    const auto st = state();
    if (! st.hasPatch)
        return -1;
    for (int sl = 0; sl < numSlots; ++sl)
        if (st.patch.effectId (sl) == 0)
            return sl;
    return -1;
}

void Pedal::useReadyEffect (uint32_t effectId)
{
    const int sl = firstFreeSlot();
    {
        std::lock_guard<std::mutex> g (stateLock);
        s.ready.erase (std::remove (s.ready.begin(), s.ready.end(), effectId), s.ready.end());
    }
    changed();
    if (sl >= 0)
        setEffect (sl, effectId);
}

void Pedal::showNoticeForSnapshot (uint32_t effectId, bool restarted)
{
    {
        std::lock_guard<std::mutex> g (stateLock);
        s.restartNeeded = ! restarted;
        (restarted ? s.ready : s.installedSinceRestart).assign (1, effectId);
    }
    changed();
}

void Pedal::dismissReady()
{
    {
        std::lock_guard<std::mutex> g (stateLock);
        s.ready.clear();
    }
    changed();
}

//==============================================================================
bool PedalState::patchEffectsKnown() const
{
    for (auto& ids : patchEffects)
        if (ids.empty())
            return false;
    return true;
}

std::vector<int> PedalState::patchesUsing (uint32_t effectId) const
{
    std::vector<int> out;
    for (int i = 0; i < numPatches; ++i)
        for (auto id : patchEffects[(size_t) i])
            if (id == effectId)
            {
                out.push_back (i);
                break;
            }
    return out;
}

void Pedal::notePatch (int program, const Patch& p)
{
    if (program < 0 || program >= numPatches)
        return;
    auto& ids = s.patchEffects[(size_t) program];
    ids.clear();
    for (int sl = 0; sl < numSlots; ++sl)
        ids.push_back (p.effectId (sl));
}

std::vector<RemovedEffect> Pedal::removedEffects (const PedalState& st) const
{
    std::vector<RemovedEffect> out;
    if (! st.filesKnown)
        return out;
    std::set<juce::String> seen;
    for (auto& e : st.effects)
        seen.insert (e.file.toUpperCase());

    // Copies made by Remove first, then the full backups, newest first.
    std::vector<juce::File> dirs { backupDir().getChildFile ("Removed effects") };
    auto backups = backupDir().findChildFiles (juce::File::findDirectories, false);
    std::sort (backups.begin(), backups.end(), [] (auto& a, auto& b) { return a.getFileName() > b.getFileName(); });
    for (auto& d : backups)
        if (d.getChildFile ("Files").isDirectory())
            dirs.push_back (d.getChildFile ("Files"));

    for (auto& dir : dirs)
    {
        auto found = dir.findChildFiles (juce::File::findFiles, false, "*.ZDL;*.zdl");
        std::sort (found.begin(), found.end());
        for (auto& f : found)
        {
            const auto key = f.getFileName().toUpperCase();
            if (seen.count (key) > 0)
                continue;
            juce::MemoryBlock mb;
            if (! f.loadFileAsData (mb))
                continue;
            const Bytes data ((const uint8_t*) mb.getData(), (const uint8_t*) mb.getData() + mb.getSize());
            const auto header = readZdlHeader (data);
            if (! header)
                continue;
            seen.insert (key);
            RemovedEffect r;
            r.file = f;
            r.id = header->id();
            r.blocks = PedalFiles::blocksFor ((uint32_t) data.size());
            if (auto info = db.find (r.id))
            {
                r.name = info->name;
                r.category = info->category;
            }
            else if (auto parsed = parseZdl (data))
            {
                r.name = parsed->name;
                r.category = parsed->category;
            }
            else
            {
                r.name = f.getFileNameWithoutExtension();
                r.category = categoryName (header->gid);
            }
            out.push_back (r);
        }
    }
    std::sort (out.begin(), out.end(), [] (auto& a, auto& b) {
        return a.category != b.category ? a.category < b.category : a.name.compareIgnoreCase (b.name) < 0;
    });
    return out;
}

juce::String Pedal::formerNeighbour (const juce::String& fileName, int gid, const Bytes& list) const
{
    // Older copies of the effect list: the ones saved before each change, then the full backups.
    juce::Array<juce::File> refs = backupDir().getChildFile ("Effect lists").findChildFiles (juce::File::findFiles, false, "*FLST_SEQ.ZDT");
    for (auto& d : backupDir().findChildFiles (juce::File::findDirectories, false))
        if (d.getChildFile ("Files").getChildFile (PedalFiles::effectList).existsAsFile())
            refs.add (d.getChildFile ("Files").getChildFile (PedalFiles::effectList));
    std::sort (refs.begin(), refs.end(), [] (auto& a, auto& b) {
        auto stamp = [] (const juce::File& f) { return f.getParentDirectory().getFileName() == "Files" ? f.getParentDirectory().getParentDirectory().getFileName() : f.getFileName(); };
        return stamp (a) > stamp (b);
    });

    std::set<juce::String> present;
    for (auto& r : PedalFiles::records (list))
        if (r.gid == gid)
            present.insert (r.name.toUpperCase());

    for (auto& f : refs)
    {
        juce::MemoryBlock mb;
        if (! f.loadFileAsData (mb))
            continue;
        const Bytes old ((const uint8_t*) mb.getData(), (const uint8_t*) mb.getData() + mb.getSize());
        const auto recs = PedalFiles::records (old);
        for (size_t i = 0; i < recs.size(); ++i)
            if (recs[i].gid == gid && recs[i].name.equalsIgnoreCase (fileName))
            {
                // The closest effect before it that is still on the pedal; none: it was first.
                for (size_t j = i; j-- > 0;)
                    if (recs[j].gid == gid && present.count (recs[j].name.toUpperCase()) > 0)
                        return recs[j].name;
                return "<first>";
            }
    }
    return {};
}

void Pedal::putBack (const juce::File& zdl)
{
    juce::MemoryBlock mb;
    if (! zdl.loadFileAsData (mb))
    {
        report ("Could not read " + zdl.getFullPathName(), true);
        return;
    }
    const Bytes data ((const uint8_t*) mb.getData(), (const uint8_t*) mb.getData() + mb.getSize());
    const auto name = zdl.getFileName().toUpperCase();
    post ("Putting back " + name, [this, name, data] {
        const auto header = readZdlHeader (data);
        if (! header)
            throw PedalError (name.toStdString() + " is not an effect file.");
        const auto list = files.read (PedalFiles::effectList);
        const auto after = list.size() == PedalFiles::effectListSize ? formerNeighbour (name, header->gid, list) : juce::String();
        doInstall (name, data, after);
        report (name + " is back on the pedal" + (after.isNotEmpty() ? juce::String (" in its old place") : juce::String())
                + ". Switch the pedal off and on.");
    });
}

void Pedal::loadCaches()
{
    const auto v = juce::JSON::parse (dataDir.getChildFile ("cache.json"));
    if (auto* h = v["headers"].getDynamicObject())
        for (auto& p : h->getProperties())
        {
            ZdlHeader z;
            z.gid = p.value["gid"];
            z.fxid = p.value["fxid"];
            z.version = p.value["version"].toString();
            headerCache[p.name.toString()] = z;
        }
    db.addFromVar (v["effects"]);
    if (auto* names = v["names"].getArray())
        for (int i = 0; i < juce::jmin (numPatches, names->size()); ++i)
            s.names[(size_t) i] = (*names)[i].toString();
    if (auto* uses = v["patchEffects"].getArray())
    {
        for (int i = 0; i < juce::jmin (numPatches, uses->size()); ++i)
            if (auto* a = (*uses)[i].getArray())
                for (auto& id : *a)
                    s.patchEffects[(size_t) i].push_back ((uint32_t) (juce::int64) id);
    }
    else
    {
        // First run with this version: take the patches from the newest full backup.
        auto dirs = backupDir().findChildFiles (juce::File::findDirectories, false);
        std::sort (dirs.begin(), dirs.end(), [] (auto& a, auto& b) { return a.getFileName() > b.getFileName(); });
        for (auto& d : dirs)
        {
            juce::MemoryBlock mb;
            if (! d.getChildFile ("Patches.syx").loadFileAsData (mb) || mb.getSize() != numPatches * patchDumpSize)
                continue;
            const auto* b = (const uint8_t*) mb.getData();
            for (size_t i = 0; i < (size_t) numPatches; ++i)
            {
                const Bytes dump (b + i * patchDumpSize, b + (i + 1) * patchDumpSize);
                if (isPatchDump (dump))
                    notePatch ((int) i, decodePatch (dump));
            }
            break;
        }
    }
}

void Pedal::saveCaches()
{
    auto* root = new juce::DynamicObject();
    auto* h = new juce::DynamicObject();
    std::vector<uint32_t> ids;
    for (auto& [key, z] : headerCache)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("gid", z.gid);
        o->setProperty ("fxid", z.fxid);
        o->setProperty ("version", z.version);
        h->setProperty (key, o);
        ids.push_back (z.id());
    }
    root->setProperty ("headers", h);
    root->setProperty ("effects", db.toVar (ids));
    juce::Array<juce::var> names;
    {
        std::lock_guard<std::mutex> g (stateLock);
        for (auto& n : s.names)
            names.add (n);
    }
    root->setProperty ("names", names);
    juce::Array<juce::var> uses;
    {
        std::lock_guard<std::mutex> usesLock (stateLock);
        for (auto& patchIds : s.patchEffects)
        {
            juce::Array<juce::var> a;
            for (auto id : patchIds)
                a.add ((juce::int64) id);
            uses.add (a);
        }
    }
    root->setProperty ("patchEffects", uses);
    dataDir.getChildFile ("cache.json").replaceWithText (juce::JSON::toString (juce::var (root)));
}
} // namespace pilot

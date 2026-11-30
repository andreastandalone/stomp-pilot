#pragma once

#include "Converter.h"
#include "EffectDb.h"
#include "Patch.h"
#include "PedalFiles.h"
#include "PedalLink.h"
#include <juce_events/juce_events.h>
#include <deque>

namespace pilot
{
// One effect file on the pedal, with what we know about it.
struct InstalledEffect
{
    juce::String file;
    uint32_t size = 0;
    uint32_t id = 0;
    int gid = 0, fxid = 0;
    juce::String version;
    bool listed = false; // in FLST_SEQ.ZDT, i.e. selectable on the pedal
};

// Everything the interface shows, copied out under a lock.
struct PedalState
{
    bool connected = false;
    juce::String portName, firmware;
    juce::String busy;     // what the pedal is doing now, empty when idle
    float progress = -1;   // 0..1 while a long job runs
    juce::String message;  // last result, for the status line
    bool messageIsError = false;

    int program = -1;      // 0..49
    bool hasPatch = false;
    Patch patch;
    Bytes raw;             // the dump `patch` was decoded from (plus our edits)
    std::array<juce::String, numPatches> names;
    // The effects each patch uses (all six slots), as last read; empty when not read yet.
    std::array<std::vector<uint32_t>, numPatches> patchEffects;
    bool patchEffectsKnown() const;
    std::vector<int> patchesUsing (uint32_t effectId) const; // 0..49

    bool filesKnown = false;
    std::vector<InstalledEffect> effects;  // effect files on the pedal, in effect-list order first
    int usedBlocks = 0, fileCount = 0;
    std::optional<uint32_t> freeBytes;
    bool restartNeeded = false; // effects were installed or removed: power-cycle the pedal
    std::vector<uint32_t> installedSinceRestart; // waiting for the power cycle
    std::vector<uint32_t> ready;  // installed, and the pedal has restarted since: offer to use them
};

// An effect file kept on this computer (removed with the plugin, or in a full backup) that is
// not on the pedal now.
struct RemovedEffect
{
    juce::File file;
    juce::String name, category;
    uint32_t id = 0;
    int blocks = 0;
};

// The pedal as the plugin sees it. Public methods are called on the message thread; the pedal
// itself is driven by a worker thread so nothing ever blocks the interface or the audio.
class Pedal : private juce::Thread, private juce::AsyncUpdater
{
public:
    explicit Pedal (juce::File dataDir, juce::File toolkitDir);
    ~Pedal() override;

    struct Listener
    {
        virtual ~Listener() = default;
        virtual void pedalChanged() = 0;
    };
    void addListener (Listener* l) { listeners.add (l); }
    void removeListener (Listener* l) { listeners.remove (l); }

    PedalState state() const;
    const EffectDb& effects() const { return db; }
    juce::File backupDir() const { return dataDir.getChildFile ("Backups"); }
    juce::File toolkit() const { return toolkitDir; }

    void connect();
    void disconnect();

    // Patches
    void selectProgram (int program);
    void reloadPatch();
    void readAllNames();
    void setSlotOn (int slot, bool on);
    void setKnob (int slot, int knob, int value);
    void setEffect (int slot, uint32_t effectId);
    void moveSlot (int from, int to); // moves an effect; the ones in between shift by one
    // Puts the Line Selector in slot 1 (moving the effects up one slot), so the pedal's
    // footswitch on it turns all the following effects on and off at once.
    void startWithLineSelector();
    void rename (const juce::String& name);
    void store();                       // saves the edited patch into its memory on the pedal
    void writePatch (const Bytes& raw); // puts a whole patch (e.g. from a DAW project) in the edit buffer

    // Effects on the pedal
    void scanEffects();
    void backupAll();
    void installEffectFile (const juce::File& zdl);
    void installEffect (const juce::String& fileName, const Bytes& data);
    void installConverted (Converter::Kind kind, const juce::File& input, const juce::String& shortName, bool eco);
    void removeEffect (const juce::String& fileName);
    void removeEffects (const juce::StringArray& fileNames); // one change of the effect list for all
    // Effect files kept on this computer that are not on the pedal (call on the message thread,
    // with the current state: it reads the backup folder).
    std::vector<RemovedEffect> removedEffects (const PedalState& st) const;
    // Installs a kept effect again, at the place it had in the pedal's effect list.
    void putBack (const juce::File& zdl);
    void putBack (const juce::Array<juce::File>& zdls);
    void downloadFile (const juce::String& fileName, const juce::File& dest);

    // Puts a newly installed effect in the first empty slot of the current patch (-1: none free).
    int firstFreeSlot() const;
    void useReadyEffect (uint32_t effectId);
    void dismissReady();
    void showNoticeForSnapshot (uint32_t effectId, bool restarted); // snapshot tool only

    bool isBusy() const;
    bool isIdle();   // no job queued or running

private:
    using Job = std::function<void()>;
    void post (const juce::String& label, Job job);
    void run() override;
    void handleAsyncUpdate() override;
    void changed() { triggerAsyncUpdate(); }

    void setBusy (const juce::String& label, float progress = -1);
    void report (const juce::String& text, bool error = false);
    void onMidi (const Bytes& m);

    // worker-thread helpers
    void doConnect();
    bool readPatch();
    void editEnable();
    void sendBuffer (const Bytes& raw);
    void applyKnobEdits();
    void doScan (bool withHeaders);
    void doInstall (const juce::String& fileName, const Bytes& data, const juce::String& after = {});
    juce::String formerNeighbour (const juce::String& fileName, int gid, const Bytes& list) const;
    void notePatch (int program, const Patch& p); // call with stateLock held
    void doRemove (const juce::StringArray& fileNames);
    Bytes keepList();
    std::vector<uint32_t> idsInUse();
    void loadCaches();
    void saveCaches();

    PedalLink link;
    PedalFiles files { link };
    EffectDb db;
    juce::File dataDir, toolkitDir;

    mutable std::mutex stateLock;
    PedalState s;

    std::mutex jobLock;
    std::deque<std::pair<juce::String, Job>> jobs;
    juce::WaitableEvent wake;
    std::atomic<bool> running { false };

    // Knob edits waiting to go to the pedal (slot, knob 0..8) -> value; drained by the worker.
    std::mutex editLock;
    std::map<std::pair<int, int>, int> pendingKnobs;
    std::atomic<bool> knobJobQueued { false };
    double lastEnable = 0;
    int pendingProgram = -1;

    std::map<juce::String, ZdlHeader> headerCache; // "NAME:size" -> header
    bool lostPedal = false; // the USB port went away (switched off) since the last connection
    std::unique_ptr<juce::MidiDeviceListConnection> deviceWatch;
    juce::ListenerList<Listener> listeners;
};
} // namespace pilot

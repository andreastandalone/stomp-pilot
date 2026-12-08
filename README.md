# Stomp Pilot

A plugin (VST3, AU, Standalone) that drives a **Zoom MS-70CDR** pedal from your computer while the
audio keeps going through the pedal. It edits the pedal's patches, turns its knobs from the DAW
(automation included), installs new effects, and turns NAM captures and cabinet IRs into effects
the pedal can run.

A Creative Sum Labs project. Not affiliated with or endorsed by Zoom.

> **Status: beta.** Source only, macOS only so far (built and used on an Intel Mac with Ableton
> Live, firmware 2.10, one pedal). No prebuilt downloads yet: build it yourself (see Building).
> Windows is not built or tested. Back up your pedal before installing or removing effects.

![Patch page](docs/patch-page.png)
![Effects page](docs/effects-page.png)

## What it does

**Patch page**
- Choose any of the 50 patches, rename it, save it into the pedal's memory.
- Six slots, laid out as on the pedal's screen (slot 6 on the left, slot 1 on the right): switch
  each effect on or off, choose its effect from the ones installed on the pedal, turn its knobs.
  Knob names and ranges come from the effect files themselves. Your NAM captures and cabinets
  have their own menus; the community effects are listed by what they do.
- Drag an effect onto another slot to move it there. Choosing or moving an effect brings the
  pedal's screen to that slot.
- **Line Selector in 1** puts Zoom's Line Selector first, so its footswitch turns everything
  after it on and off. Only when you press it.
- DSP meter: how much of the pedal's processing the patch uses.
- Every knob, every on/off switch and the patch number are plugin parameters: automate them,
  map them to a controller.
- The patch is saved with the DAW project and sent back to the pedal when the project opens
  ("Recall with project").

**Effects page**
- Everything installed on the pedal, with the storage it uses (the pedal has 700 blocks of 4 KB;
  Zoom's own effects fill 683 of them).
- Install effect files (`.ZDL`): drag them onto the page or pick them. The community effects
  bundled from [ZoomMultistompZDL](https://github.com/themanro/ZoomMultistompZDL) install with one click.
- **NAM captures** (`.nam`) and **cabinet IRs** (`.wav`): converted and installed in one step.
  The pedal runs only "A2 Lite" NAM models (a small WaveNet, 3 channels, 44.1 or 48 kHz). Every
  A2 capture on [TONE3000](https://www.tone3000.com/) holds one, and the plugin picks it; older
  (A1, full-size) captures are refused with the reason. Prefer amp-only captures plus a
  cabinet IR. One capture per patch: it uses about 85% of the pedal's DSP.
- Each effect shows how many patches use it (select it to see which), so you know what is safe
  to remove when you need room for NAM captures.
- Remove effects you don't use to make room (Cmd-click or Shift-click to select several). They stay on your computer under **Removed**, with
  the effects of your full backups, and **Put back** installs them again in their old place in
  the pedal's effect list. Patches that used them work again.
- Full backup of the pedal: every file and all 50 patches.

After installing or removing effects, switch the pedal off and on: it reads its effect list only
at boot. The plugin notices the restart and offers to put the new effect in the first empty slot
of the current patch.

## Using it in a DAW

The plugin does not process audio: the pedal does, through your audio interface. In Ableton Live:

1. Connect the pedal's input and output to an output and an input of your audio interface.
2. On the track, add **External Audio Effect** (Audio To: the interface output feeding the pedal,
   Audio From: the input the pedal returns to).
3. Add **Stomp Pilot** on the same track (anywhere) to drive the pedal and automate it.

Logic: I/O plug-in. Cubase: external FX.

## Good to know

- Slots 1-3 change live. Slots 4-6 cannot take live knob changes on this pedal (a limit of Zoom's
  firmware): the plugin rewrites the patch with that slot off and on again, so that one slot
  drops out for about 20 ms while you turn it.
- Edits live in the pedal's edit buffer until you press **Save to pedal**. If the pedal's
  AUTO SAVE is on, the pedal saves them by itself.
- **Read all names** and **Back up pedal** step through all 50 patches: the pedal plays each one
  for a moment. Turn your amp down.
- Close Zoom's own editors (Guitar Lab, Effect Manager) and browser editors while the plugin runs:
  they share the same MIDI port.
- Tested on an MS-70CDR with firmware 2.10. Installing custom effects is at your own risk: an
  effect that misbehaves can freeze the pedal until it is power-cycled; holding the leftmost
  knob while powering on gives the ALL INITIALIZE menu (resets patches, keeps effects). Make a
  backup first.
- Converting NAM captures and cab IRs needs [Node.js](https://nodejs.org) (`brew install node`).

## Building

Needs CMake and JUCE 9.0.4 (found installed, or downloaded).

```bash
git clone --recursive <this repo>
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

The build installs the VST3 and AU into `~/Library/Audio/Plug-Ins` and the standalone app into
`/Applications/Creative Sum`. Targets:

- `StompPilot`: the plugin (VST3, AU, Standalone).
- `StompPilotCli` (`stomp-pilot`): the same pedal code from the terminal: `info`, `scan`, `names`,
  `backup`, `select`, `knob`, `on`, `effect`, `install`, `remove`, `removed`, `putback`, `nam`, `cab`, `convert`, `get`.
- `StompPilotTests`: tests that need no pedal (codecs, effect files, effect list, conversion).
- `StompPilotSnapshot`: renders the editor to a PNG; `selftest=1` runs automation and project
  recall against a connected pedal and leaves its patch as it was.

User data (backups, cache) lives in `~/Library/Application Support/Creative Sum/Stomp Pilot/`.

## How it talks to the pedal

All over USB MIDI SysEx (`F0 52 00 61 … F7`), as reverse-engineered by the community:

| Command | Use |
| --- | --- |
| `50` / `51` | editor mode on / off |
| `29` → `28` | read the edit buffer (146-byte patch, bit tables in `src/core/PatchBits.h`) |
| `28` | write the edit buffer |
| `31 slot param lo hi` | live knob edit (slots 1-3) |
| `32 01 00 00 n …` | store the edit buffer as patch n |
| `33` | current patch (answered with a Program Change) |
| `60 …` | file system: list, read, write, delete (effects and `FLST_SEQ.ZDT`) |

See `docs/` of [ZoomMultistompZDL](https://github.com/themanro/ZoomMultistompZDL) for the details.

## License

The code in this repository is MIT (see `LICENSE`). Third-party code and data: `THIRD_PARTY.md`.

It is built with [JUCE](https://juce.com), which is not part of this repository and has its own
licence (AGPLv3, or a commercial JUCE licence). Anyone who distributes binaries of Stomp Pilot
must comply with JUCE's terms.

# Third-party code and data

## ZoomMultistompZDL (git submodule, `third_party/ZoomMultistompZDL`)

MIT, Roman Rusinov and contributors (upstream toolchain: Jannik Assfalg; Airwindows DSP: Chris
Johnson; Matujuice effects: Luca Matturro). https://github.com/themanro/ZoomMultistompZDL

Used at run time: the effect database (`tools/effects_db.json`), the community effects (`dist/`),
the NAM and cabinet engines and loaders (`tools/nam_template*`, `tools/cab_template`,
`tools/*.js`). Its documentation is the source of the SysEx file commands, the effect-list format
and the slot 4-6 behaviour implemented in `src/core/`. Zoom's own files are not part of it, and
not part of this repository.

## Patch bit tables (`src/core/PatchBits.h`)

Generated from the bit tables in ZoomMultistompZDL's patch editor, which ports them from
g200kg's zoom-ms-utility (MIT).

## Fonts (`resources/fonts`)

Inter and Outfit, SIL Open Font License 1.1 (licence texts next to the fonts).

## JUCE

JUCE 9, used under its own licence (AGPLv3 or a commercial JUCE licence).

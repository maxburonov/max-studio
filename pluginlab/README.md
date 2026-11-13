# Max Plugin Lab

A separate program that measures effect plugins and puts everything Max Studio's models need into one folder (and a zip):
levels, sweeps, attack / release, harmonics, the null-test material, every parameter across its range, the factory presets
(values, state, `.vstpreset`, a picture of the panel, renders), the maker's preset files from disk, panel pictures and
checks (latency, the default measured twice, left-only input, other sample rates). Design: `design/plugin_lab_app.png`.

Windows: VST3. macOS: VST3 and Audio Units. Each plugin runs in a helper process (the same program, `--measure`), so a
plugin that crashes takes only the helper down; the plugin scan works the same way (`--scan`).

## Build on Windows

Needs: Visual Studio 2022 (Desktop development with C++) and CMake 3.22+ (Visual Studio's own is fine).

1. Get the repository (the whole `max-studio` folder: the program uses `tracktion_engine/modules/juce`).
2. Double-click `pluginlab\Build Max Plugin Lab.bat`.
3. The program: `pluginlab\build\MaxPluginLab_artefacts\Release\Max Plugin Lab.exe`, and a zip of it in `pluginlab\`.

Or without building: GitHub > Actions > "Max Plugin Lab (Windows)" > the latest run > Artifacts > `Max-Plugin-Lab-Windows`.

## Build on macOS

```
cmake -S pluginlab -B pluginlab/build -G Xcode   # or Ninja
cmake --build pluginlab/build --config Release
```
On a Mac the panel pictures need the Screen Recording permission (System Settings > Privacy & Security).

## 1.7: plugins that learn from the audio

Some plugins listen first and set themselves (a vocal chain that analyses the voice, for example). With the chip
**Learns: new instance per file** (on the *Voice + mix* card) every material file goes through its **own new instance**
(nothing learnt from the files before), is played **once to let it listen**, and then rendered. Next to the renders, in
`learn\`: the listening pass itself (`<file>.wav`), every parameter after listening (`<file> params.txt`, the ones the
plugin moved by itself marked `*` and listed at the end) the plugin's state (`<file> state.bin`) and, with *Plugin panel* on, a picture of its panel after listening (`<file> panel.png`: the chain it set up). Use it with
**Mix control: As the plugin has it**, and material that starts with the singing (no long silence at the start: only the
first 30 s are used).

Two more chips (1.7.2) work with *Learns*: **+ modules one at a time** - after listening, the file again with only one module
on (every `<Module> On` switch: `EQ On`, `Compress On`, `De-ess On` ...) and with all of them off (`learn\<file> modules\`);
**+ test signals through the learnt chain** - the chosen test signals (levels, sweep, attack / release, harmonics) through
the chain it set up for that voice (`learn\<file> signals\`): its EQ curve, compression curve and so on per voice.

With **Every parameter** the chip **Only: …** limits the sweep to the parameters named there (comma separated), e.g.
`Intensity, Match Amount` for a plugin that sets the rest itself.

## Using it

1. Tick the plugins on the left (it reads each one's parameters and presets for the estimate).
2. Choose what to collect (the profile "Everything (for a model)" is all of it).
3. Put your vocal / drums / bass / mix WAVs into the material folder (`<Save to>\_material`): they go through every setting.
4. Start. A DSP-card plugin (UAD) is run in real time at the interface's sample rate (choose the interface at the top).
5. When done: `Max Plugin Lab <date>.zip` in the Save-to folder - that is what goes to Max Studio.

Folder per plugin: `plugin.txt` (the format the analysis tools read), `plugin.json`, `report.html`, one folder per setting
(`default`, `driven`, `<Parameter> - <value>`, ...: WAVs + `settings.txt`), `presets\NNN <name>\` (values, `state.bin`,
`.vstpreset`, `panel.png`, renders), `preset files\` (copied from disk), and `_signals\` (the exact test signals).

Presets (1.1): besides the plugin's own preset list, the maker's preset files on disk (`.vstpreset`, Slate's `.epf`,
`.preset` ...) are read against the plugin: a `.vstpreset` is loaded as the plugin's state, a text / XML file's names
and values are matched to the plugin's parameters by name (the value as the control shows it, or 0..1 - checked by
reading it back). Each one readable is rendered (`preset files rendered\NNN <name>\`: WAVs + `settings.txt` with what
was matched and every parameter after loading it); `preset files read.txt` lists them. Press "Rescan plugins" once so
the list shows the count.

Settings: every setting gets the core signals (levels, sweep, attack / release, 15 s of the vocal); the default, the
driven settings and every switch step get all of them.

## Licences

JUCE 8 (AGPLv3 / commercial; inside `tracktion_engine/modules/juce`), with the VST3 SDK (MIT) and, on Windows, the ASIO
SDK (GPLv3 / Steinberg's licence) that JUCE carries. No other third-party code.

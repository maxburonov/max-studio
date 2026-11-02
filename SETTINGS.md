# Max Studio — Settings

One central store (`src/SettingsCore.h`), every setting described once (`src/SettingsCatalogue.h`), shown in the
Settings window (`src/SettingsWindow.h`, Cmd+,): sidebar of sections + search, rounded cards, a reset dot on every
setting that differs from its default, a Global / Project badge on project settings, a RESTART tag where needed.

- Values are kept in `~/Library/Application Support/Max Studio/Max Studio.settings` (same file and keys as before).
- **Project** settings can be given a value for one project only (badge → "This project only"); it is saved inside
  the project and is never part of Undo. Advanced → "Use this project's settings for new projects".
- Migration: `prefs.version` (now 2). A backup of the settings file is made first (`Settings backups/`).
  v1 → v2: `clickRecordOnly` → `metronome.when`, `lufsTarget` (list id) → `loud.target` (index).
- Export / Import (JSON), Reset all (with a backup), per-setting reset.

| Section | Setting | Key | Scope | Default | Range / choices | Applied in |
|---|---|---|---|---|---|---|
| General | Open the last project on start | reopenLastProject | Global | on | | Main (start) |
| General | Recent projects to remember | recent.count | Global | 12 | 0–30 | Project::addRecent |
| General | Tempo (new projects) | new.tempo | Global | 120 BPM | 30–300 | Project::newProject |
| General | Time signature (new projects) | new.timeSig | Global | 4/4 | 4/4 3/4 6/8 2/4 5/4 7/8 12/8 | Project::newProject |
| General | Projects folder | projects.folder | Global | Music/Max Studio/Projects | folder | Settings::projectsDir |
| General | Time display | lcdPosMode | Global | Bars + Time | Bars + Time / Bars / Time | TopBar LCD |
| General | Show tooltips (Quick Help) | tooltips.show | Global | off | | Main tooltip window |
| General | Tooltip delay | tooltips.delay | Global | 350 ms | 100–2000 ms | Main tooltip window |
| Mixing | Pan law | mix.panLaw | **Project** | 0 dB | 0 / -2.5 / -3 / -4.5 / -6 dB | te::setDefaultPanLaw (every track / bus volume & pan) |
| Mixing | Loudness target | loud.target | Global | -14 LUFS | 5 presets | master loudness meter |
| Editing | Smart Tool | smartTool | Global | on | | ClipView |
| Editing | Flex Time | flexView | Global | off | | ClipView, Flex button, Cmd+F |
| Editing | Ripple edit | rippleMode | Global | Off | Off / Per track / All tracks | edit commands |
| Editing | Clicking a clip moves the playhead | edit.clickLocates | Global | on | | ClipView::mouseUp |
| Editing | Snap to grid | edit.snap | Global | on | | ArrangeView |
| Editing | Grid size | edit.grid | Global | 1/4 | 1/16 … 1 bar | ArrangeView |
| Editing | Follow the playhead | view.follow | Global | on | | ArrangeView |
| Editing | Track height | track.height | Global | 62 px | 28–220 px | ArrangeView |
| Editing | Channel EQ on every new track | defaultEqOnNewTracks | Global | on | | new tracks |
| Editing | Several files dropped at once | dropMulti | Global | Separate tracks | 3 choices | drop handling |
| Editing | Undo steps kept | undo.steps | Global | 100 | 30 / 100 / 500 / 2000 | Edit undo manager |
| Recording | Metronome plays | metronome.when | Global | Playback + recording | 2 choices | Edit click track |
| Recording | Click volume for new projects | metronome.volume | Global | 100 % | 20–100 % | Project::newProject |
| Recording | Accent the first beat in new projects | metronome.accent | Global | on | | Project::newProject |
| Playback | Return to start position on stop | returnOnStop | Global | on | | transport |
| Audio | Audio device, sample rate, buffer | (device) | Global | | | JUCE device manager |
| Audio | Low Latency limit | lowLatencyMs | Global | 3 ms | 1 / 3 / 5 / 10 / 20 ms | Low Latency button |
| Audio files | Loops follow tempo and key | followOnDrop | Global | on | | drop handling |
| Audio files | ...and the chord track | followChordsOnDrop | Global | on | | drop handling |
| Audio files | AI names, icons, colours | ai.nameOnDrop | Global | on | | drop handling |
| Audio files | Render folder | render.folder | Global | next to project | folder | Render dialog |
| Audio files | Render file name | render.pattern | Global | $project $region | text | Render dialog |
| Audio files | Stretch algorithm | stretch.default | Global | Polyphonic HQ | HQ / light / Beats | StretchModes::preferredFor |
| Audio files | Voices use Soloist | stretch.voiceSoloist | Global | on | | StretchModes::preferredFor |
| Plugins | Run Intel-only plugins (Max Bridge) | bridge.enabled | Global | on | | BridgeSupport::shouldBridge |
| Plugins | Blocked plugins → Allow all again | (action) | | | | bridge-blacklist.txt |
| Plugins | Quick FX order | quickFxSort | Global | By type | By type / A-Z / My order | Quick FX |
| Plugins | Installed plugins | (panel) | | | | plugin list |
| Appearance | Theme | theme2 (panel) | Global | Studio Grey | | ThemeManager |
| Appearance | Interface size | ui.scale | Global | 100 % | 90–150 % | Desktop scale |
| Appearance | Windows fade in | animateWindows | Global | on | | windows |
| Appearance | Show the master channel | masterVisible | Global | on | | main window |
| Appearance | Tempo lane under the tracks | tempoAtBottom | Global | on | | arrange |
| Backups | Back up every | backupMinutes | Global | 5 min | 1–60 min | Project backups |
| Controllers | FaderPort, MIDI Learn, monitor | (panel) | | | | ControllersPanel |
| Controllers | Keyboard shortcuts | keyMappings (panel) | Global | | | KeyMappingEditor |
| Performance | Read stretched audio ahead | perf.readAhead | Global (restart) | on | | engine behaviour |
| Performance | Bypassed plugins use no CPU | perf.dropBypassed | Global (restart) | off | | engine behaviour |
| Performance | Cache clip pictures | perf.clipCache | Global | on | | ClipView |
| Advanced | Logs / export / import / defaults / reset all / hidden settings | | | | | |

## Not yet (in the TZ, needs more engine / UI work — no fake switches were added)
Language, update checks, default key / sample rate for new projects, fader range and scale, dual pan, meter peak
hold / fall-off / K-scales / pre-post, dither on render, modifier-key map, mouse wheel modes, fade / crossfade
defaults, clip overlap behaviour, waveform style, quantize / comping defaults, recording modes, pre-roll, record
format / path / safety copy, MIDI capture length, input quantize, auto-arm, sync (MIDI clock / MTC), latency
readout and device-change handling, media folder policy, naming tokens for recordings, peak cache, plugin scan paths
UI, per-plugin bridge override, PDC per project, shortcut presets, audio threads, anticipative processing,
log level, track colour palette (next TZ).

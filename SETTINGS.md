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
| General | New projects: pan law | new.panLaw | Global | -3 dB | same list | written into each new project as its own mix.panLaw; older projects keep the app-wide law (302) |
| Mixing | Loudness target | loud.target | Global | -14 LUFS | 5 presets | master loudness meter |
| Editing | Smart Tool | smartTool | Global | on | | ClipView |
| Editing | Flex Time | flexView | Global | off | | ClipView, Flex button, Cmd+F |
| Editing | Ripple edit | rippleMode | Global | Off | Off / Per track / All tracks | edit commands |
| Editing | Touch return time | auto.touchReturn | Global | 150 ms | 0-2000 ms | te::AutomationRecordManager::setGlideSeconds (302) |
| Playback | Clicking in the arrange moves the playhead | edit.clickLocates | Global | on | | ClipView::mouseUp |
| Editing | Snap to grid | edit.snap | Global | on | | ArrangeView |
| Editing | Grid size | edit.grid | Global | 1/4 | 1/16 … 1 bar | ArrangeView |
| Playback | Follow the playhead | view.follow | Global | on | | ArrangeView |
| Editing | Track height | track.height | Global | 62 px | 28–220 px | ArrangeView |
| Editing | Channel EQ on every new track | defaultEqOnNewTracks | Global | on | | new tracks |
| Editing | Several files dropped at once | dropMulti | Global | Separate tracks | 3 choices | drop handling |
| Editing | Undo steps kept | undo.steps | Global | 100 | 30 / 100 / 500 / 2000 | Edit undo manager |
| Recording | Metronome plays | metronome.when | Global | Playback + recording | 2 choices | Edit click track |
| Recording | Click volume for new projects | metronome.volume | Global | 100 % | 20–100 % | Project::newProject |
| Recording | Accent the first beat in new projects | metronome.accent | Global | on | | Project::newProject |
| Playback | Return to start position on stop | returnOnStop | Global | on | | transport |
| Playback | Play starts from: the marquee selection | playFrom.marquee | Global | off | (was bit 1 of playFrom2) | TopBar::togglePlay |
| Playback | Play starts from: the cycle start | playFrom.cycle | Global | off | (bit 2) | TopBar::togglePlay |
| Playback | Play starts from: the selected region | playFrom.region | Global | off | (bit 4) | TopBar::togglePlay |
| Playback | Play starts from: where you last put the playhead | playFrom.lastLocate | Global | on | (bit 8) | TopBar::togglePlay |
| Playback | Stop at the end of the project | playback.stopAtEnd | Global | off | not while cycling / recording | TopBar timer |
| Playback | Hear the audio while dragging the playhead | playback.scrub | Global | off | TransportControl::setUserDragging | Ruler, PlayheadOverlay |
| Appearance | Waveform look | clips.waveStyle | Global | Light on the track colour | Light / Dark on a bright region | ClipView::paint |
| Audio | Audio device, sample rate, buffer | (device) | Global | | | JUCE device manager |
| Audio | Low Latency limit | lowLatencyMs | Global | 3 ms | 1 / 3 / 5 / 10 / 20 ms | Low Latency button |
| Audio files | Loops follow tempo and key | followOnDrop | Global | on | | drop handling |
| Audio files | ...and the chord track | followChordsOnDrop | Global | on | | drop handling |
| Audio files | AI names, icons, colours | ai.nameOnDrop | Global | on | | drop handling |
| Audio files | Render into the project's folder | render.intoProject | Global | off | | Render dialog |
| Audio files | Render folder | render.folder | Global | Music / Max Studio / Renders | folder | Render dialog |
| Files & Render | Keep the sends (bounce) | bounce.sends | Global | on | | Bounce in Place |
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
| Performance | Rest plug-ins while stopped | perf.stopRest | Global | on | on / off | te::PluginSilenceGate: stopped, an effect fed only silence whose output has rung out is not called; first sound / Play runs it again, nothing rebuilt (302) |
| Performance | Rest after | perf.stopRestAfter | Global | 2 s | 0-30 s | quiet time (input and output) before an effect rests |
| Performance | Bypassed plugins use no CPU | perf.dropBypassed | Global (restart) | off | | engine behaviour |
| Performance | Cache clip pictures | perf.clipCache | Global | on | | ClipView |
| Advanced | Logs / export / import / defaults / reset all / hidden settings | | | | | |

| General | Collect audio into the project folder | project.collect | Global | on | | MainComponent::collectOnSave -> collectMedia (copies into <project>/Audio) |
| General | Key (new projects) | new.key | Global | Not set | 24 keys | Project::newProject (maxKey) |
| Mixing | Peak hold | meter.peakHold | Global | 1.5 s | Off / 1 s / 1.5 s / 3 s / until clicked | every level meter |
| Mixing | Track meters before the fader | meter.preFader | Global | off | on / off | each track's level meter just before its fader (Project IdleTracks::placeMeters) (302) |
| Mixing | Meter fall-off: tracks | meter.fallTracks | Global | 72 dB/s | 6.3 / 11.8 (IEC I) / 20 / 30 / 50 / 72 / 120 dB/s | track meters (per second, any redraw rate) |
| Mixing | Meter fall-off: master | meter.fallMaster | Global | 11.8 dB/s | same list | the master meter |
| Mixing | New send taps | mix.sendTap | Global | Post-fader | Post-fader / Pre-fader / Pre-FX (dry) | where a new send is put in the chain |
| Mixing | New send level | mix.sendLevel | Global | 0 dB | 0 / -6 / -12 dB / off | a new send's level |
| Playback | Follow style | view.followMode | Global | Page | Page / Smooth (centred) | PlayheadOverlay |
| Editing | Mouse wheel | view.wheel | Global | Scroll | Scroll / Zoom at mouse | ArrangeComponent::mouseWheelMove |
| Recording | Count-in length | countIn.length | Global | 1 bar | 1 bar / 2 bars / 1 beat / 2 beats | Record count-in |
| Audio files | Render bit depth / sample rate / dither / normalise / tail / show in Finder | render.bits / rate / dither / level / tail / reveal | Global | 24-bit, device rate, on, off, none, on | | Render dialog defaults |
| Audio files | Waveform cache → Clear | (action) | | | | thumbnail cache + folder |
| Plugins | Plugin windows stay on top | plugins.onTop | Global | on | | PluginWindow |
| Backups | Backups kept per project | backups.keep | Global | 50 | 1–500 | Project::backupNow |
| Controllers | MIDI inputs (switch per device) | (panel) | | | | te MIDI input devices |
| Performance | Audio threads | perf.cpus | Global (restart) | all | 1…cores | MaxEngineBehaviour |
| Performance | Latency now (input / output / round trip) | (panel) | | | | audio device |
| Advanced | Copy diagnostics | (action) | | | | clipboard |
| Appearance | Theme | theme2 | Global | Studio Grey | Match system / Dark / Studio Grey | ThemeManager |
| Appearance | New track colour / single colour / palette / palette colours / re-colour by type | colour.newTrack / colour.single / colour.preset / palette.custom | Global | By type / Blue / Max Deep | | TrackPalette |

The Settings sidebar uses macOS System Settings style icons (white glyph on a coloured rounded square), long explanations wrap to two lines.
Self-test: every setting is set to a non-default value, read back and reset (59 settings), plus behaviour tests (pan law, meters, migration, search, export/import).

## Not yet (needs engine work or a real device to verify — no fake switches were added)
Language (the UI is English only), update checks, default sample rate per project (the device decides), fader range and
scale, dual pan, K-meter scales and pre/post-fader meters, modifier-key map, fade / crossfade defaults for new clips, clip
overlap behaviour, waveform style, quantize / comping defaults, recording modes (overwrite / loop takes), pre-roll, record
format / path / safety copy, MIDI capture length, input quantize, auto-arm, sync (MIDI clock / MTC), device-change
handling, copy-on-import policy, recording name tokens, plugin scan paths UI, per-plugin bridge override, PDC per project,
shortcut presets, meter refresh rate, log level.

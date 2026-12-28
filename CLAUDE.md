# Max Studio — notes for every session

Answer the user in Uzbek. Record every request in TODO.md and WORKLOG.md. Work step by step.

## Max Studio (the DAW)
- C++20, JUCE 8 + Tracktion Engine, macOS arm64 (min 13.0). Main code in `src/` (headers included from `src/Main.cpp`).
- No other DAW names in the UI (Logic, Pro Tools, Cubase, Reaper, FL Studio ...).
- Designs are shown as PNG mockups first, then coded (`design/`). Accent colours always saturated (vivid, not pastel);
  no yellow / amber accents (user, 2026-11-07); exception: analog meter faces may have a warm incandescent backlight (user, 2026-11-07 23:01);
  exception: the hardware-modelled plug-ins Max G-Bus and Max A-Type have their own look in the hardware style (steel, wood, lamps,
  shadows, dim and worn parts) - the house design rules (accents, colours) do not apply to them (user, 2026-11-09 22:35-22:50).
  Not taken: other makers' names, logos, badges, and their artwork (no screenshots or traced copies of their plug-in panels).
  Colour roles (user, 2026-12-22 22:11): violet = a transport mode that is on (cycle, count-in, click), blue = a chosen switch of the
  arrange bar / snap only, everything else neutral grey (user, 2026-12-26 03:52: the one main button of a dialog and the tick boxes are blue); tracks: instruments green, audio blue. Do not spread violet or blue further.
  Exception (user, 2026-11-11 18:12): the rack plug-in is named "Max Virtual Mix Rack" (the user's choice); its modules keep our own looks.
  Exception (user, 2026-11-12 07:25 / 07:27): for now the rack's modules carry the reference modules' own names (FG-116, CS-EQ,
  Hollywood ...; our own names to be found later) - names only, no logos / artwork; review (trademark risk) before Max Studio
  is shared outside (TODO 305).
  Exception (user, 2026-11-12 09:53): each rack module takes the reference module's character in full - knob sizes and
  style, layout, meters, block colours - drawn by us in our own way (no pixels, traced outlines, logos or badges taken).
- Delivery: GitHub (maxburonov/max-studio, main) and the T9 drive ("/Volumes/T9/Max Studio") — check md5 against the
  last synced base first, never overwrite the user's own changes, never delete there (move to `_to_delete`).
- Every plugin of ours that follows a reference plugin (Plugin Lab measurements in "/Volumes/T9/Max Studio/Plugin Lab":
  levels, sweep, attack/release, harmonics, voice renders) takes those measurements over 1 to 1 - EVERY parameter measured
  across its range and carried over, not only the default (user, 2026-11-07, said twice) - and is checked by a null test:
  the same vocal through both at matching settings, one phase-inverted, the residual measured (dB under the reference
  render, and how much of the reference's own effect is left). This applies to all our plugins (Glow, Comp, Verb, EQ ...).
  Exception (user, 2026-11-16 23:16): Max Voice does not have to give back Instinct - it must be better. Instinct's
  measurements are the baseline to beat on measured criteria (docs/maxvoice/better.md), not a 1:1 target.
- The user builds on the Mac himself ("Build Max Studio.command"); say "build'ga tayyor" after a clang syntax check.
  The Mac build also writes "Max Studio <version>.zip" (app + install notes) for other Macs.
- Version (user, 2026-11-11 23:21): raise the patch number by one with every change sent for a build -
  0.1.1, 0.1.2, 0.1.3 ... (CMakeLists.txt `project(MaxStudio VERSION x.y.z)`), and say the new number.

## Max Pitch — not in the DAW any more (user, 2026-11-08 11:40)
- Max Pitch was taken out of Max Studio completely: it will be made again from the start as a separate program, with
  the voice datasets trained again. The last in-DAW version is the GitHub branch `archive/max-pitch-v1`
  (engine `mspitch/`, editor `src/PitchEditor.h`); its spec `docs/pitch/TZ.md`, `docs/pitch/PROMPT.md` stays for the new one.
- Do not add pitch-editor code back into the DAW (this rule does not cover Max Voice: its TUNE module - real-time pitch
  correction inside the plug-in - is allowed, user 2026-11-17 02:21). Exception (user, 2026-11-09 14:46): one render command, "Match to
  reference" (a vocal tuned to a reference vocal, smart - places sung differently on purpose stay), no editor window - the hand-drag exception of 2026-11-10 14:16 ended 2026-11-23 (the window has no editor; the user cleans the result by hand in Melodyne; the app marks the places). Old projects: clips edited with it keep playing their render; the clip
  menu offers "Back to the original recording".
- The plug-ins' DSP that lived in `mspitch/dsp` is now `maxdsp/` (namespace `maxdsp`, standard C++20, Catch2 tests):
  BreathControl (Max Breath), Enhancer + Dop361 (Max Glow), CompModel; fit tools in `maxdsp/tools`.
- Tests: Catch2 (C++), pytest (Python research). Never claim a number that was not measured; give the method.
- Frameworks (user, 2026-12-01 04:53): Max Studio stays 100% on JUCE and Tracktion Engine. Selling is not the plan any more; if it ever
  is, the user buys the commercial licences (JUCE, Tracktion) from the companies - no reason to move off them for licence reasons.
  Our own engine (Max Engine, maxengine/) was removed from the code on 2026-12-01 04:54 (user: "Koddan o'chir o'z dvijogimizni"); the last
  version is the GitHub branch `archive/max-engine-v1` (its plan: docs/engine/PLAN.md there). Do not build another engine; the DAW plays on Tracktion.
  Max Script (Lua scripting, maxscript/) was removed too on 2026-12-01 04:58 (user: "Max script ham kerak emas"); last version = branch
  `archive/max-script-v1`. No scripting language in the DAW. New standalone code (maxdsp/) stays plain C++20 as before.
- Direction (user, 2026-12-01 04:59): "We are building the DAW to make our work EASIER, not harder." No deep side-projects (own engine, scripting
  languages, importers, new infrastructure). Before starting something big, ask: does it make his daily work simpler? If not, do not start it.
- Time (user, 2026-12-02 20:20): "there is a lot of work, I do not have the time". So: few questions, small safe steps, no new features piled on
  untested builds; every build comes with a SHORT check list (3-5 steps, a few minutes). Do the rest myself.
- Drums taste (user, 2026-12-25 02:26): no thin kicks. A kick is always layered (sub + punch + click, in phase, tuned to the song) and must hit.
- Grounds (user, 2026-12-28 05:08): "Menga asosing bo'lmasa biror narsani aytma". Say nothing to him without a ground: before stating what he did or did not do,
  what was built, tested or is on T9, check the record (WORKLOG, T9, his logs). What is not checked is said as not checked, or not said.
  New code is read for its logic before it is handed over, not only run through the hooks (2026-12-28: fades, Bounce Track).
- Commits (user, 2026-12-28): pushed to GitHub only as Max Buronov (git user Max Buronov, maxburonov@users.noreply.github.com) - no Claude author,
  co-author or session lines in commit messages.
- Third-party code: say the licence before adding it. Do not copy closed products' code, UI or algorithms.

## Build / test commands (server)
- App syntax check (cloud session): `tools/syntax_check.sh` (sets itself up on the first run; exit 0 = clean)
- Plug-in DSP alone: `cmake -S maxdsp -B /tmp/mdb -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build /tmp/mdb && /tmp/mdb/maxdsp_tests`
- Screenshots: `./shot.sh <name> "<hooks>" dark|logic <secs>` (WINSIZE=1280x760 for a window size)

# Independent review, 2026-11-14 01:32-01:45 (four reviewers, code reading only, nothing run on the Mac)

The user asked for an independent tester team that knows how REAPER and Logic are built, with harsh criticism.
Verified by me in the code: render path (R1) and the worker real-time upgrade (P1). The rest is the reviewers' reading.

## Render (offline crackle + delay from a varying point)
- R1 [verified] The offline switch (0.1.26) is in the RenderTask constructor that only EditClipRenderJob uses. The Render
  dialog calls render_utils::createRenderTask (Renderer.cpp:16-52), which builds the graph with no offline switch -> every
  plug-in is prepared kRealtime and rendered faster than real time. Fix: switch in createRenderTask before the graph (one
  helper for both constructors), dualMonoR too; NodeRenderContext:167 becomes a check + log.
- R2 Latency compensation is taken at graph build; flushAllPlugins -> reset() (Instinct recomputes latency) comes after;
  restartPlayback does nothing while rendering -> stale PDC. Fix: compare after the flush, rebuild once or fail with a log.
- R3 The message thread touches plug-ins during a render (updateFromPlugin refreshParameterList / Values, plug-in window A/B
  state) -> races. Fix: defer while edit.isRendering().
- R4 Render block = 512 (default) vs playback 256; IdleTracks flips stoppedLight / updateNumCPUs during a render.

## Playback CPU (playing 19-22 % vs 13 % on 11-11 vs REAPER 9.6 %)
- P1 [verified] tracktion_NodePlayerThreadPools.cpp:59 (also :194, :304) upgrades the CREATING thread to real-time, not the
  workers; workers only get SCHED_RR and join the workgroup without checking. Workers can sit on E-cores; the audio thread
  busy-waits in waitForFinalNode. Fix: upgrade inside runThread, then join, check, log.
- P2 Play path: wakeForPlay -> setLight -> updateNumCPUs holds the audio callback lock while threads are joined and spawned
  -> glitch at Play. Fix: create the pool once and park threads; never setNumThreads while running. Thread counts N / N-1 /
  workgroup cap differ; the real worker count is never logged.
- P3 Callback load 34 % is mostly the arithmetic of 4 threads instead of 10 (wall time incl. busy-wait); "4 fast cores" is
  not true - nothing pins to P-cores. Process CPU 13 -> 20 % not attributed (E-cores / spin / device combiner).
- P4 Architecture gap: no render-ahead (anticipative FX); each track ~9-10 serial nodes. Lever: render non-live tracks
  2-4 blocks ahead on workers; fold volume/pan/meter/mute into one track task. Needs a new player.
- P5 PerfLog AudioWatch wakes every 1 ms and thread_suspends the audio thread on a late callback (perturbs what it measures);
  VolumeAndPan reads CachedValues on the audio thread (data race).

## Plug-in hosting / crash safety
- H1 Crash handler not async-signal-safe (Main.cpp:89-99: String, backtrace, file writes, _Exit) -> can deadlock on a
  corrupt heap; suppresses the macOS crash report; installed in helper processes too (inflates counts).
- H2 Bridge trusts shared memory channel counts (Bridge.h:374) -> a dying helper can crash the host audio thread.
- H3 Hung helper never detected: render waits 4 s per block, get/setState 10 s, load 60 s.
- H4 Use-after-free: onLost lambda captures raw this; pipe thread never joined.
- H5 ARA null deref: tracktion_ARAWrapperInterfaces.h:1684 regionSequences[trackID]-> after a find() at :1669.
- H6 ARA contentHasChanged loop: every notification refreshes every ARA clip, no coalescing, ModelUpdater per clip,
  markAsChanged every pass.
- H7 Linked copies: unlink not undoable and no updateContent; move-by-track keeps a stale archive; map never pruned.
- H8 Safe mode skipped when a .maxs is double-clicked; not per plug-in.
- H9 Every plug-in's state read on the message thread for every backup.
- Design: step 0 Reason-style (culprit recorded signal-safely, disabled at next start); step 1 arm64 sandbox via Max Bridge
  (universal helper, per-plug-in "separate process", auto after a crash; ARA cannot be sandboxed; +1 block latency or a
  synchronous mode; helper must join the audio workgroup).

## Workflow / UI thread
- W1 Render does not lock the project: Cmd+Z / delete / open / quit during a render -> Edit destroyed under the render thread.
- W2 Double-clicking a .maxs drops unsaved work (anotherInstanceStarted without confirmDiscard).
- W3 Quit / switch save is async; failure is not reported and the lock + recovery are deleted anyway.
- W4 Idle-track sleep ignores output routing to another track -> a bus fed by direct outputs can go silent.
- W5 One global recovery.maxs, not cleared on save / switch; restore can bring back an older state or another project.
- W6 pruneBackups prefix "Song_" also matches "Song_2_..." -> deletes another project's backups.
- W7 Bounce in place mutes the whole source track; only the first track of a multi-track selection; no tail; routing not kept.
- W8 Glue: synchronous, usePlugins=false drops clip FX; MIDI glue ignores mute.
- W9 Chain / routing paste: nested IDs duplicated, automation pasted, cross-project dest matched by ID (sequential IDs),
  pre-fader sends become post-fader.
- W10 Move clips by tracks not all-or-nothing on drag; overlaps not resolved.
- W11 Screen stops: picture + every plug-in state on every Cmd+S; project open keeps both projects' plug-ins; PerfLog
  latency watcher restarts playback on each change; IdleTracks rescans on every tree change; play-from guesses.
- W12 Clean unused audio: design (scan all .maxs incl. backups / recovery / templates; takes, comps, freeze, ARA, undo;
  list with sizes, all unticked; Move to Trash + manifest). tidyPeaks counts only getOriginalFile.

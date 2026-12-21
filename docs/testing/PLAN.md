# Max Studio - how the DAW is checked (user, 2026-12-22 01:23 - 01:34)

"Windows and behaviour must be stable." Four layers; 1-3 run on the server (Linux build, Xvfb), 4 on the Mac.

## 1. Model tests (every build)
Headless, through the real code: tracks, audio / MIDI items made, deleted, moved, split, copied; MIDI notes;
save -> load. After each: Undo gives back exactly the state before (ValueTree compared, property order ignored),
Redo the state after, one action = one Undo step, save -> load keeps every track / clip / note.

## 2. Monkey test (`MAXSTUDIO_SHOT=monkey`, `/home/claude/monkey.sh <seed> <steps>`)
Thousands of random real commands (the menus' own commands, minus file dialogs / record / render / quit), clip
selections and moves, playhead jumps, window sizes, Escape on open dialogs. Each step is printed before it runs
(a crash or freeze shows the last one). Every 40 steps: every clip sane, Undo + Redo = same project; every 200:
save -> load. Runs on the normal build and on the ASan/UBSan build (memory errors with the file and line).
Goal: seeds 1-10 x 3000 steps with no crash, no freeze, 0 failed.

## 3. Windows and standards
Every window opened, shot, closed: text not cut, nothing off screen, Esc / Cmd+W close it, Enter = the main
button, focus back on the main window afterwards (Space plays the project again), menu shortcuts without clashes,
pictures compared with the last build.

## 4. On the Mac (what the server cannot do)
Audio devices, AU plug-ins, Retina drawing, real playback, timing of drawing (zoom), `auval` / `pluginval` for our
plug-ins. A 3-5 step list per build; computer use only with the user's yes.

## DAW conventions checked (common to good DAWs, not copied from one)
- Zoom keeps the point under the mouse (or the playhead) in place; the grid, the ruler and the clips move together
  in the same frame; the grid gets finer / coarser with the zoom; snap follows the grid.
- A new clip / track shows at once; waveforms appear at once (coarse first, fine after).
- One action = one Undo step, named in Edit > Undo; Undo / Redo never change anything else.
- Select / copy / cut / paste / delete behave the same in every editor; Delete never deletes the track when a clip
  is selected.
- Shortcuts the same in every editor; Space = play / stop wherever the focus is after a window closes.
- Esc closes a dialog without changes; Enter confirms; Cmd+W closes the front window.
- Windows remember their place and size; none opens off screen.
- Nothing is lost on save -> load (tracks, clips, notes, automation, plug-in state, markers, tempo).

# 300: studying a reference DAW (Reaper first, then Logic) - brief for the session that does it

Asked by the user 2026-11-11 19:34-19:41. Done in its own chat on the Mac mini, so the VMR work (299) in the
other chat keeps its link to the Windows PC.

Rules (from the user and CLAUDE.md):
- Learn by watching and measuring only: no reading, decompiling or disassembling their code or internal files.
- Our own spec, our own design and code; no other DAW names in Max Studio's UI; no copied look.
- Computer use only for the app the user grants (Reaper, later Logic) and Finder; ask before running anything else.
- Never claim a number that was not measured; give the method.

What to find out, each written down as: what it does / how it was measured / what Max Studio should do:
1. Windows and workflow: arrange, mixer, routing, FX chains, sends, buses / folders, track templates, shortcuts.
2. Signal order: input -> FX -> fader -> pan -> sends (pre / post) -> bus -> master; latency compensation.
3. Meters and peaks: test signals (sine, impulse, bursts); rise / fall / peak hold / clip; compare with IEC 60268,
   EBU R128 / ITU-R BS.1770.
4. Renders measured to the sample: pan law, fader curve, automation interpolation, dither, clipping.
5. Speed: CPU and redraw on a heavy project (relevant to our perf.log work).
6. Their published manuals / API docs and their plain-text settings / project files (.ini, .rpp) as references.

Write results to docs/daw_study/<app>.md; record the work in TODO.md (item 300) and WORKLOG.md.

# Workflow notes from a reference program (read 2026-12-03)

Source: only the program's own public texts (Quick Start PDF, the "what's new" list in its bundle) and
the user's own screenshots of its windows. Nothing from its binary or libraries (its licence forbids that,
and CLAUDE.md says no closed code / UI / algorithms). Names, looks and code are ours; these are ideas about
HOW work flows, to decide what makes the daily work easier. Nothing here is a plan until the user says so.

## Render window and queue (what its users get)
- The render window is NOT modal: it stays open and the song can be edited / the range marked while it is open.
  It can reopen itself after a render (option) or close itself (option).
- Bounds to render: whole project, selected items (clips), selected regions, time selection, razor/area edits,
  custom range. A region x track matrix: choose which regions and which tracks become files.
- Queue: "add" from the render window (the window stays), the queue window refreshes while open, table with
  date, project, bounds, format, target; Render selected / Render all / Remove selected.
- Delay render start: lets samples load / the audio device rate change before a queued render (we have no such thing).
- Dry run (no file written): measures peaks / loudness first; then a button to do the real render.
- After the render: statistics page (peak, loudness, a short-term loudness histogram, clipped samples).
- Presets for the whole render setup (can be saved with an empty folder); file-name wildcards; option to
  never overwrite (increment the name).

## Selection, cycle, ruler
- Two separate ranges: loop (cycle) and time selection; an option links them; Esc clears.
- Short keys: set time selection to a clip (shift + double-click), M marker, Shift+M named marker,
  Shift+R region from the time selection; actions: cycle = current / previous / next region, cycle <-> time
  selection, move selection start/end to the cursor keeping its length.
- Ruler: time shown in several formats (bars, H:M:S, frames), primary beats highlighted, markers / regions can
  be hidden from the ruler and managed in a manager window.

## Windows
- Managers (tracks, regions/markers, groups) remember their column order and width.
- A searchable action list where any command gets a key; "right-click everything to find out what it does".

## Candidates worth checking in Max Studio (check first whether we already have them)
1. Render window non-blocking (done in 0.1.133) - watch how it feels.
2. "Render selected clips" straight from the clip context menu (one click, no dialog).
3. Cycle from the selected clip / from a marker region with one key.
4. Dry-run / render statistics after a render (peak, loudness, clipped samples) - we already read back
   clipping and loudness (checkRendered); a short summary line could be enough.
5. Never overwrite: queue already keeps names unique; the render window too (getNonexistentChildFile).
Not worth it now (deep, rule "make work easier, not harder"): region x track matrix, razor edits, delay start.

## Seen in the running program (2026-12-03, empty project, nothing changed)
- The render window ("Render to File") is a separate window, NOT modal: with it open, Play in the main window
  worked (time ran 0:00.490) - checked by pressing Play / Stop while it was open.
- Its ruler shows the bar number with the real time under it (5.1 / 0:07.500, 9.1 / 0:15.000 ...) - the same as
  what Max Studio's ruler does since 0.1.132.
- Its menus and popups are drawn by the program itself: the background control could not open them, so the
  Queue menu and the Bounds list were taken from the user's screenshots, not from the running program.

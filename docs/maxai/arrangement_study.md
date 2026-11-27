# Arrangement study from the user's own screen recordings (2026-11-27)

Source: `/Users/max/Desktop/arrange` (18 screen recordings, no sound used, none with subtitles). Read so far: 4 of 18 (PARI PARI
PROJEKT, "QISQA TAHLIL ...", bandicam 2023-11-15, video_2026-11-27_05-04-29), by contact sheets (one frame every 15 - 20 s) and a few
full-size frames. What is written here is what was SEEN on screen (track names, where items sit, which sound sources were open);
no note was read out of a piano roll yet, no number is measured. Nothing is copied from any song: only the way the sessions are
organised.

## 1. The track template he builds (by role)
- Drums, programmed: KICK, SNARE (1, 2), CLAP (1, 2), SNAP, HIHAT (1 - 3), SNARE+HIHAT, LOOP 1 - 4, CAJON, SHAKE, TIMBAL, STOMP.
- Drums, traditional (audio loops): DOVUL MAIN / DOVUL LOOP (frame drum), NOG'ORA 1 / 2 (kettle drum pair), all at the same level as
  the programmed drums, long loop items across whole parts.
- Movement / transitions: VOC FX (1 - 3), FX (1 - 3), FILL (1 - 4), HIT, CRASH (1, 2), CYMBAL. FILL items are single short items on the
  last bar (or two) before a new part.
- Harmony: PAD (1, 2), AKKORD (chord instrument), PIANO / EL PIANO / LATINO PIANO (1, 2) / PIANO CHORD / PIANO-ATMOS, RHODES, KEY,
  GARMON (accordion), AC GTR CHORD (1, 2) and GTR STRM (strum, L / R, 1 / 2), EL GTR CHORD, DRIVE GTR (1, 2), STR (1 - 3, strings),
  BRASS STAB, BRASS (1, 2).
- Bass: BASS, MID BASS, SLAP BASS, INTRO BASS, RESSE / REESE BASS (1, 2) - a low synth and a mid / slap layer, not one bass.
- Hooks and solos: LEAD (1 - 3), SOLO LEAD, PLUCK 1 (+ its FX track), SOLO PLUCK, POPCORN (short plucks), ARP, BELL, SYNTH 1, WHISTLE,
  SAX SOLO, BRASS SOLO (1 - 4), STR SOLO (1 - 3), VIOLIN; Central Asian lead instruments: ZURNA (1, 2 solo), DUDUK (DAM = the drone,
  1, 2, ADDON), SAZ SOLO, EL SAZ (1, 2) SOLO, JUMBUSH SOLO, MEY (1, 2) SOLO.
- Voice: VC DEMO (a guide vocal), backing vocals as pairs (BV 1 L / 1 R ... 4 L / 4 R) under a VOCAL track.
- Each family is a folder: the group's name on top, its tracks inside, so a family is moved, muted and processed as one.

## 2. How the parts are built (as the items look on screen)
- Items are whole phrases: 4, 8 or 16 bars long, starting on bars 1, 17, 33, 49, 65, 81, 97 ... (the part edges). Colours change with the
  part, so a repeated part is a copy with the same colour.
- Drums and loops run as long continuous items through a part; hats / shakers are dotted rows (steady 8ths or 16ths).
- FILL / HIT / CRASH: one short item at the part edge - a fill, an impact and a crash together, then the next part starts full.
- Strings, pads and accordion: long block items under a whole part; plucks / arps: dotted rows in the middle register.
- Solos come in turns: several solo tracks (brass 1 - 4, strings 1 - 3, zurna, saz) each with a few short items, so the solo role
  passes from one instrument to the next instead of all playing together.
- The drone (duduk DAM) is one long item under a part.
- The arrangement grows by adding tracks from the drums outward: drums + bass first, then harmony, then the hooks, then solos and FX.

## 3. Sound sources open on screen (kind, not brands)
- A sample-library player with: a horn section library (keyswitched articulations), an acoustic guitar library with strum patterns, a
  Latin piano, an accordion library, a drum-kit library with a national drum kit.
- A modelled string instrument plug-in (viola / violin) for the string solos; a wavetable pluck synth with a "tropical / trance / balearic"
  pluck bank for PLUCK / ARP; a vintage-style polyphonic synth for KEY; a bass synth preset bank (reverb bass, organ bass, sub);
  a virtual analogue lead synth for LEAD.
- The mix chain on the top bar: a parametric EQ, a compressor, a plate / room reverb, a tape delay, a creative effects box, a shaper
  and a transient shaper.

## 4. What this means for Max AI (written into MaxAIKnowledge.h)
A track template for the Uzbek estrada / Latin-pop kind of song and the rule "solo role passes from instrument to instrument", "fill +
impact + crash at the part edge", "drone under a part", "phrase items of 4 / 8 / 16 bars".

## 5. Not yet known / next
- Tempo, time signature and key of each song (the top bar showed a 2/4 style counter in some frames: not confirmed).
- The actual patterns: the kick / snare / hat grids, the bass line rhythm, the chord comping (strum) and the solo lines are in the
  piano-roll frames; reading them needs full-size frames of those rolls (the contact sheets are too small). To do on the videos the
  user marks as finished songs.
- 14 recordings not opened yet.

# Second read (2026-11-27, "maksimal o'rgan"): 17 of 18 recordings

All 18 are the user's own sessions in one DAW with one track template. 17 were read (one, video_2026-11-27_05-04-43, would not
upload): every one by a contact sheet (6 - 12 frames), 10 full-size frames for the patterns. Positions below are read from the grid
on screen by eye (a 16th is about 7 px in those frames): right to the 16th in the clear frames, approximate elsewhere. No audio.

## Tempo and metre (read from the transport)
- Every session is counted in **2/4**. Tempos seen: 85, 100, 105, 122 BPM; one song has a tempo map (about 78 - 87 BPM, a live take
  followed by the grid). So his "bar" is half a 4/4 bar: a 16-bar part on his ruler is 8 bars of 4/4. Parts change on his bars
  17, 33, 49, 65 ... and at 2/4 that is every 8 or 16 of his bars.

## Percussion
- Layers, not one kit: kick, snare / clap / snap, 2 - 4 hats, then 2 - 8 LOOP tracks (audio loops and MIDI percussion from a national
  drum kit), DOIRA loops 1 - 4, NOG'ORA 1 - 3, QAYROQ (castanet stones), PAQA-PAQ, shaker 1 - 3, cajon, tabla, timbales, bongo fills.
  Items are 1 or 2 bars long and repeated end to end; each layer has its own fader (loops around -2 .. -7 dB, small percussion
  -12 .. -25 dB).
- A MIDI percussion loop (two pitches, low / high), per 2/4 bar of eight 16ths: hits on 16ths 3, 4 and 6 (high, low, high) -
  nothing on the downbeat; the kick has the downbeat.
- Qayroq: a steady row of short notes on every 8th with two alternating pitches. Paqa-paq: sparse, 2 - 3 hits in the second half of
  every other bar (an answer, not a pulse).
- An intro often has only the traditional loops (doira / nog'ora) and percussion for 4 - 8 bars; the kick, snare and hats come in
  together at the first full part.

## Bass
- Two layers: BASS (a synth, fader about -8 dB) and SLAP / MID / ORGAN MID BASS doubling some of its notes; REESE / SUB bass only in
  breaks or intros.
- The line is busy and short: mostly 16th-long notes in groups of two or three with rests between, stepping through chord notes with
  octave jumps, a different shape every bar, the same 8-bar shape repeated for the part. Often a short pickup note on the last
  16th before the bar line. It is not a held root.

## Chords and comping
- PAD / RHODES: long notes, one chord per 1 - 2 bars.
- Piano-roll frame (grid 1/8, velocities visible): triads in the middle register (around C4), three voices, each chord 1 - 2 bars,
  moving by the smallest steps (one or two voices change, the others stay - inversions chosen so that notes are shared), all at
  velocity 100. Above it an ostinato around C5: a three-note figure (upper, middle, lower) twice per bar on 16ths, the middle note
  accented (100) and the outer ones softer (80).
- PLUCK chord stabs: four-note voicing, two hits per 2/4 bar on the off 16ths (the 4th and the 7th of eight) - never on the beat.
- AKKORD (accordion / organ chord): short stabs on the off-beats, in pairs. PIANO-CHORD: a steady off-beat 8th row.
- Acoustic guitar: recorded live as strum + arpeggio, double-tracked and panned (GTR 1 L / 1 R, 2 L / 2 R), plus a programmed strum
  library for chords.

## Melody instruments
- BELL / pluck motif: a 4-bar arch (up to a peak and down, stepwise with one leap), then the same shape again starting from another
  note - 8 bars, repeated.
- Strings: three voices; STR 1 and STR 2 play the same line (doubling, likely an octave apart), STR 3 a slower counter-line; notes of
  1 - 2 bars, overlapping (legato), mostly stepwise.
- Solo instruments are short phrases answering the vocal: zurna, duduk, clarinet, sax, trumpet, violin (some as live audio L / R),
  saz / mandolin (stereo pairs), a Balkan-style brass ensemble, an accordion solo. Several are bounced to audio after playing.
- Backing vocals: 4 - 8 audio tracks in L / R pairs, colour-coded, under a VOCAL / VC-DEMO guide.

## Part edges
- HIT on the downbeat, CRASH from the downbeat for about 2 bars, FILL 1 - 3 in the last bar before it, a reversed FX swell into it.
  The pad and chords start exactly on the edge; the bass may start a 16th early.

## Mix habits visible
- Faders pulled well down (-8 .. -25 dB) with the master at 0. An EQ, a compressor, a room reverb, a tape delay, a transient shaper and
  a vocal compressor are one click away on the toolbar; a console-style channel strip rack on the vocal; a high-pass around 100 Hz
  seen on a guitar.

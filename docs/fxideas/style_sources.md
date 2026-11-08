# Auto FX styles: where their numbers come from (2026-11-08)

The user asked (20:15) for better Random presets, learned from other sources as well, and (20:20) for the FX of his
24 "VOICE FX" works to be taken over exactly. Each style is a table in `maxdsp/src/AutoFx.cpp` (`table()`): how often
each FX kind is used, the shares of its note values, and how the FX sound (repeats, return filter, reverb, slap).

## Reference: the 24 measured works (`voice_fx_findings.json`)

| Measured in the works | Reference style |
|---|---|
| Delay note values: 1 beat 68, 2 beats 48, 1/8 24, 1 bar 23, 3 beats 14, 1.5 beats 7, dotted 1/8 6 | The same weights. A value whose first echo would land in the next line is swapped for one that fits, with the same weights. |
| Echoes per throw: 1: 215, 2: 42, 3: 12, 4: 4, 5: 2 | Drawn from the same shares. |
| 8.8 delay throws a minute (median; range 1 to 13.6), 43 stutters, 17 reverb tails | 11.3 FX a minute held by a rate bucket: delay 8.8, stutter 1.8, reverb 0.7. Density 70 % gives this rate. |
| First echo about −7 dB at its own moment; −2.5 dB a repeat | Level −7 dB, −2.5 dB a repeat. |
| Echo tone relative to 1 kHz: −1.2 dB at 250 Hz, −2.7 at 4 kHz, −6.5 at 8 kHz | HP 190 Hz / LP 5.6 kHz (computed: −1.5, −1.0, −7.1). |
| Echo pan within 1.2 dB; no hard panning | Centred; no ping-pong, no auto-pan. |
| Reverb T60 1.8 s | 1.8 s. |
| Track names DUBLER, PITCH −24, PITCH 12 DUB | Doublers and octave layers under the voice. |
| Reverse swells rare and unconfirmed | Swell weight 0.1. |

Measured on the user's 5 test vocals (10 seeds each, 143.5 minutes with the voice; breaks over 4 s left out), using
`scratchpad/refstat`:

- **Rate:** 7.2 delay throws, 0.9 stutters and 1.0 reverb throws a minute.
- **Echoes per throw:** 1: 81 %, 2: 13 %, 3: 4 %, 4+: 1 %. The works: 78 / 15 / 4 / 2.
- **Note values:** 1/4 42 %, 1/8 32 %, 1/2 13 %, 1 bar 5 %, 1/8. 5 %, 1/2. 2 %, 1/4. 1 %. The works: 36 / 13 / 25 / 12 / 3 / 7 / 4.

These vocals have shorter gaps between lines than the works had: the median gap is 0.23 to 0.36 s in four of them.
Long note values therefore fit less often, and are replaced by shorter ones.

## The genre styles (mixing guides)

- [Delay Settings Guide by genre](https://delay-calculator.pages.dev/delay-settings): the dotted 1/8 is the main
  vocal delay in pop, hip-hop/trap, R&B and house.
  - Repeats: pop lead 1-2, pop chorus 2-3 (1/4 stereo), R&B lead 2-3, house 2-3.
  - R&B doubles use a 30-60 ms slapback.
- [Music Guy Mixing: delay throw](https://www.musicguymixing.com/delay-throw/): throw the last word of a line into a 1/4
  (verse) or 1/2 (chorus) delay.
  - The send is around −8 dB and the feedback a little above 50 %.
  - The return is filtered (example: below 550 Hz and above about 2 kHz cut).
  - "Less is more".
- [Rysup: trap vocals](https://rysupaudio.com/blogs/news/how-to-mix-trap-vocals): trap delays are 1/4 or 1/8.
  - Repeats: 2-3 at most, at 20-30 % feedback.
  - Return: high-pass 400 Hz, low-pass 8 kHz.
  - Reverb: decay 0.6-1.2 s, pre-delay 15-30 ms.
  - Ad-libs: 6-10 dB under the lead, sometimes doubled a minor third up.
- [iZotope: creative vocal production in hip-hop](https://www.izotope.com/en/learn/tips-for-creative-vocal-production-in-hip-hop-and-more.html):
  - Octave-down layers (−12 / −24).
  - Formant-shifted word repeats.
  - FX at the ends of lines and at section changes.
- [iZotope: 10 delay mistakes](https://www.izotope.com/en/learn/10-common-delay-mistakes-mixing-engineers-make):
  - Don't put delay on everything.
  - No triplets on straight songs.
  - A little stereo delay helps a ballad.
- [Sage Audio: vocal delay tips](https://www.sageaudio.com/articles/top-11-vocal-delay-tips): ducking at the start of
  each phrase; a 1/16 + dotted 1/16 stereo delay.
- [Attack Magazine: reverse delay swell](https://www.attackmagazine.com/technique/tutorials/essential-transition-fx-technique-masterclass/4/):
  the swell ends on the beat where the vocal comes in (1/16 delay, 48 % feedback, reversed).

| Style | Delay (main values) | Repeats | Return | Reverb | Other |
|---|---|---|---|---|---|
| Pop | 1/8. > 1/4 > 1/2, no 1/8 | 1-2 | HP 250, LP 9k | 1.8 s, 30 ms | harmonies, word echoes |
| Trap | 1/4, 1/8, 1/8. (no 1/2) | 2-3 | HP 400, LP 8k | 1.0 s, 20 ms | octave down, pitch down, stutters, telephone, fills |
| R&B | 1/8. > 1/4 > 1/2 | 2-3 | HP 200, LP 7.5k | 2.0 s, 40 ms | 40 ms slap doubles, harmonies, beds |
| Dance | 1/8. most, then 1/4, 1/2, 1/8 | 2-3 | HP 300, LP 9k | 1.6 s, 25 ms | stutters, gates, reverse swells |
| Classic (ballad) | 1/4, 1/2, 1 bar | 3-4 | HP 150, LP 7k | 2.4 s, 50 ms | no stutter or gate |

Auto chooses a style by the tempo at each line: under 85 BPM Classic, 85-105 R&B, 105-128 Pop, 128 and up Energetic.

## Rules every style shares (Random made musical)

- **A longer gap is more likely to get an FX.** The chance runs from 0.6× to 1.4×, rising with the gap's length in beats.
- **Lines come in blocks of four.**
  - The 4th line is a block's end: it is 1.3× more likely to get an FX, and the FX is a bigger one.
  - The same line of the next block gets the same FX 60 % of the time, as a mix repeats its throws.
- **A colour (any FX but the delay) is not used on two lines in a row.**
- **Under the voice, one kind holds a block of four lines** 70 % of the time.

Tests: `maxdsp/tests/test_autofx.cpp` (the genre styles keep to the table; the same line of the next block gets the
same FX more than 45 % of the time; Reference makes 8 to 12.5 FX a minute with centred echoes).

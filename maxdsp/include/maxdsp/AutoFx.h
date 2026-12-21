#pragma once
// Auto FX: the vocal throws of a finished song, made for a vocal take (standard C++ only, offline).
//
// What it does comes from 24 finished "VOICE FX" works measured on 2026-11-08 (docs/fxideas/voice_fx_findings.json):
// the last syllable of a phrase is thrown into a tempo-synced delay so the echoes fill the gap before the next phrase
// (1 beat most often, then 2 beats, 1/8; first echo about 7 dB under the syllable, 2.5 dB less each repeat, centred),
// stutters of one syllable at 1/8, 1/16 or 1/8 triplets (flat or rising into the next phrase), a stereo reverb of
// about 1.8 s; and, the user's additions, pitch echoes (an octave up / down), a whole word repeated with a filter
// closing in, ping-pong and an auto-pan - every time taken from the song's tempo.
//
// findPhrases: the sung phrases of a mono vocal, and in each the start of its last syllable and of its last word.
// generate: one event per chosen phrase end - a short stereo buffer and where it starts - that the DAW puts on an FX
// track as an ordinary clip (so each one can be moved, deleted or copied). From the start of the next phrase on, a
// throw goes on 10 dB lower, under the voice (a ducked FX return).
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace maxdsp::autofx
{
    struct Phrase
    {
        double start = 0, end = 0;          // seconds
        double lastSyllable = 0;             // where its last syllable starts
        double lastWord = 0;                 // where its last word starts
        std::vector<double> words;           // where each word starts (the first is `start`; level dips of 6 dB)
    };

    // the vocal: mono, any rate. Phrases are louder than (voice level - 18 dB), gaps under 0.12 s are bridged.
    std::vector<Phrase> findPhrases (const float* mono, size_t n, double sampleRate);

    // the first seven go at a phrase's end, into the gap; the rest go under the voice while it sings (user, 2026-11-08:
    // "FX that go on behind the voice before it ends")
    // (17:39, the user's yes to the ideas) a reverse swell into a phrase's start, and a fill in a long gap (an ad-lib
    // echo of a word, 2 bars and more of silence)
    enum Kind { delayThrow, pingPong, pitchEcho, wordRepeat, stutter, reverbThrow, autoPan,
                wordEcho, octaveDouble, whisperDouble, bed, gateChop, harmony,
                reverseSwell, gapFill,
                // (2026-11-10, the user: "ducking effects - beat pumping, a ducked swell / wash") the ducking FX
                duckedWash, beatPump, numKinds };
    constexpr int firstUnderVoice = wordEcho;
    inline bool underVoice (int k) { return (k >= firstUnderVoice && k <= harmony) || k == beatPump; }
    // where it goes: 0 a phrase's end, 1 under the voice, 2 into a phrase's start, 3 a long gap's middle; the ducking
    // FX have their own (4 the wash over a phrase's end and gap, 5 the pumping bed) so they lie on top of the others
    inline int slotOf (int k) { return k == duckedWash ? 4 : k == beatPump ? 5 : k < firstUnderVoice ? 0 : k <= harmony ? 1 : k == reverseSwell ? 2 : 3; }
    const char* kindName (Kind k);

    // the style (user, 2026-11-08 17:21: "so a slow track does not get the FX of an upbeat song"): it weights the kinds
    // and picks each FX's tempo choice itself. energetic: stutters, gates, 1/8 and 1/16, ping-pong, pitch up;
    // classic: 1/4 and 1/2 delays, long reverbs, beds, harmonies, no stutter or gate; autoByTempo: classic under
    // 95 BPM, energetic from there; manual: every kind as switched on, the tempo choice as set
    // (20:15, the user: "make the Random presets better, learn from another source too") the genre styles from mixing
    // guides (docs/fxideas/style_sources.md): pop - the dotted 1/8 lead delay, 1-2 repeats; trap - 1/4 or 1/8, 2-3
    // repeats, returns 400 Hz - 8 kHz, short reverbs, octave-down layers, ad-lib fills; R&B - dotted 1/8 with 2-3
    // repeats, 30-60 ms slap doubles, harmonies; dance - dotted 1/8, stutters, gates, reverse swells into phrases.
    // Auto chooses by the tempo: under 85 BPM classic (a ballad), 85-105 R&B, 105-128 pop, from 128 energetic.
    // reference (20:20, the user: "the FX in the videos I sent are made very well - take them over perfectly"): the 24
    // measured works 1 : 1 - the delay's note values in their measured shares (1 beat 68, 2 beats 48, 1/8 24, 1 bar
    // 23, 3 beats 14, 1.5 beats 7, dotted 1/8 6), the number of repeats as measured (1: 78 %, 2: 15 %, 3+: 7 %),
    // 8.8 throws a minute, the echo centred, its tone (-1.2 dB at 250 Hz, -6.5 dB at 8 kHz), stutters at 1/8, 1/16,
    // 1/8T, reverb tails of 1.8 s, doublers and octave layers (the works' track names), no ping-pong or auto-pan
    // (no hard panning was found), reverse swells rare.
    enum class Style { autoByTempo, energetic, classic, manual, pop, trap, rnb, dance, reference, numStyles };
    const char* styleName (Style s);

    struct Settings
    {
        Style style = Style::autoByTempo;
        bool on[numKinds] = { true, true, true, true, true, true, true,  true, true, true, true, true, true,  true, true,  true, true };
        int choice[numKinds] = { 0, 0, 0, 0, 1, 0, 1,  0, 0, 0, 0, 0, 0,  1, 0,  1, 0 };   // the tempo choice of each (see choices())
        int wordFilter = 0;                 // 0 high-pass closing in, 1 band-pass narrowing, 2 telephone
        double density = 0.7;               // the share of the phrase ends that get one
        double levelDb = -7.0;              // the first echo / copy against the syllable
        int variety = 3;                    // how many kinds are mixed (the enabled ones, a seeded choice of them)
        double underDensity = 0.5;          // the share of the phrases that get one FX under the voice
        double underLevelDb = -14.0;        // its level against the voice
        int underVariety = 2;               // how many under-voice kinds are mixed
        double startDensity = 0.3;          // the share of the phrases (with a beat of silence before) that get a reverse swell
        double fillDensity = 0.7;           // the share of the long gaps (2 bars and more) that get a fill
        double washDensity = 0.35;          // the share of the phrase ends (a bar of gap and more) that get a ducked wash
        double pumpDensity = 0.35;          // the share of the phrases that get a pumping bed (the chorus more)
        double pumpDepthDb = -10.0;         // how far the pump dips on each beat
        bool duck = true;                   // an echo 10 dB lower from the next phrase on (off: a live ducking compressor does it)
        int keyTonic = -1;                  // the song's key (0 = C .. 11 = B; -1: found in the vocal) - harmonies stay in it
        bool keyMinor = false;
        int onlyPhrase = -1;                // >= 0: only this phrase (one place made again)
        uint32_t seed = 42;
        double minGapBeats = 0.5;           // a phrase end needs this much silence after it
        double minBeforeBeats = 1.0;        // a reverse swell needs this much silence before its phrase (a recipe: 0 -
                                            // it is cut to the silence there, 0.25 s at the least)
    };
    // the tempo choices of a kind, as shown (and their length in beats)
    std::vector<std::pair<std::string, double>> choices (Kind k, int beatsPerBar = 4);

    struct Event
    {
        Kind kind = delayThrow;
        double start = 0;                   // seconds, on the vocal's time line
        std::vector<float> left, right;     // at the vocal's rate
        std::string label;                  // e.g. "DELAY 1/4"
        int phrase = 0;
        int slot() const { return slotOf (kind); }
    };

    // a key from the vocal itself: its sung pitches (autocorrelation, 20 ms frames) against the major and minor key
    // profiles (Krumhansl-Kessler); tonic -1 when nothing is sung
    struct Key { int tonic = -1; bool minor = false; };
    Key estimateKey (const float* mono, size_t n, double sampleRate);
    // the median sung pitch of a stretch (Hz, 0 when unvoiced)
    double noteHz (const float* mono, size_t n, double sampleRate);
    // semitones up from a note of `hz` by `steps` steps of the key's scale (2 = a third, 4 = a fifth, 7 = an octave)
    int diatonicShift (double hz, int steps, Key key);
    // the locked FX kept, the rest from `fresh` where no locked FX holds the same place (phrase and slot)
    std::vector<Event> mergeLocked (const std::vector<Event>& locked, std::vector<Event> fresh);

    // the song's tempo map, on the vocal's time line: seconds -> beats and back (beat 0 = a bar line); sectionEnd:
    // true when a phrase end closes a song section (a bigger throw goes there)
    struct TempoMap
    {
        std::function<double (double)> toBeats, toSeconds;
        int beatsPerBar = 4;
        static TempoMap constant (double bpm, double firstBeatSeconds = 0.0, int beatsPerBar = 4);
    };
    // autoByTempo resolved (by the tempo in the middle of the vocal, `length` seconds long)
    Style resolveStyle (Style s, const TempoMap& tempo, double length);
    Style styleForTempo (double bpm);

    // a pitch shift that keeps the length (for doubles and harmonies that stay on the words)
    std::vector<float> shiftKeepLength (const std::vector<float>& x, double semitones, double sampleRate);

    std::vector<Event> generate (const float* mono, size_t n, double sampleRate, const std::vector<Phrase>& phrases,
                                 const TempoMap& tempo, const Settings& s, const std::function<bool (double)>& sectionEnd = {},
                                 const std::function<double (double)>& sectionDensity = {});
    // sectionDensity: how many FX the song's part at a time gets against the rest (the chorus more, a verse fewer -
    // sectionWeight gives it from a section's name)
    double sectionWeight (const std::string& sectionName);

    // ---- marks and recipes (user, 2026-12-22: "my chosen effects at my chosen places, several at one place";
    // design/autofx_marks_mock.png). A mark is a phrase picked by hand; a recipe is a stack of effects, each with its
    // tempo choice and level. Where each one sits comes from its kind: before the phrase (reverse swell), over its
    // words (the under-voice kinds, the pump), after it (the throws, the wash, the fill).
    enum class Place { before, over, after };
    inline Place placeOf (Kind k) { const int s = slotOf (k); return s == 2 ? Place::before : (s == 1 || s == 5) ? Place::over : Place::after; }
    struct RecipeItem
    {
        Kind kind = delayThrow;
        int choice = 0;                     // index into choices (kind)
        double levelDb = -7.0;              // against the voice
    };
    struct Recipe
    {
        std::string name;
        std::vector<RecipeItem> items;
    };
    struct RecipeResult
    {
        std::vector<Event> events;          // one per item that fits (all at `phrase`)
        std::vector<std::string> notes;     // the items that do not fit there, and why (shown to the user)
    };
    // the recipe's effects at one phrase - the same sound as the automatic ones (the same makers), but every item
    // placed for sure when there is room; `base` gives the key, the duck and the seed. atEnd: the mark is the phrase's
    // end, so a "before" effect (the reverse swell) leads into the NEXT phrase (out of the mark's gap); a mark on the
    // phrase's start: into this one
    RecipeResult applyRecipe (const float* mono, size_t n, double sampleRate, const std::vector<Phrase>& phrases,
                              const TempoMap& tempo, int phrase, const Recipe& recipe, const Settings& base = {}, bool atEnd = false);
    // the built-in recipes (the four of the design)
    std::vector<Recipe> defaultRecipes();
}

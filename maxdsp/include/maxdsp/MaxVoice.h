#pragma once
// Max Voice (324): our vocal chain plug-in. Stage 3 (2026-11-16, docs/maxvoice/better.md): not a copy of the reference -
// better than it on measured criteria (user 2026-11-16 23:16). Everything is learnt from the whole take (learnTake):
//   input trim -> level to -21.2 LUFS (learnt) -> low cut (learnt from the sung pitch, VoiceEq) -> tone match (9 octave
//   bells towards the target, VoiceToneMatch) -> resonances (VoiceResonances) -> compressor (fitted on the reference's
//   Compress module, voicelearn::compress) -> air shelf -> de-esser (VoiceDeEsser) -> output to -18 LUFS (learnt)
//   -> output trim.
// All minimum phase: no latency (the reference: 218 ms). Intensity follows the reference's measured macro table.
// Standard C++ only; process() does not allocate.
#include "maxdsp/CompModel.h"
#include "maxdsp/FirConvolver.h"
#include "maxdsp/VoiceLearn.h"
#include "maxdsp/VoiceTame.h"
#include "maxdsp/VoiceColor.h"
#include "maxdsp/VoiceSpace.h"
#include "maxdsp/VoiceTune.h"
#include <string>
#include <limits>
#include <algorithm>
#include <cmath>
#include <atomic>
#include <complex>
#include <vector>

namespace maxdsp
{
    // Match EQ (324): listens to the voice (learn), compares its long-term spectrum with the measured target the reference
    // aims at, and sets three bands (low shelf, bell, high shelf) towards it; Match Amount scales the gains.
    // Band rule (ours, fitted on the reference's renders of 5 vocals): gain = scale * mean (target - voice) over +-1/2 octave
    // around the band; bell at the strongest excess of the voice over the target in 250 .. 1600 Hz; shelves at 300 Hz
    // and 9.4 kHz (where the reference's learnt shelves sit). Learning may run on the audio thread (no allocation).
    class VoiceMatchEq
    {
    public:
        struct Band { double hz = 0, db = 0, q = 0.707; };
        void prepare (double sampleRate);
        void reset();
        // what is being learnt: the voice to treat, or a reference vocal (an isolated / acapella vocal of a finished
        // song: the target becomes its spectrum instead of the measured one)
        enum class Learn { voice, reference };
        void learnStart (Learn what = Learn::voice, double sourceRate = 0);   // sourceRate: of what is fed (0: the prepared rate)
        void learnFeed (const float* mono, int n);
        bool learnStop();                       // false: too little voice heard (nothing changes)
        void clearReference();                  // back to the measured target
        void setAmount (double pct);            // Match Amount 0..100
        void process (float* const* ch, int nc, int n);
        Band band (int i) const { return bands[i]; }   // learnt (at 100 %), for the display
        bool learnt() const { return hasLearnt; }
        bool hasReference() const { return hasRef; }
        // the spectra on the target grid (dB re 1 kHz, kGridN points kGridLo .. kGridHi), kept with the project
        static constexpr int kGridN = 120; static constexpr double kGridLo = 60.0, kGridHi = 16000.0;
        static double gridHz (int i);
        const std::vector<float>& voiceDb() const { return ltasDb; }
        const std::vector<float>& referenceDb() const { return refDb; }
        std::vector<float> targetDb() const;   // the measured target, or the reference's spectrum
        void clearVoice() { hasLearnt = false; }                    // nothing learnt: the match does nothing
        void setVoiceSpectrum (const std::vector<float>& db);       // restore (message thread)
        void setReferenceSpectrum (const std::vector<float>& db);
        // the 100 % curve in dB at hz (display)
        double curveDb (double hz) const;
    private:
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
                    double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; } };
        void design(); void computeBands(); std::vector<float> spectrumNow() const;
        double sr = 48000.0, amount = 70.0, learnRate = 48000.0;
        Band bands[3]; bool hasLearnt = false, hasRef = false; Learn mode = Learn::voice;
        Bq live[3], pending[3]; std::atomic<bool> fresh { false };
        // learning
        static constexpr int N = 4096;
        std::vector<float> fifo, win; std::vector<std::complex<double>> buf; std::vector<double> pow; int fill = 0, frames = 0;
        std::vector<float> ltasDb, refDb;
    };

    class MaxVoice
    {
    public:
        // the reference's Intensity macro, measured (Lab run 2): knob values the macro sets at 0, 25, 50, 100, 150 %
        struct Macro { double compress, drive, air, width, delay, reverb, match; };
        static Macro macroAt (double intensityPct);

        // the stage-1 dynamics fit (Lab run 1, kept for the fit tools)
        static CompModel::Params fittedDynamics();

        // what is learnt from a whole take (kept with the project as text)
        struct Learnt
        {
            bool valid = false;
            double trimDb = 0, lowCutHz = 120, deessNormalDb = -6, outGainDb = 0;
            double peakDb = 0;          // the peak stage's ceiling (dBFS, before the output gain); 0 = off
            double mudHz = 0, mudNormDb = 0;   // the mud band: where the boom sits (0 = none) and the voice's normal balance
            std::array<VoiceResonances::Cut, VoiceResonances::kMax> cuts {}; int numCuts = 0;
            std::string toText() const;
            static Learnt fromText (const std::string& s);
        };
        // learn everything from a take (mono, any rate; pitchP10Hz: the 10th percentile of its sung pitch, 0 = unknown;
        // referenceDb: a loaded reference vocal's spectrum or empty). Runs on any thread and does not touch a playing
        // instance: the voice spectrum (VoiceMatchEq grid) comes back in voiceDbOut.
        static double kEchoAutoDb, kReverbAutoDb;   // SPACE's levels at Intensity 50 %
        static double kOutLufs;            // the loudness every voice is brought to
        static double kPeakOverLoudness;   // the peak stage's ceiling over the voice's loudness (dB; tools may change it)
        static Learnt learnTake (const float* mono, int n, double rate, double pitchP10Hz, double intensityPct,
                                 const std::vector<float>& referenceDb, std::vector<float>& voiceDbOut);

        void prepare (double sampleRate, int maxBlock);
        void reset();
        void setIntensity (double pct);            // 0..150
        void setInputDb (double db)  { inDb = db; }
        void setOutputDb (double db) { outDb = db; }
        void setToneOn (bool on)     { toneOn = on; }
        void setDynamicsOn (bool on) { dynOn = on; }
        void setLearnt (const Learnt& l);
        // Tame's resonance mode: the learnt cuts all the time, the learnt bands only while they stand out (both no
        // latency), or the spectral mode (every frequency, every moment; latency = its frame)
        enum class TameMode { staticEq = 0, dynamicEq = 1, spectral = 2 };
        void setTameMode (TameMode m) { tameMode = m; res.setDynamic (m == TameMode::dynamicEq); setIntensity (intensity); }
        TameMode getTameMode() const { return tameMode; }
        const Learnt& learnt() const { return learntNow; }
        // the tone match follows the Match EQ's learnt voice / target spectra: call after they change
        void updateTone();
        double toneCurveDb (double hz) const { return toneOn ? tone.curveDb (hz) + eqCurve (hz) : 0.0; }
        const VoiceToneMatch& toneMatch() const { return tone; }
        // Listen (the voice as it plays): the Match EQ's spectrum only
        void learnStart (VoiceMatchEq::Learn what = VoiceMatchEq::Learn::voice) { match.learnStart (what); learning = true; }
        bool learnStop()  { learning = false; const bool ok = match.learnStop(); updateTone(); return ok; }   // single-threaded use
        void stopFeeding() { learning = false; }
        bool finishLearning() { const bool ok = match.learnStop(); updateTone(); return ok; }
        void setMatchAmount (double pct) { matchUser = pct; match.setAmount (pct); tone.setAmount (pct / 70.0 * 100.0); }
        void setMatchAuto() { matchUser = -1; }                    // (2026-12-26, plugins-7) follows Intensity again (from the next setIntensity)
        // (2026-12-26, plugins-20) COLOR, AIR's width / doubler and SPACE work by themselves; false: the sound of projects saved
        // before (silent while TONE and DYNAMICS are both off)
        void setCardsAlone (bool on) { cardsAlone = on; }
        // (2026-12-26, app6-3) a card switched on or off crossfades with its input over 20 ms; false: at once, as before
        void setSoftSwitches (bool on) { softSw = on; }
        // (2026-12-26, app6-2) the dry part of a Mix gets the phase of the chain's crossovers, as all-passes: TONE's low cut (its phase
        // is the all-pass at the same corner) and TAME's de-esser split. No delay of its own. Call it once per block, before or after process()
        void alignDry (float* const* ch, int numChannels, int numSamples);
        void setDeltaAllowed (bool on) { deltaAllowed = on; }      // (plugins-9) TAME's listen is for the ear, never in a render
        VoiceMatchEq& matchEq() { return match; }
        bool isLearning() const { return learning; }
        void setDynamics (const CompModel::Params& p) { custom = p; useCustom = true; setIntensity (intensity); }
        void process (float* const* ch, int numChannels, int numSamples);
        int latency() const { return (tameMode == TameMode::spectral ? spec.latency() : 0) + (tuneOn ? tune.latency() : 0); }
        std::atomic<float> grDb { 0.0f };
        float deessDb() const { return des.reductionDb(); }   // the de-esser's reduction now (display)
        float mudDb() const { return mud.reductionDb(); }      // the mud band's cut now (display)
        // AIR (design/324_mod_air.png): the shine shelf (dB; NaN = follows Intensity) at its frequency, the width (side
        // level, %), the doubler (%: a mono-safe doubled voice - it goes to the side only, so it cancels in mono), the
        // doubler's spread (ms) and mono below (Hz: the side is high-passed there)
        void setAir (double db, double hz) { airUser = db; airHz = hz; setIntensity (intensity); }
        void setWidth (double widthPct, double doublerPct, double spreadMs, double monoBelowHz)
        { widthPct_ = widthPct; doublerPct_ = doublerPct; spreadMs_ = spreadMs; monoHz_ = monoBelowHz; designSide(); }
        double airNowDb() const { return airDb; }
        // COLOR (design/324_mod_color.png, VoiceColor): drive NaN = follows Intensity (the reference's measured macro)
        void setColor (VoiceColor::Mode m, double drivePct, double mixPct, double evenOdd, double tonePct, double focusHz,
                       double warmthDb, double outputDb)
        { colorDrive = drivePct; color.setMode (m); color.setMix (mixPct); color.setEvenOdd (evenOdd); color.setTone (tonePct);
          color.setFocus (focusHz); color.setWarmth (warmthDb); color.setOutput (outputDb); setIntensity (intensity); }
        void setColorOn (bool on) { colorOn = on; }
        // ---- the module pages' knobs (design/324_mod_*.png). NaN = automatic (follows Intensity / what was learnt) ----
        void setTameOn (bool on) { tameOn = on; }
        // TUNE (design/324_mod_tune.png, VoiceTune): first in the chain; its latency counts only while it is on
        void setTune (bool on, unsigned scaleMask, double speedMs, double humanizePct, double amountPct, bool vibrato, bool formant)
        { tuneOn = on; tune.setScale (scaleMask); tune.setSpeed (speedMs); tune.setHumanize (humanizePct); tune.setAmount (amountPct);
          tune.setVibrato (vibrato); tune.setFormant (formant); }
        bool tuneIsOn() const { return tuneOn; }
        const VoiceTune& tuneStage() const { return tune; }
        void setAirOn (bool on)  { airOn = on; }
        // TAME: smooth (resonances, %), de-ess (%), sensitivity (%: how little a resonance must stand out before it is
        // cut; 75 % = 1.5 dB), range (the deepest cut, dB), speed (0 fast 40 ms, 1 medium 80 ms, 2 slow 200 ms release),
        // harsh (dB: 2 - 5 kHz acted on earlier and deeper), focus (where "s" starts, Hz), wide de-ess, delta (hear what
        // Tame takes away)
        void setTameUser (double smoothPct, double deessPct, double sensPct, double rangeDb, int speed, double harshDb,
                          double focusHz, bool wideDeess, bool delta);
        // DYNAMICS: style (0 fast / FET-like, 1 opto - the fitted default, 2 parallel), amount (%), mix (%), threshold
        // (dB), ratio (:1), attack / release (ms), makeup (dB, added)
        void setDynUser (int style, double amountPct, double mixPct, double thrDb, double ratio, double attackMs,
                         double releaseMs, double makeupDb);
        // TONE: low cut (Hz), the mud band's deepest cut (dB, <= 0), body (+-dB at 220 Hz), presence (+-dB at 3.5 kHz),
        // the match's smoothness (100 = exact)
        void setToneUser (double lowCutHz, double mudDb, double bodyDb, double presenceDb, double smoothPct);
        // what the knobs are now (the automatic ones resolved), for the pages
        struct Shown { double smooth, deess, compress, mix, thr, ratio, attack, release, lowCut, mud; };
        Shown shown() const { return now; }
        bool deltaListen() const { return delta; }
        // SPACE (design/324_mod_space.png, VoiceSpace): echo / reverb levels NaN = follow Intensity (the reference's
        // measured macro: Delay / Reverb Mix 5 at 50 % -> kEchoAutoDb / kReverbAutoDb)
        void setSpace (VoiceSpace::Note note, bool sync, double feedbackPct, double echoDb, VoiceSpace::Room room,
                       double decaySec, double preDelayMs, double reverbDb, double duckPct)
        { spNote = note; spSync = sync; spFb = feedbackPct; spEcho = echoDb; spRoom = room; spDecay = decaySec; spPre = preDelayMs;
          spRev = reverbDb; space.setDuck (duckPct); setIntensity (intensity); }
        void setTempo (double bpm) { space.setTempo (bpm); }
        void setEchoFilter (double lowHz, double highHz) { space.setEchoFilter (lowHz, highHz); }
        void setReverbFilter (double lowHz, double highHz) { space.setReverbFilter (lowHz, highHz); }
        void setSpaceOn (bool on) { spaceOn = on; }
        double echoNowDb() const { return spEchoNow; }
        double reverbNowDb() const { return spRevNow; }
        const VoiceSpace& spaceStage() const { return space; }
        const VoiceColor& colorStage() const { return color; }
        double airCurveDb (double hz) const;
        // what Tame cuts now at hz (the learnt bands + the spectral cut), dB <= 0 (display)
        double tameCutDb (double hz) const
        {
            double d = (tameOn ? res.curveDb (hz) : 0.0) + (toneOn ? mud.curveDb (hz) : 0.0);      // (2026-12-26, dsp-27: each by the switch it runs under)
            if (tameMode == TameMode::spectral)
            {
                const double pos = std::log (std::max (hz, 30.0) / 30.0) / std::log (20000.0 / 30.0) * VoiceSpectralTame::kDisp - 0.5;
                const int b = std::clamp ((int) std::floor (pos), 0, VoiceSpectralTame::kDisp - 1), b2 = std::min (b + 1, VoiceSpectralTame::kDisp - 1);
                const double f = std::clamp (pos - b, 0.0, 1.0);
                d += spec.cutNow (b) * (1.0 - f) + spec.cutNow (b2) * f;
            }
            return d;
        }

    private:
        struct Bq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {};
                    double run (double x, int c) { const double y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; } };
        double eqCurve (double hz) const;
        void designAir();
        CompModel::Params custom; bool useCustom = false;
        CompModel comp;
        VoiceEq eq; VoiceToneMatch tone; VoiceResonances res; VoiceSpectralTame spec; VoiceMud mud; VoiceDeEsser des; Bq air;
        VoiceSpace space; VoiceSpace::Note spNote = VoiceSpace::Note::eighthDotted; VoiceSpace::Room spRoom = VoiceSpace::Room::hall;
        bool spSync = true, spaceOn = true; double spFb = 28, spEcho = std::numeric_limits<double>::quiet_NaN(), spDecay = 1.8, spPre = 24,
               spRev = std::numeric_limits<double>::quiet_NaN(), spEchoNow = -22, spRevNow = -26;
        bool tameOn = true, airOn = true, delta = false, tuneOn = false; VoiceTune tune;
        // the cards' crossfades: 0 off .. 1 on, < 0 = not started (the next block takes the switch as it is). A card's two places have two
        enum { fTone, fRes, fDyn, fColor, fShelf, fDeEss, fPeak, fWidth, fSpace, fDryTone, fDryTame, numFades };
        std::array<double, numFades> fades; bool softSw = false; std::vector<float> xf[2];
        bool startsAt (int i) const { return ! softSw || fades[(size_t) i] <= 0.0; }          // nothing of the card is heard now
        template <typename Reset, typename Run> void card (int i, bool on, float* const* ch, int nc, int n, Reset&& clean, Run&& run);
        // what goes into a card's delay lines while it comes on: 0 .. 1 (a sound that begins at once clicks in its echo)
        double rise (int i, int k) const { const double f = fades[(size_t) i]; if (! softSw || f < 0.0 || f >= 1.0) return 1.0; const double x = std::min (1.0, f + (k + 1) / (0.02 * sr)); return x * x * (3.0 - 2.0 * x); }
        Bq dryAp[3];                       // the low cut's two sections, the de-esser's split
        bool cardsAlone = true, deltaAllowed = true, spaceWas = true, dblWas = true, dlWas = true, airWas = true;   // (...Was: the stage ran in the last block)
        float ginS = -1, goutS = -1;      // (the last block's gains: they glide over a block)
        double tSmooth = std::numeric_limits<double>::quiet_NaN(), tDeess = std::numeric_limits<double>::quiet_NaN(), tSens = 75, tRange = 12,
               tHarsh = 0, tFocus = 4500; int tSpeed = 1; bool tWide = false;
        int dStyle = 1; double dAmount = std::numeric_limits<double>::quiet_NaN(), dMix = 100, dThr = std::numeric_limits<double>::quiet_NaN(),
               dRatio = std::numeric_limits<double>::quiet_NaN(), dAtk = std::numeric_limits<double>::quiet_NaN(),
               dRel = std::numeric_limits<double>::quiet_NaN(), dMakeup = 0;
        double uLowCut = std::numeric_limits<double>::quiet_NaN(), uMud = std::numeric_limits<double>::quiet_NaN(), uBody = 0, uPres = 0, uSmooth = 100;
        Bq bodyB, presB; void designUserEq();
        double deessNormalAt (double splitHz) const;   // the learnt normal ratio moved to another split (from the voice spectrum)
        Shown now {};
        std::vector<float> dlyBuf[2]; int dlyPos = 0; std::vector<float> pre[2];   // delta listen: the voice before Tame, delayed
        VoiceColor color; double colorDrive = std::numeric_limits<double>::quiet_NaN(); bool colorOn = true;
        TameMode tameMode = TameMode::staticEq; double tameAmt = 100.0;
        // the peak stage (ours): stereo-linked, soft knee 3 dB, attack ~0.3 ms, release 60 ms - it takes the fast peaks
        // that stand over the voice so it sounds denser, without squeezing its loudness range
        double pkEnv = 0, pkGr = 0;
        // AIR
        void designSide();
        double airUser = std::numeric_limits<double>::quiet_NaN(), airHz = 5000.0;
        double widthPct_ = 100.0, doublerPct_ = 20.0, spreadMs_ = 12.0, monoHz_ = 160.0;
        std::vector<float> dbuf; int dpos = 0; double lfo1 = 0, lfo2 = 0;
        Bq sideHp, dblHp;
        Learnt learntNow;
        VoiceMatchEq match; std::atomic<bool> learning { false }; double matchUser = -1;   // -1: Match Amount follows Intensity
        std::vector<float> mono;
        double sr = 48000.0, inDb = 0.0, outDb = 0.0, intensity = 50.0, airDb = 5.0;
        bool toneOn = true, dynOn = true;
    };
}

// Max Engine part 4 (MIDI into instruments, ours): worked out by hand, no reference engine needed.
#include <catch_amalgamated.hpp>
#include "maxengine/Player.h"
#include "maxengine/Render.h"
#include <cmath>

using namespace maxengine;

namespace
{
    // one instrument track ("sine", -12 dB, release 48 frames) with one MIDI clip
    Project synth (double clipStart, double clipLen, std::vector<MidiNote> notes, double length = 1.0)
    {
        Project p; p.length = length;
        Track t; t.name = "synth";
        t.inserts.push_back ({ "sine", { { "db", -12.0 } } });
        MidiClip m; m.start = clipStart; m.length = clipLen; m.notes = std::move (notes);
        t.midiClips.push_back (std::move (m));
        p.tracks.push_back (std::move (t));
        return p;
    }
    long long firstNonZero (const std::vector<float>& v) { for (size_t i = 0; i < v.size(); ++i) if (v[i] != 0.0f) return (long long) i; return -1; }
    long long lastNonZero (const std::vector<float>& v) { for (size_t i = v.size(); i > 0; --i) if (v[i - 1] != 0.0f) return (long long) i - 1; return -1; }
}

TEST_CASE ("engine MIDI: a note is a sine at its pitch from its start to its end plus the release")
{
    // A4 (69) at 0.1 + 0.05 s, 0.2 s long, full velocity: frames 7200 .. 16800, then 48 frames of release
    auto p = synth (0.1, 0.5, { { 0.05, 0.2, 69, 127, 0 } });
    const auto out = render (p);
    const auto& l = out.ch[0];
    REQUIRE (l.size() == 48000);
    CHECK (firstNonZero (l) == 7201);                     // the sine starts at phase 0: its first sample is 0, the next is not
    CHECK (l[7200] == 0.0f);
    // the release: the last note frame is 16799, the release runs to 16799 + 48
    CHECK (lastNonZero (l) >= 16799); CHECK (lastNonZero (l) <= 16800 + 49);   // off at frame 16800, 48 release steps (the float sum may leave one tiny sample)
    float peak = 0; for (long long i = 8000; i < 16000; ++i) peak = std::max (peak, std::abs (l[(size_t) i]));
    CHECK (peak == Catch::Approx (std::pow (10.0, -12.0 / 20.0)).margin (0.002));
    // 440 Hz: one period is 109.09 frames; in 0.2 s there are 88 periods (counted as rising zero crossings)
    int up = 0; for (long long i = 7202; i < 16800; ++i) if (l[(size_t) i - 1] <= 0.0f && l[(size_t) i] > 0.0f) ++up;
    CHECK (up >= 87); CHECK (up <= 89);
    CHECK (out.ch[1] == out.ch[0]);                       // the same on both sides (pan 0)
}

TEST_CASE ("engine MIDI: velocity sets the level, an octave doubles the frequency, notes add up")
{
    auto soft = render (synth (0, 1, { { 0, 0.5, 69, 64, 0 } }));
    auto loud = render (synth (0, 1, { { 0, 0.5, 69, 127, 0 } }));
    float ps = 0, pl = 0; for (size_t i = 1000; i < 20000; ++i) { ps = std::max (ps, std::abs (soft.ch[0][i])); pl = std::max (pl, std::abs (loud.ch[0][i])); }
    CHECK (ps / pl == Catch::Approx (64.0 / 127.0).margin (0.01));
    auto a = render (synth (0, 1, { { 0, 0.5, 69, 100, 0 } })), b = render (synth (0, 1, { { 0, 0.5, 81, 100, 0 } }));
    auto both = render (synth (0, 1, { { 0, 0.5, 69, 100, 0 }, { 0, 0.5, 81, 100, 0 } }));
    for (size_t i = 0; i < 48000; i += 97) CHECK (both.ch[0][i] == Catch::Approx (a.ch[0][i] + b.ch[0][i]).margin (1.0e-6));
    int upA = 0, upB = 0;
    for (size_t i = 1; i < 24000; ++i) { if (a.ch[0][i - 1] <= 0 && a.ch[0][i] > 0) ++upA; if (b.ch[0][i - 1] <= 0 && b.ch[0][i] > 0) ++upB; }
    CHECK (upB >= 2 * upA - 2); CHECK (upB <= 2 * upA + 2);
}

TEST_CASE ("engine MIDI: a note past its clip is cut at the clip's end, one after it is not played, a muted clip is silent")
{
    // the clip is 0.1 s long from 0.05 s (frames 2400 .. 7200); its note starts 0.05 s into it (frame 4800) and wants 1 s: cut at 7200 + release
    auto cut = render (synth (0.05, 0.1, { { 0.05, 1.0, 69, 127, 0 }, { 0.2, 0.1, 72, 127, 0 } }));
    CHECK (lastNonZero (cut.ch[0]) <= 7200 + 49);
    CHECK (lastNonZero (cut.ch[0]) >= 7199);
    CHECK (firstNonZero (cut.ch[0]) == 4801);
    auto muted = synth (0, 1, { { 0, 0.5, 69, 127, 0 } }); muted.tracks[0].midiClips[0].mute = true;
    CHECK (firstNonZero (render (muted).ch[0]) == -1);
    auto trackMuted = synth (0, 1, { { 0, 0.5, 69, 127, 0 } }); trackMuted.tracks[0].mute = true;
    CHECK (firstNonZero (render (trackMuted).ch[0]) == -1);
}

TEST_CASE ("engine MIDI: the same samples at any block size and thread count; a note-off and the next note-on at one frame")
{
    // two notes back to back on one key: the off and the on at the same frame - the off first, the new note sounds from there
    auto p = synth (0, 1, { { 0.1, 0.1, 69, 100, 0 }, { 0.2, 0.1, 69, 90, 0 }, { 0.15, 0.4, 76, 80, 0 } });
    p.tracks.push_back (p.tracks[0]); p.tracks[1].pan = 0.5;
    const auto reference = render (p);
    for (int threads : { 0, 3 })
        for (int block : { 512, 100, 333, 1 })
        {
            RenderOptions o; o.threads = threads; o.blockSize = block;
            const auto got = render (p, o);
            INFO ("threads " << threads << " block " << block);
            CHECK (got.ch[0] == reference.ch[0]); CHECK (got.ch[1] == reference.ch[1]);
        }
}

TEST_CASE ("engine MIDI: an instrument that reports latency, and latency elsewhere, change no sample")
{
    auto p = synth (0.01, 0.9, { { 0, 0.2, 60, 100, 0 }, { 0.3, 0.2, 64, 100, 0 }, { 0.5, 0.2, 67, 100, 0 } });
    { Track b; b.name = "second"; b.inserts.push_back ({ "sine", { { "db", -18.0 } } }); MidiClip m; m.start = 0; m.length = 1; m.notes = { { 0.15, 0.3, 72, 110, 0 } }; b.midiClips.push_back (m); p.tracks.push_back (b); }
    const auto plain = render (p);
    p.tracks[0].inserts[0].params["latency"] = 700;                                // the instrument itself is late
    p.tracks[1].inserts.push_back ({ "latency", { { "frames", 123.0 } } });         // an effect after the other instrument
    for (int threads : { 0, 3 })
        for (int block : { 512, 100 })
        {
            RenderOptions o; o.threads = threads; o.blockSize = block;
            const auto got = render (p, o);
            INFO ("threads " << threads << " block " << block);
            CHECK (got.ch[0] == plain.ch[0]); CHECK (got.ch[1] == plain.ch[1]);
        }
}

TEST_CASE ("engine MIDI: a seek lets go of a held note; the pan of an instrument track is a balance")
{
    auto p = synth (0, 1, { { 0, 0.9, 69, 127, 0 } });
    p.tracks[0].pan = 1.0;                                // hard right: the left side is turned down to nothing
    Player pl (p, 512);
    std::vector<float> l (512), r (512);
    for (int i = 0; i < 4; ++i) pl.process (l.data(), r.data(), 512);       // the note is held
    float peakL = 0, peakR = 0; for (int i = 0; i < 512; ++i) { peakL = std::max (peakL, std::abs (l[(size_t) i])); peakR = std::max (peakR, std::abs (r[(size_t) i])); }
    CHECK (peakL == 0.0f); CHECK (peakR > 0.1f);
    pl.setPosition (40000);                                // beyond the note: nothing sounds (the held voice was reset)
    pl.process (l.data(), r.data(), 512);
    for (int i = 0; i < 512; ++i) CHECK (r[(size_t) i] == 0.0f);
}

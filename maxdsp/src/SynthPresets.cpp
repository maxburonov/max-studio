#include "maxdsp/SynthPresets.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>

namespace maxdsp::synth
{
std::array<int8_t, kSteps> parseSteps (const char* pat, std::array<float, kSteps>& vel, std::array<bool, kSteps>& tie, int& len)
{
    std::array<int8_t, kSteps> n {}; vel.fill (0.0f); tie.fill (false); len = 0;
    const char* c = pat;
    while (*c && len < kSteps)
    {
        while (*c == ' ') ++c;
        if (!*c) break;
        if (*c == '.') { vel[(size_t) len] = 0; ++c; ++len; continue; }
        if (*c == '-') { if (len > 0) tie[(size_t) len - 1] = true; ++c; ++len; continue; }
        char* e = nullptr; const long v = std::strtol (c, &e, 10);
        if (e == c) { ++c; continue; }
        n[(size_t) len] = (int8_t) v; vel[(size_t) len] = 0.85f; c = e;
        if (*c == '^') { vel[(size_t) len] = 1.0f; ++c; } else if (*c == 'v') { vel[(size_t) len] = 0.6f; ++c; }
        ++len;
    }
    return n;
}

namespace
{
using Pt = Patch;
void slot (Pt& p, int i, Src s, Dst d, float a) { p.matrix[(size_t) i] = { s, d, a }; }

// the four macros, the same everywhere: Bright (cutoff), Motion (wavetable position), Grit (drive), Body (sub)
void macros (Pt& p, float bright = 0.5f, float motion = 0.4f, float grit = 0.4f, float body = 0.4f)
{
    slot (p, 4, Src::Macro1, Dst::Cutoff, bright); slot (p, 5, Src::Macro2, Dst::PosA, motion); slot (p, 6, Src::Macro3, Dst::Drive, grit); slot (p, 7, Src::Macro4, Dst::Sub, body);
    p.macro = { 0.0f, 0.0f, 0.0f, 0.0f };
}

Pt base()
{
    Pt p; p.analog = 0.55f; p.fx.tilt = -0.05f; p.master = 0.7f; p.filter.type = 0; p.filter.key = 0.35f;
    slot (p, 2, Src::Velocity, Dst::Cutoff, 0.18f); slot (p, 3, Src::Aftertouch, Dst::Cutoff, 0.25f);
    macros (p); return p;
}

struct Out { std::vector<Preset>* v; const char* pack; };

void add (Out& o, Pt p, const char* name, const char* cat, const char* tags)
{
    Preset s; s.name = name; s.category = cat; s.pack = o.pack; s.tags = tags;
    { std::string t = tags; const auto sp = t.find (' '); s.type = t.substr (0, sp); if (!s.type.empty()) s.type[0] = (char) std::toupper ((unsigned char) s.type[0]); }
    // the character dots come from the patch itself (dark, bright, active, spiky, wide, dirty)
    auto q = [] (float v) { return (uint8_t) std::clamp ((int) std::lround (v), 0, 4); };
    const float cut = p.filter.cutoff * std::exp2 (p.filter.env * 3.0f);
    s.character[0] = q ((2600.0f - cut) / 550.0f);
    s.character[1] = q ((cut - 2500.0f) / 1500.0f + p.fx.tilt * 2.0f);
    float act = p.arp.on ? 2.5f : 0.0f; for (auto& m : p.matrix) if (m.src == Src::Lfo1 || m.src == Src::Lfo2) act += std::fabs (m.amount) * 5.0f; s.character[2] = q (act);
    s.character[3] = q ((p.amp.d < 0.5f && p.amp.s < 0.35f ? 2.0f : 0.0f) + (p.amp.a < 0.01f ? 1.0f : 0.0f) + p.filter.env * 1.5f);
    s.character[4] = q (std::max (p.a.unison, p.b.unison) * p.a.detune / 12.0f + p.fx.chorus * 2.0f + p.fx.width - 1.0f);
    s.character[5] = q ((p.filter.drive + p.fx.drive) * 3.0f);
    s.patch = p; o.v->push_back (s);
}

// ---------------------------------------------------------------------------------------------------- archetypes
// Pad: slow bloom, wide but not seasick, motion in the wavetable and the filter, a damped hall.
Pt pad (int ta, float pa, int tb, float pb, int uni, float det, float cut, float atk, float rel, float motion, float rev, float chorus)
{
    Pt p = base(); p.a.table = ta; p.a.pos = pa; p.a.unison = uni; p.a.detune = det; p.a.spread = 0.85f; p.a.level = 0.7f;
    p.b.table = tb; p.b.pos = pb; p.b.unison = std::max (2, uni / 2); p.b.detune = det * 0.7f; p.b.oct = 0; p.b.level = 0.55f; p.b.fine = 5.0f;
    p.sub = 0.18f; p.filter.cutoff = cut; p.filter.reso = 0.1f; p.filter.env = 0.1f; p.filter.drive = 0.15f;
    p.amp = { atk, 1.5f, 0.9f, rel }; p.env2 = { atk * 1.2f, 2.5f, 0.55f, rel };
    p.lfo1 = { 1, 0.11f, 1.0f, 1.2f, 0 }; p.lfo2 = { 1, 0.07f, 1.0f, 0.0f, 0 };
    slot (p, 0, Src::Lfo1, Dst::PosA, motion); slot (p, 1, Src::Lfo2, Dst::Cutoff, 0.09f);
    p.fx.chorus = chorus; p.fx.chorusRate = 0.25f; p.fx.chorusDepth = 0.45f; p.fx.reverb = rev; p.fx.reverbSize = 0.72f; p.fx.reverbDamp = 0.62f; p.fx.reverbPre = 0.25f;
    p.fx.width = 1.1f; p.voices = 12; p.filter.cutoff *= 1.4f; p.fx.tilt += 0.08f; p.fx.width = 1.35f; p.sub *= 0.4f; p.fx.lowCut = 130.0f; return p;
}
// Chord stab: fast body, a little bloom from the filter, delay and room behind it.
Pt stab (int ta, float pa, int tb, float pb, float cut, float fenv, float dec, int uni, float det, float chor, float delay, float rev)
{
    Pt p = base(); p.a.table = ta; p.a.pos = pa; p.a.unison = uni; p.a.detune = det; p.a.spread = 0.7f; p.a.level = 0.75f;
    p.b.table = tb; p.b.pos = pb; p.b.unison = 2; p.b.detune = det * 0.5f; p.b.level = 0.5f; p.b.oct = 0; p.b.fine = -4.0f;
    p.sub = 0.08f; p.filter.cutoff = cut; p.filter.reso = 0.16f; p.filter.env = fenv; p.filter.drive = 0.18f;
    p.amp = { 0.003f, dec, 0.22f, 0.28f }; p.env2 = { 0.002f, dec * 0.8f, 0.12f, 0.2f };
    p.lfo1 = { 1, 0.35f, 1.0f, 0.0f, 0 }; slot (p, 0, Src::Lfo1, Dst::PosA, 0.06f);
    p.fx.chorus = chor; p.fx.chorusRate = 0.4f; p.fx.delay = delay; p.fx.delaySync = 3; p.fx.delayFb = 0.38f; p.fx.delayTone = 0.45f;
    p.fx.reverb = rev; p.fx.reverbSize = 0.45f; p.fx.reverbDamp = 0.6f; p.voices = 16; p.punch = 0.35f; p.fx.lowCut = 100.0f; return p;
}
// Bass: mono, round, a clean sub under a filtered saw.
Pt bass (int ta, float pa, float cut, float reso, float fenv, float dec, float sub, float drive, float glide, int mode)
{
    Pt p = base(); p.a.table = ta; p.a.pos = pa; p.a.unison = 2; p.a.detune = 5.0f; p.a.spread = 0.2f; p.a.level = 0.85f; p.b.on = false; p.sub = sub;
    p.filter.cutoff = cut; p.filter.reso = reso; p.filter.env = fenv; p.filter.drive = drive; p.filter.key = 0.5f;
    p.amp = { 0.004f, dec, 0.8f, 0.14f }; p.env2 = { 0.002f, dec * 0.45f, 0.12f, 0.12f };
    p.mode = mode; p.glide = glide; p.voices = 1; p.fx.width = 0.6f; p.fx.reverb = 0.0f; p.fx.tilt = -0.15f; p.analog = 0.4f; p.punch = 0.45f; p.fx.boost = 0.35f; p.fx.boostTune = 0.45f; p.filter.cutoff *= 2.4f; p.filter.env = std::min (1.0f, p.filter.env + 0.12f); p.sub *= 0.3f; p.fx.boost = 0.2f; p.fx.boostTune = 0.7f; p.fx.tilt = 0.1f; p.fx.width = 0.9f; p.a.spread = 0.45f; return p;
}
// Pluck: a short note with a filter that closes, a little space.
Pt pluck (int ta, float pa, float cut, float fenv, float dec, int uni, float det, float delay, float rev)
{
    Pt p = base(); p.a.table = ta; p.a.pos = pa; p.a.unison = uni; p.a.detune = det; p.a.spread = 0.6f; p.a.level = 1.5f;
    p.b.table = 2; p.b.pos = 0.3f; p.b.level = 0.5f; p.b.oct = 1; p.sub = 0.12f;
    p.filter.cutoff = cut; p.filter.reso = 0.14f; p.filter.env = fenv; p.filter.drive = 0.12f;
    p.amp = { 0.002f, dec, 0.0f, 0.35f }; p.env2 = { 0.001f, dec * 0.5f, 0.0f, 0.2f };
    p.fx.delay = delay; p.fx.delaySync = 2; p.fx.delayFb = 0.35f; p.fx.delayTone = 0.5f; p.fx.reverb = rev; p.fx.reverbSize = 0.5f; p.fx.reverbDamp = 0.6f; p.voices = 12; p.punch = 0.4f; p.filter.cutoff *= 1.3f; p.fx.tilt += 0.1f; p.amp.r = 0.55f; p.fx.reverb = std::min (0.6f, p.fx.reverb + 0.12f); p.fx.lowCut = 90.0f; return p;
}
// Lead: mono, legato, a vibrato that arrives late like a player's does.
Pt lead (int ta, float pa, int uni, float det, float cut, float glide, float vib, float delay, float rev)
{
    Pt p = base(); p.a.table = ta; p.a.pos = pa; p.a.unison = uni; p.a.detune = det; p.a.spread = 0.7f; p.a.level = 0.75f;
    p.b.table = 1; p.b.pos = 0.4f; p.b.unison = 2; p.b.detune = 6.0f; p.b.level = 0.4f; p.b.oct = 0; p.sub = 0.12f;
    p.filter.cutoff = cut; p.filter.reso = 0.18f; p.filter.env = 0.25f; p.filter.drive = 0.2f;
    p.amp = { 0.006f, 0.4f, 0.85f, 0.25f }; p.env2 = { 0.004f, 0.5f, 0.45f, 0.25f };
    p.lfo1 = { 1, 5.4f, 1.0f, 0.55f, 0 }; slot (p, 0, Src::Lfo1, Dst::PitchA, vib); slot (p, 1, Src::Lfo1, Dst::PitchB, vib);
    p.mode = 1; p.glide = glide; p.voices = 1; p.fx.chorus = 0.2f; p.fx.delay = delay; p.fx.delaySync = 2; p.fx.reverb = rev; p.fx.reverbSize = 0.45f; p.fx.reverbDamp = 0.6f; p.punch = 0.25f; p.filter.cutoff *= 2.6f; p.filter.type = 1; p.filter.key = 0.6f; p.fx.tilt += 0.4f; p.fx.width = 1.35f; p.a.spread = 0.95f; p.fx.chorus = 0.32f; p.sub *= 0.5f; p.fx.lowCut = 110.0f; return p;
}
// Keys: a soft attack, a body that decays, a little tremolo and chorus.
Pt keys (int ta, float pa, float cut, float dec, float sus, float chor, float trem, float rev)
{
    Pt p = base(); p.a.table = ta; p.a.pos = pa; p.a.unison = 2; p.a.detune = 4.0f; p.a.spread = 0.5f; p.a.level = 0.75f;
    p.b.table = 5; p.b.pos = 0.2f; p.b.level = 0.35f; p.b.oct = 1; p.sub = 0.14f;
    p.filter.cutoff = cut; p.filter.reso = 0.08f; p.filter.env = 0.3f; p.filter.drive = 0.1f;
    p.amp = { 0.004f, dec, sus, 0.4f }; p.env2 = { 0.002f, dec * 0.4f, 0.2f, 0.3f };
    p.lfo2 = { 1, 4.6f, 1.0f, 0.5f, 0 }; slot (p, 0, Src::Lfo2, Dst::Amp, trem);
    p.fx.chorus = chor; p.fx.chorusRate = 0.3f; p.fx.reverb = rev; p.fx.reverbSize = 0.5f; p.fx.reverbDamp = 0.6f; p.voices = 14; p.fx.lowCut = 70.0f; return p;
}
// Brass: the filter opens with the breath of the player; a stab version for the short ones.
Pt brass (float cut, float atk, float fA, float sus, int uni, float det, float chor, float rev)
{
    Pt p = base(); p.a.table = 0; p.a.pos = 0.7f; p.a.unison = uni; p.a.detune = det; p.a.spread = 0.5f; p.a.level = 0.75f;
    p.b.table = 1; p.b.pos = 0.3f; p.b.unison = 2; p.b.detune = 5; p.b.level = 0.45f; p.b.fine = 4; p.sub = 0.1f;
    p.filter.cutoff = cut; p.filter.reso = 0.12f; p.filter.env = 0.35f; p.filter.drive = 0.2f;
    p.amp = { atk, 0.35f, sus, 0.2f }; p.env2 = { fA, 0.4f, 0.5f, 0.2f };
    p.fx.chorus = chor; p.fx.reverb = rev; p.fx.reverbSize = 0.45f; p.fx.reverbDamp = 0.6f; p.voices = 8; p.fx.lowCut = 90.0f; return p;
}
// Strings: a wide ensemble that swells.
Pt strings (float cut, float atk, float rel, float rev)
{
    Pt p = pad (8, 0.35f, 0, 0.5f, 6, 11.0f, cut, atk, rel, 0.05f, rev, 0.55f); p.lfo1 = { 1, 5.0f, 1.0f, 1.5f, 0 };
    slot (p, 0, Src::Lfo1, Dst::PitchA, 0.004f); slot (p, 1, Src::Lfo1, Dst::PitchB, 0.004f); slot (p, 2, Src::Velocity, Dst::Cutoff, 0.12f); p.fx.lowCut = 110.0f; return p;
}
// A flute with real air: pitched breath noise, a chiff that dies in a tenth of a second, a scoop into the note, late vibrato.
Pt flute (float level, float tone, float air, float focus, float chiff, float scoop, float vib, float cut, float rev, float glide, float fall = 0.0f)
{
    Pt p = base(); p.a.on = true; p.a.table = 2; p.a.pos = 0.0f; p.a.level = 0.12f; p.b.on = false; p.sub = 0.0f;
    p.breath.on = true; p.breath.level = level; p.breath.tone = tone; p.breath.air = air; p.breath.focus = focus;
    p.filter.cutoff = cut; p.filter.reso = 0.05f; p.filter.env = 0.0f; p.filter.drive = 0.0f; p.filter.key = 0.6f;
    p.amp = { 0.05f, 0.2f, 0.92f, 0.28f }; p.env2 = { 0.002f, 0.13f, 0.0f, 0.1f };
    p.lfo1 = { 1, 5.1f, 1.0f, 0.7f, 0 }; p.lfo2 = { 4, 7.0f, 1.0f, 0.0f, 0 };
    slot (p, 0, Src::Env2, Dst::Air, chiff); slot (p, 1, Src::Env2, Dst::PitchA, -scoop); slot (p, 2, Src::Lfo1, Dst::PitchA, vib);
    slot (p, 3, Src::ModWheel, Dst::Air, 0.4f); slot (p, 4, Src::Velocity, Dst::Air, 0.2f);
    if (fall > 0.0f) { slot (p, 5, Src::Fall, Dst::PitchA, -fall); p.amp.r = 0.45f; } else slot (p, 5, Src::Lfo2, Dst::Air, 0.05f);   // the shakuhachi's drop at the end of a note
    slot (p, 6, Src::Macro1, Dst::Cutoff, 0.4f); slot (p, 7, Src::Macro2, Dst::Air, 0.4f);
    p.mode = 1; p.glide = glide; p.voices = 1; p.analog = 0.7f;
    p.fx.reverb = rev; p.fx.reverbSize = 0.82f; p.fx.reverbDamp = 0.55f; p.fx.reverbPre = 0.3f; p.fx.delay = 0.14f; p.fx.delaySync = 3; p.fx.delayFb = 0.32f; p.fx.delayTone = 0.35f; p.fx.tilt = -0.1f; return p;
}
// A choir from the vowel table: slow, hall-sized.
Pt choir (float vowel, float vowel2, float cut, float atk, float rev)
{
    Pt p = pad (4, vowel, 4, vowel2, 4, 9.0f, cut, atk, 2.0f, 0.1f, rev, 0.3f); p.sub = 0.05f; p.b.level = 0.5f; p.filter.reso = 0.05f; p.fx.reverbSize = 0.9f;
    p.breath.on = true; p.breath.level = 0.06f; p.breath.air = 0.8f; p.breath.focus = 0.2f; p.breath.tone = 0.0f; p.fx.tilt -= 0.25f; p.fx.lowCut = 110.0f; return p;
}
Pt chop (float vowel, float dec)
{
    Pt p = base(); p.a.table = 4; p.a.pos = vowel; p.a.unison = 3; p.a.detune = 8.0f; p.a.level = 0.85f; p.b.table = 4; p.b.pos = std::min (1.0f, vowel + 0.15f); p.b.level = 0.4f; p.b.oct = 1; p.sub = 0.08f;
    p.filter.cutoff = 5200.0f; p.filter.reso = 0.1f; p.filter.env = 0.2f; p.filter.drive = 0.25f; p.amp = { 0.004f, dec, 0.0f, 0.12f }; p.env2 = { 0.002f, dec, 0.0f, 0.1f };
    p.fx.delay = 0.28f; p.fx.delaySync = 3; p.fx.reverb = 0.28f; p.fx.reverbSize = 0.4f; p.fx.chorus = 0.2f; p.voices = 8; return p;
}
Pt atmos (int ta, float pa, float cut, float noise, float atk, float motion, float rev)
{
    Pt p = pad (ta, pa, 8, 0.8f, 4, 14.0f, cut, atk, 4.0f, motion, rev, 0.4f); p.noise = noise; p.fx.reverbSize = 0.95f; p.filter.reso = 0.2f; slot (p, 1, Src::Lfo2, Dst::Cutoff, 0.22f); p.lfo2.rate = 0.05f; p.fx.tilt -= 0.25f; return p;
}
void seq (Pt& p, const char* pattern, int rate, float gate, float swing = 0.0f, int oct = 1);
// the written melody of the reference flute line (transcribed from the user's session: a 61-beat phrase in A minor, 95.7 bpm)
void templePhrase (Pt& p)
{
    static const float n[][4] = { { 0, 3.33f, 67, .85f }, { 4, 1.33f, 64, .8f }, { 8.33f, 2.33f, 71, .85f }, { 11.67f, 3.33f, 74, .9f }, { 15.67f, .33f, 72, .75f }, { 16.67f, .33f, 69, .75f }, { 17, .33f, 67, .75f },
        { 17.67f, 1.67f, 64, .8f }, { 20, 2, 64, .8f }, { 24, 6, 64, .9f }, { 32, .33f, 74, .8f }, { 32.67f, .33f, 74, .75f }, { 33.67f, .67f, 74, .8f }, { 34.67f, .33f, 74, .75f }, { 35.33f, .33f, 72, .75f },
        { 36, 4, 76, .9f }, { 41, 2.33f, 79, .9f }, { 43.67f, .33f, 77, .75f }, { 44.67f, 1.33f, 74, .8f }, { 46.67f, 1, 76, .8f }, { 48.33f, 3, 74, .85f }, { 52, 1.67f, 67, .8f }, { 56, 5.33f, 69, .9f } };
    auto& ph = p.phrase; ph.on = true; ph.root = 69; ph.loopBeats = 64.0f; ph.gate = 0.97f; ph.count = 0;
    for (auto& e : n) { ph.notes[(size_t) ph.count++] = { e[0], e[1], (int8_t) ((int) e[2] - 69), e[3] }; }
}
// the rhythm of the backing loop (measured: low thump, mid hit, 8th-note hat; 16 steps of 1/16, 95.7 bpm)
// Synthetic drums, built the way the synthesis handbooks describe them (a low sine with a short pitch envelope for the beater; band-passed
// white noise with a short decay for the hats; body + noise for the snare) - the first versions (a saw through a low-pass, low-passed noise) were wrong.
Pt drumBody (int oct, float decay, float pitchAmt, float pitchDecay)
{
    Pt p = base(); p.a.table = 2; p.a.pos = 0.0f; p.a.oct = oct; p.a.unison = 1; p.a.detune = 0.0f; p.a.level = 1.3f; p.a.phase = 0.0f; p.b.on = false; p.sub = 0.0f; p.noise = 0.0f;
    p.filter.on = false; p.amp = { 0.0005f, decay, 0.0f, decay * 0.5f }; p.env2 = { 0.0005f, pitchDecay, 0.0f, pitchDecay };
    p.matrix = {}; slot (p, 0, Src::Env2, Dst::PitchA, pitchAmt); slot (p, 1, Src::Velocity, Dst::PitchA, pitchAmt * 0.25f);
    p.mode = 0; p.voices = 4; p.analog = 0.15f; p.punch = 0.4f; p.fx = FxParams {}; p.fx.width = 0.0f; p.fx.tilt = 0.0f; return p;
}
// a drum tuned in Hz (what the reference one-shots measure) at the key C3; pitchOct = how far above the body the beater starts
Pt drumHz (float hz, float atk, float dec, float pitchOct, float pitchDec)
{
    const float st = 12.0f * std::log2 (hz / 130.8128f); const int oc = (int) std::floor (st / 12.0f);
    Pt p = drumBody (oc, dec, 0.0f, pitchDec); p.a.fine = (st - oc * 12.0f) * 100.0f; p.amp = { atk, dec, 0.0f, dec };
    p.matrix = {}; slot (p, 0, Src::Env2, Dst::PitchA, std::min (1.0f, pitchOct * 0.5f)); if (pitchOct > 2.0f) slot (p, 1, Src::Env2, Dst::PitchA, (pitchOct - 2.0f) * 0.5f);
    slot (p, 2, Src::Velocity, Dst::PitchA, 0.06f); return p;
}
Pt percKick() { Pt p = drumHz (50.0f, 0.02f, 0.2f, 2.5f, 0.085f); p.fx.boost = 0.2f; p.fx.boostTune = 0.4f; return p; }
Pt percTom() { Pt p = drumBody (0, 0.2f, 0.3f, 0.06f); p.fx.reverb = 0.15f; p.fx.reverbSize = 0.4f; p.fx.width = 0.6f; return p; }
Pt percClap (float hz, float dec)
{
    Pt p = base(); p.a.on = false; p.b.on = false; p.sub = 0.0f; p.noise = 2.0f; p.filter.on = true; p.filter.type = 3; p.filter.cutoff = hz; p.filter.reso = 0.3f; p.filter.drive = 0.0f; p.filter.env = 0.0f; p.filter.key = 0.0f;
    p.amp = { 0.001f, dec, 0.0f, dec }; p.matrix = {}; slot (p, 0, Src::Velocity, Dst::Cutoff, 0.08f); p.mode = 0; p.voices = 4; p.analog = 0.1f; p.master = 0.6f;
    p.fx = FxParams {}; p.fx.lowCut = 250.0f; p.fx.width = 1.2f; p.fx.reverb = 0.22f; p.fx.reverbSize = 0.25f; p.fx.reverbDamp = 0.5f; return p;
}
Pt percSnare (float hz = 180.0f, float dec = 0.16f)
{
    Pt p = drumHz (hz, 0.001f, dec, 0.7f, 0.03f); p.a.level = 1.3f; p.noise = 0.9f; p.filter.on = true; p.filter.type = 3; p.filter.cutoff = 2600.0f; p.filter.reso = 0.15f; p.filter.key = 0.0f; p.filter.env = 0.0f; p.filter.drive = 0.0f;
    p.filter2.on = true; p.filter2.routing = 2; p.filter2.type = 2; p.filter2.offset = 1.0f; p.filter2.reso = 0.25f; p.fx.width = 0.5f; p.fx.reverb = 0.12f; p.fx.reverbSize = 0.3f; p.punch = 0.2f; return p;
}
Pt percHat (float decay, float cut = 8500.0f)
{
    Pt p = base(); p.a.on = false; p.b.on = false; p.sub = 0.0f; p.noise = 2.0f; p.filter.on = true; p.filter.type = 3; p.filter.cutoff = cut; p.filter.reso = decay > 0.15f ? 0.3f : 0.5f; p.filter.drive = 0.0f; p.filter.env = 0.0f; p.filter.key = 0.0f;
    p.amp = { 0.0005f, decay, 0.0f, decay }; p.matrix = {}; slot (p, 0, Src::Velocity, Dst::Cutoff, 0.1f); slot (p, 1, Src::Random, Dst::Cutoff, 0.04f);
    p.mode = 0; p.voices = 4; p.analog = 0.1f; p.master = 0.6f; p.fx = FxParams {}; p.fx.lowCut = 3400.0f; p.fx.width = 0.7f; p.fx.tilt = 0.0f; return p;
}
void seq (Pt& p, const char* pattern, int rate, float gate, float swing, int oct)
{
    p.arp.on = true; p.arp.mode = 5; p.arp.rate = rate; p.arp.gate = gate; p.arp.swing = swing; p.arp.octaves = oct;
    p.arp.seqNote = parseSteps (pattern, p.arp.seqVel, p.arp.seqTie, p.arp.seqLen);
}
}

std::vector<Preset> factoryPresets()
{
    std::vector<Preset> v; Out o { &v, "" };

    // ============================================================ DEEP HOUSE
    o.pack = "Deep House";
    // Deep House kit, to the user's one-shots (kick 50 Hz swelling to its peak, -20 dB after about 110 ms; hat strongest at 4-8 kHz)
    { auto p = drumHz (48.0f, 0.03f, 0.2f, 2.8f, 0.085f); p.fx.boost = 0.2f; p.fx.boostTune = 0.4f; add (o, p, "Deep Kick", "Drums", "kick deep round"); }
    add (o, percHat (0.09f, 5000.0f), "Deep Hat", "Drums", "hat short soft"); add (o, percHat (0.3f, 5000.0f), "Deep Open Hat", "Drums", "hat long open"); add (o, percClap (1400.0f, 0.12f), "Deep Clap", "Drums", "clap wide soft");
    add (o, pad (0, 0.35f, 8, 0.4f, 6, 14.0f, 2300.0f, 0.9f, 2.4f, 0.18f, 0.5f, 0.35f), "Velvet Analog Pad", "Pads", "warm wide slow");
    add (o, pad (0, 0.25f, 1, 0.7f, 5, 10.0f, 1500.0f, 1.2f, 2.8f, 0.12f, 0.55f, 0.3f), "Night Bus Pad", "Pads", "dark warm slow");
    add (o, pad (8, 0.5f, 0, 0.3f, 4, 8.0f, 1900.0f, 0.5f, 2.0f, 0.1f, 0.45f, 0.4f), "Dusty Warmth", "Pads", "warm vintage soft");
    { auto p = pad (0, 0.3f, 2, 0.6f, 7, 16.0f, 3300.0f, 1.6f, 3.5f, 0.22f, 0.6f, 0.3f); add (o, p, "Slow Tide", "Pads", "evolving wide slow"); }
    add (o, stab (0, 0.5f, 1, 0.5f, 1700.0f, 0.5f, 0.32f, 4, 9.0f, 0.4f, 0.3f, 0.25f), "Basement Stab", "Stabs", "warm deep short");
    add (o, stab (8, 0.4f, 0, 0.6f, 2100.0f, 0.45f, 0.4f, 5, 12.0f, 0.45f, 0.28f, 0.3f), "Velvet Chord Hit", "Stabs", "warm wide soft");
    add (o, stab (5, 0.6f, 2, 0.5f, 2600.0f, 0.35f, 0.5f, 3, 6.0f, 0.3f, 0.3f, 0.3f), "Organ Dub Stab", "Stabs", "organ dub warm");
    add (o, stab (0, 0.65f, 1, 0.3f, 1300.0f, 0.6f, 0.26f, 4, 10.0f, 0.35f, 0.38f, 0.22f), "Lowlight Stab", "Stabs", "dark deep short");
    add (o, bass (0, 0.2f, 420.0f, 0.12f, 0.35f, 0.4f, 0.75f, 0.1f, 0.0f, 2), "Deep Sub", "Bass", "deep round clean");
    add (o, bass (0, 0.4f, 520.0f, 0.2f, 0.5f, 0.25f, 0.6f, 0.22f, 0.02f, 1), "Rolling Bass", "Bass", "warm round rolling");
    add (o, bass (1, 0.6f, 380.0f, 0.15f, 0.4f, 0.3f, 0.7f, 0.18f, 0.0f, 2), "Warm Mono Bass", "Bass", "warm mono round");
    add (o, bass (0, 0.5f, 650.0f, 0.3f, 0.6f, 0.18f, 0.55f, 0.3f, 0.03f, 1), "Garage Bass", "Bass", "bouncy tight");
    add (o, keys (2, 0.55f, 3200.0f, 1.4f, 0.28f, 0.5f, 0.1f, 0.35f), "Soft Electric Keys", "Keys", "warm soft tremolo");
    add (o, keys (5, 0.4f, 3800.0f, 2.0f, 0.55f, 0.35f, 0.04f, 0.3f), "Chord Organ", "Keys", "organ warm smooth");
    add (o, pluck (0, 0.6f, 1900.0f, 0.5f, 0.35f, 3, 7.0f, 0.3f, 0.3f), "Round Pluck", "Plucks", "warm round short");
    add (o, pluck (3, 0.35f, 3400.0f, 0.4f, 0.8f, 2, 4.0f, 0.3f, 0.4f), "Glass Drop", "Plucks", "glass airy bell");
    add (o, lead (2, 0.7f, 3, 8.0f, 2600.0f, 0.05f, 0.012f, 0.3f, 0.3f), "Late Night Lead", "Leads", "warm smooth mono");

    // ============================================================ SLAP HOUSE
    o.pack = "Slap House";
    // Slap House kit (kick 49 Hz, longer body, harder beater; tight bright hat; short snap)
    { auto p = drumHz (47.0f, 0.03f, 0.25f, 3.0f, 0.07f); p.punch = 0.6f; p.fx.boost = 0.25f; p.fx.boostTune = 0.4f; add (o, p, "Slap Kick", "Drums", "kick punchy long"); }
    add (o, percHat (0.07f, 9000.0f), "Slap Hat", "Drums", "hat tight bright"); add (o, percClap (2600.0f, 0.08f), "Slap Snap", "Drums", "snap short bright");
    { auto p = bass (0, 0.7f, 360.0f, 0.18f, 0.65f, 0.28f, 0.5f, 0.38f, 0.03f, 1); slot (p, 1, Src::Env2, Dst::PitchA, 0.035f); add (o, p, "Slap Bounce", "Bass", "bouncy punchy mono"); }
    { auto p = bass (0, 0.55f, 300.0f, 0.12f, 0.55f, 0.35f, 0.8f, 0.3f, 0.04f, 1); slot (p, 1, Src::Env2, Dst::PitchA, 0.03f); add (o, p, "Slap Low", "Bass", "deep punchy heavy"); }
    { auto p = bass (1, 0.5f, 420.0f, 0.22f, 0.6f, 0.22f, 0.45f, 0.45f, 0.06f, 1); slot (p, 1, Src::Env2, Dst::PitchA, 0.04f); add (o, p, "Funk Slap", "Bass", "funky tight gritty"); }
    { auto p = bass (0, 0.8f, 340.0f, 0.1f, 0.7f, 0.5f, 0.6f, 0.5f, 0.09f, 1); slot (p, 1, Src::Env2, Dst::PitchA, 0.05f); add (o, p, "Heavy Slide", "Bass", "heavy glide gritty"); }
    { auto p = pluck (0, 0.7f, 2400.0f, 0.65f, 0.28f, 5, 13.0f, 0.35f, 0.25f); p.a.level = 2.0f; add (o, p, "Slap Pluck", "Plucks", "bouncy bright wide"); }
    { auto p = pluck (1, 0.5f, 3000.0f, 0.55f, 0.22f, 3, 9.0f, 0.3f, 0.2f); p.punch = 0.1f; add (o, p, "Tight Pluck", "Plucks", "tight short bright"); }
    { auto p = lead (2, 0.06f, 1, 0.0f, 5200.0f, 0.04f, 0.015f, 0.35f, 0.3f); p.b.on = false; p.a.level = 0.7f; p.sub = 0.0f; p.filter.env = 0.1f; add (o, p, "Whistle Lead", "Leads", "pure airy smooth"); }
    add (o, lead (0, 0.8f, 5, 14.0f, 3600.0f, 0.06f, 0.014f, 0.3f, 0.28f), "Bright Slap Lead", "Leads", "bright wide smooth");
    add (o, brass (2300.0f, 0.012f, 0.01f, 0.35f, 4, 9.0f, 0.2f, 0.2f), "Slap Brass Stab", "Brass", "punchy bright short");
    add (o, brass (1900.0f, 0.04f, 0.05f, 0.85f, 4, 8.0f, 0.25f, 0.25f), "Mellow Horns", "Brass", "warm soft smooth");
    add (o, stab (0, 0.8f, 1, 0.4f, 2800.0f, 0.5f, 0.24f, 5, 12.0f, 0.3f, 0.32f, 0.2f), "Hook Stab", "Stabs", "bright short wide");
    add (o, pad (0, 0.5f, 8, 0.5f, 5, 12.0f, 2900.0f, 0.7f, 2.0f, 0.15f, 0.45f, 0.3f), "Slap Air Pad", "Pads", "airy wide soft");
    add (o, chop (0.0f, 0.22f), "Vox Chop A", "Choir & Vox", "vocal short bright");
    add (o, chop (0.5f, 0.2f), "Vox Chop O", "Choir & Vox", "vocal short warm");
    add (o, chop (0.25f, 0.24f), "Vox Chop E", "Choir & Vox", "vocal short airy");

    // ============================================================ ENIGMA
    o.pack = "Enigma";
    add (o, flute (1.0f, 0.5f, 0.5f, 0.7f, 1.0f, 0.008f, 0.004f, 7000.0f, 0.42f, 0.04f, 0.0125f), "Shakuhachi Solo", "Flutes", "pure solo vibrato");
    add (o, flute (1.0f, 0.45f, 1.1f, 0.6f, 1.3f, 0.012f, 0.008f, 6500.0f, 0.5f, 0.05f, 0.016f), "Shakuhachi Breath", "Flutes", "breathy airy solo");
    add (o, flute (0.95f, 0.35f, 1.6f, 0.5f, 1.2f, 0.015f, 0.005f, 5600.0f, 0.55f, 0.06f, 0.02f), "Bamboo Whisper", "Flutes", "whisper airy soft");
    add (o, flute (1.05f, 0.55f, 0.5f, 0.8f, 0.8f, 0.045f, 0.01f, 7600.0f, 0.4f, 0.07f, 0.045f), "Meri Kari Flute", "Flutes", "expressive pitched solo");
    { auto p = flute (0.9f, 0.3f, 0.7f, 0.7f, 1.0f, 0.0f, 0.0f, 6800.0f, 0.5f, 0.0f); p.mode = 0; p.voices = 6; p.lfo1.depth = 0.0f; add (o, p, "Pan Flute", "Flutes", "airy soft hollow"); }
    { auto p = flute (1.0f, 0.4f, 0.4f, 0.9f, 0.7f, 0.006f, 0.006f, 8200.0f, 0.38f, 0.04f, 0.01f); p.breath.oct = 1; add (o, p, "Temple Piccolo", "Flutes", "pure high clear"); }
    add (o, choir (0.0f, 0.25f, 3400.0f, 1.1f, 0.62f), "Gregorian Hall", "Choir & Vox", "choir hall slow");
    add (o, choir (0.5f, 0.75f, 2800.0f, 1.4f, 0.68f), "Monk Choir", "Choir & Vox", "choir dark slow");
    { auto p = choir (0.1f, 0.4f, 4200.0f, 0.9f, 0.6f); p.fx.tilt += -0.4f; p.fx.tilt -= 0.15f; add (o, p, "Soft Aahs", "Choir & Vox", "vocal soft warm"); }
    { auto p = choir (0.3f, 0.9f, 3600.0f, 1.8f, 0.7f); p.fx.tilt += -0.55f; add (o, p, "Dream Voices", "Choir & Vox", "vocal evolving airy"); }
    add (o, atmos (3, 0.3f, 2600.0f, 0.04f, 2.2f, 0.3f, 0.7f), "Temple Mist", "Atmos & FX", "atmosphere evolving slow");
    { auto p = atmos (4, 0.6f, 2200.0f, 0.03f, 2.8f, 0.25f, 0.75f); p.fx.tilt += -0.3f; add (o, p, "Sacred Texture", "Atmos & FX", "atmosphere dark slow"); }
    { auto p = atmos (0, 0.2f, 900.0f, 0.06f, 3.0f, 0.15f, 0.7f); p.sub = 0.35f; add (o, p, "Earth Drone", "Atmos & FX", "drone dark deep"); }
    add (o, pad (3, 0.4f, 8, 0.6f, 6, 14.0f, 3600.0f, 1.8f, 4.0f, 0.3f, 0.7f, 0.4f), "Hidden Garden", "Pads", "evolving glass airy");
    add (o, pluck (3, 0.5f, 2800.0f, 0.4f, 1.6f, 2, 4.0f, 0.4f, 0.6f), "Temple Bell", "Plucks", "bell glass long");
    { auto p = pluck (1, 0.85f, 2400.0f, 0.55f, 0.9f, 1, 0.0f, 0.4f, 0.5f); p.b.on = false; p.sub = 0.0f; p.punch = 0.1f; add (o, p, "Koto Pluck", "Plucks", "ethnic plucked clear"); }
    { auto p = pluck (1, 0.7f, 2000.0f, 0.5f, 1.1f, 2, 3.0f, 0.35f, 0.55f); p.b.level = 0.25f; add (o, p, "Kora Pluck", "Plucks", "ethnic plucked warm"); }
    { auto p = pad (2, 0.8f, 2, 0.6f, 6, 16.0f, 900.0f, 0.5f, 2.2f, 0.25f, 0.6f, 0.4f); p.filter2.on = true; p.filter2.routing = 1; p.filter2.type = 2; p.filter2.offset = 2.5f; p.filter2.reso = 0.45f; p.filter2.balance = -0.2f; add (o, p, "Twin Filter Pad", "Pads", "wide warm airy"); }
    { auto p = bass (2, 1.0f, 320.0f, 0.3f, 0.55f, 0.32f, 0.5f, 0.3f, 0.0f, 2); p.filter.satCurve = 2; p.filter.satAmt = 0.6f; p.filter2.on = true; p.filter2.type = 0; p.filter2.offset = 1.5f; p.filter2.reso = 0.2f; add (o, p, "Saturated Ladder Bass", "Bass", "fat warm driven"); }
    { auto p = lead (2, 1.0f, 3, 14.0f, 550.0f, 0.04f, 0.006f, 0.25f, 0.2f); p.filter.satCurve = 3; p.filter.satAmt = 0.3f; p.fx.tilt = -0.3f; p.filter2.on = true; p.filter2.type = 1; p.filter2.offset = -3.5f; p.filter2.reso = 0.1f; add (o, p, "Hard Edge Lead", "Leads", "driven bright solo"); }
    { auto p = pluck (2, 0.9f, 700.0f, 0.6f, 0.3f, 3, 10.0f, 0.3f, 0.3f); p.b.on = true; p.b.table = 0; p.b.oct = 1; p.b.level = 0.5f; p.filter2.on = true; p.filter2.routing = 2; p.filter2.type = 2; p.filter2.offset = 2.0f; p.filter2.reso = 0.5f; add (o, p, "Split Pluck", "Plucks", "bright bouncy clear"); }
    // the bright, wide unison leads of house music (the measured previews are nearly flat from 500 Hz to 8 kHz): open 12 dB filter, seven voices
    { auto p = lead (2, 1.0f, 7, 22.0f, 3800.0f, 0.0f, 0.0f, 0.22f, 0.25f); p.mode = 0; p.voices = 8; p.b.table = 2; p.b.pos = 1.0f; p.b.oct = 1; p.b.unison = 3; p.b.detune = 14.0f; p.b.level = 0.35f; p.sub = 0.0f; p.filter.env = 0.1f; p.amp = { 0.003f, 0.5f, 0.8f, 0.3f }; add (o, p, "Anthem Saw Lead", "Leads", "bright wide big"); }
    { auto p = lead (2, 0.85f, 5, 16.0f, 3000.0f, 0.03f, 0.004f, 0.28f, 0.3f); p.b.table = 2; p.b.pos = 0.9f; p.b.oct = 1; p.b.level = 0.3f; p.sub = 0.05f; add (o, p, "Skyline Lead", "Leads", "bright wide solo"); }
    { auto p = lead (2, 1.0f, 7, 26.0f, 3400.0f, 0.0f, 0.0f, 0.3f, 0.35f); p.mode = 0; p.voices = 8; p.b.on = false; p.sub = 0.0f; p.filter.env = 0.3f; p.amp = { 0.002f, 0.35f, 0.0f, 0.3f }; p.env2 = { 0.001f, 0.3f, 0.0f, 0.2f }; add (o, p, "Saw Stack Stab", "Stabs", "bright wide short"); }
    { auto p = flute (1.0f, 0.5f, 0.55f, 0.7f, 1.0f, 0.008f, 0.007f, 7000.0f, 0.5f, 0.03f, 0.0125f); templePhrase (p); add (o, p, "Temple Phrase", "Arp & Seq", "flute melody sequence solo"); }
    { auto p = percKick(); seq (p, "0^ . 0 . . . . . 0^ 0v . 0 . 0v 0v .", 3, 0.4f); add (o, p, "Temple Pulse Kick", "Arp & Seq", "rhythm low thump"); }
    { auto p = percTom(); seq (p, ". . 0^ . . . . . 0^ . . . 0v . 0 .", 3, 0.3f); add (o, p, "Temple Pulse Tom", "Arp & Seq", "rhythm mid hit"); }
    { auto p = percHat (0.05f); seq (p, "0v . 0 . 0v . 0v . 0 . 0v . 0v . 0 .", 3, 0.5f); add (o, p, "Temple Pulse Hat", "Arp & Seq", "rhythm air hat"); }
    // Enigma kit, to the user's own one-shots (kick 34 Hz and long, hat around 10 kHz, snare body 223 Hz)
    { auto p = drumHz (33.0f, 0.004f, 0.42f, 2.8f, 0.1f); p.fx.boost = 0.25f; p.fx.boostTune = 0.2f; add (o, p, "Enigma Kick", "Drums", "kick deep long"); }
    add (o, percHat (0.18f, 7400.0f), "Enigma Hat", "Drums", "hat soft airy"); add (o, percSnare (223.0f, 0.2f), "Enigma Snare", "Drums", "snare soft wide");
    { auto p = percTom(); p.amp.d = 0.3f; p.amp.r = 0.3f; p.fx.reverb = 0.3f; p.fx.reverbSize = 0.6f; add (o, p, "Enigma Tom", "Drums", "tom deep hall"); }
    { auto p = pad (0, 0.3f, 8, 0.4f, 5, 10.0f, 2600.0f, 0.6f, 3.0f, 0.1f, 0.7f, 0.35f); seq (p, "0 . 7 12 . 7 5 . 0 . 7 12 . 15 12 7", 3, 0.7f); p.amp = { 0.01f, 0.9f, 0.2f, 1.2f }; add (o, p, "Enigma Sequence", "Arp & Seq", "sequence evolving airy"); }
    { auto p = pluck (3, 0.4f, 3000.0f, 0.4f, 0.7f, 2, 4.0f, 0.4f, 0.6f); seq (p, "0 7 12 7 15 12 7 3", 1, 0.8f); add (o, p, "Chant Arp", "Arp & Seq", "sequence glass bell"); }

    // ============================================================ POP
    o.pack = "Pop";
    // Pop kit (kick 45 Hz with a small beater and a long tail, snare body 168 Hz, clean hat)
    { auto p = drumHz (44.0f, 0.008f, 0.52f, 1.6f, 0.03f); add (o, p, "Pop Kick", "Drums", "kick clean long"); }
    add (o, percSnare (168.0f, 0.22f), "Pop Snare", "Drums", "snare crisp"); add (o, percHat (0.09f, 8000.0f), "Pop Hat", "Drums", "hat clean short"); add (o, percClap (2200.0f, 0.12f), "Pop Clap", "Drums", "clap clean");
    add (o, lead (0, 0.9f, 7, 20.0f, 4800.0f, 0.04f, 0.012f, 0.3f, 0.3f), "Supersaw Lead", "Leads", "bright wide big");
    add (o, lead (0, 0.75f, 5, 14.0f, 3400.0f, 0.05f, 0.014f, 0.28f, 0.3f), "Glow Lead", "Leads", "warm wide smooth");
    { auto p = lead (7, 0.4f, 3, 8.0f, 2500.0f, 0.05f, 0.013f, 0.3f, 0.28f); p.fx.tilt -= 0.2f; add (o, p, "Formant Lead", "Leads", "vocal bright smooth"); }
    add (o, pluck (0, 0.8f, 3600.0f, 0.55f, 0.4f, 5, 12.0f, 0.3f, 0.3f), "Pop Pluck", "Plucks", "bright bouncy wide");
    add (o, pluck (2, 0.7f, 4200.0f, 0.5f, 0.5f, 3, 8.0f, 0.32f, 0.3f), "Sparkle Pluck", "Plucks", "bright airy short");
    add (o, keys (2, 0.8f, 4600.0f, 1.2f, 0.25f, 0.35f, 0.0f, 0.3f), "Studio Keys", "Keys", "bright clean soft");
    add (o, keys (3, 0.3f, 4800.0f, 1.8f, 0.2f, 0.3f, 0.0f, 0.35f), "Music Box Keys", "Keys", "glass bell soft");
    add (o, keys (6, 0.5f, 2800.0f, 1.0f, 0.4f, 0.5f, 0.08f, 0.3f), "Warm Wurly Keys", "Keys", "warm vintage tremolo");
    { auto p = pad (0, 0.55f, 8, 0.6f, 6, 14.0f, 4200.0f, 0.8f, 2.2f, 0.18f, 0.45f, 0.35f); p.fx.tilt += -0.2f; p.fx.tilt -= 0.15f; add (o, p, "Radio Pad", "Pads", "bright wide soft"); }
    add (o, pad (0, 0.4f, 1, 0.5f, 5, 11.0f, 2900.0f, 1.0f, 2.4f, 0.14f, 0.5f, 0.35f), "Silk Pad", "Pads", "warm soft smooth");
    add (o, strings (3200.0f, 0.5f, 1.0f, 0.4f), "Ensemble Strings", "Strings", "warm wide smooth");
    add (o, strings (2400.0f, 0.9f, 1.6f, 0.5f), "Slow Strings", "Strings", "slow warm soft");
    add (o, brass (3200.0f, 0.02f, 0.02f, 0.4f, 4, 9.0f, 0.2f, 0.22f), "Pop Brass Hit", "Brass", "bright short punchy");
    add (o, stab (0, 0.85f, 1, 0.5f, 3600.0f, 0.5f, 0.3f, 5, 13.0f, 0.3f, 0.3f, 0.25f), "Pop Stab", "Stabs", "bright wide short");
    add (o, bass (0, 0.45f, 800.0f, 0.2f, 0.45f, 0.35f, 0.55f, 0.2f, 0.02f, 1), "Pop Bass", "Bass", "clean round tight");
    { auto p = pluck (0, 0.8f, 3800.0f, 0.5f, 0.3f, 3, 9.0f, 0.25f, 0.25f); seq (p, "0 7 12 7 15 12 7 12", 3, 0.6f); add (o, p, "Pop Arp", "Arp & Seq", "bright bouncy sequence"); }
    { auto p = pluck (2, 0.6f, 3400.0f, 0.45f, 0.3f, 2, 6.0f, 0.3f, 0.28f); seq (p, "0 . 12 7 . 12 5 7 0 . 12 7 . 15 12 7", 3, 0.55f, 0.15f); add (o, p, "Heartbeat Seq", "Arp & Seq", "bouncy sequence warm"); }

    // ============================================================ ANALOG ESSENTIALS
    o.pack = "Analog Essentials";
    add (o, percKick(), "Sine Kick", "Drums", "kick deep round"); { auto p = drumHz (55.0f, 0.001f, 0.18f, 3.0f, 0.05f); p.punch = 0.6f; add (o, p, "Punch Kick", "Drums", "kick tight punchy"); }
    { auto p = drumHz (42.0f, 0.004f, 0.5f, 1.8f, 0.09f); p.fx.boost = 0.4f; p.fx.boostTune = 0.3f; add (o, p, "Long Sub Kick", "Drums", "kick long deep"); }
    add (o, percTom(), "Analog Tom", "Drums", "tom round mid"); add (o, percSnare(), "Analog Snare", "Drums", "snare short crisp");
    add (o, percHat (0.09f), "Closed Hat", "Drums", "hat short tight"); add (o, percHat (0.32f), "Open Hat", "Drums", "hat long open");
    { auto p = bass (0, 0.9f, 500.0f, 0.38f, 0.7f, 0.3f, 0.35f, 0.3f, 0.0f, 2); add (o, p, "Ladder Bass", "Bass", "classic resonant mono"); }
    { auto p = lead (9, 0.5f, 2, 10.0f, 1900.0f, 0.1f, 0.01f, 0.3f, 0.25f); p.filter.reso = 0.24f; add (o, p, "Sync Sweep Lead", "Leads", "classic expressive mono"); }
    add (o, pad (0, 0.5f, 0, 0.6f, 5, 12.0f, 1800.0f, 0.3f, 1.2f, 0.12f, 0.35f, 0.4f), "Poly Brass Pad", "Pads", "classic warm vintage");
    add (o, keys (5, 0.5f, 4000.0f, 3.0f, 0.7f, 0.3f, 0.0f, 0.25f), "Drawbar Organ", "Keys", "organ classic smooth");
    add (o, pluck (6, 0.4f, 1800.0f, 0.6f, 0.5f, 2, 5.0f, 0.2f, 0.25f), "Hollow Pluck", "Plucks", "hollow warm short");
    add (o, atmos (9, 0.4f, 1900.0f, 0.02f, 2.0f, 0.3f, 0.6f), "Analog Weather", "Atmos & FX", "atmosphere evolving analog");
    static const std::map<std::string, float> trims = {
#include "SynthTrims.inc"
    };
    for (auto& pr : v) if (auto it = trims.find (pr.name); it != trims.end()) pr.patch.master = it->second;
    return v;
}
}

#pragma once
// Match to Reference on a vocal made of several clips (user 2026-12-26, ideas-A 4): the clips are read onto one buffer as they lie on
// the timeline (gaps are silence, crossfades as they are heard), that is matched as one voice, and each clip gets its own part of the
// result as a new take. The clips themselves stay: their places, gaps, fades, gains and crossfades. One clip is the same with one piece.
#include "MatchReference.h"

namespace MatchRef
{
    // where a clip's sound lies in the buffer, and which sample of its file that is
    struct Piece
    {
        te::EditItemID clip;
        int from = 0, to = 0;                       // samples of the buffer
        int64 toFile = 0;                           // + a sample of the buffer = the sample of the file
        bool fadeIn = true, fadeOut = true;         // (no fade back to the original where the next clip goes on)
    };

    struct Pieces
    {
        std::vector<Piece> list;
        StringArray leftOut;                        // "Vox 3 (Melodyne)"
        String problem;                             // why nothing can be matched
    };

    inline String cannotMatch (te::WaveAudioClip& w)
    {
        if (w.getARAProxy() != nullptr || w.isUsingARA()) return "Melodyne";
        if (w.getAutoTempo() || w.getWarpTime() || std::abs (w.getSpeedRatio() - 1.0) > 1e-6) return "stretched";
        if (w.getIsReversed()) return "reversed";
        if (w.isLooping()) return "looped";
        if (std::abs (w.getPitchChange()) > 1e-4f) return "pitch";
        return {};
    }

    // how loud the clip plays at a time of the edit (its gain and fades)
    inline float playedGain (te::WaveAudioClip& w, double t)
    {
        const auto pos = w.getPosition();
        const double in = w.getFadeIn().inSeconds(), out = w.getFadeOut().inSeconds();
        const double a = t - pos.getStart().inSeconds(), z = pos.getEnd().inSeconds() - t;
        float g = Decibels::decibelsToGain (w.getGainDB());
        if (in > 0.0 && a < in)   g *= te::AudioFadeCurve::alphaToGainForType (w.getFadeInType(),  (float) jlimit (0.0, 1.0, a / in));
        if (out > 0.0 && z < out) g *= te::AudioFadeCurve::alphaToGainForType (w.getFadeOutType(), (float) jlimit (0.0, 1.0, z / out));
        return g;
    }

    // `clips` (of one track) onto v.channels. Several clips: the ones that cannot be matched are left out and named
    inline Pieces gather (Array<te::WaveAudioClip*> clips, Vocal& v)
    {
        Pieces out;
        const bool several = clips.size() > 1;
        if (several)
        {
            // muted pieces are not heard, they stay as they are (all of them muted: all are taken)
            bool allMuted = true;
            for (auto* c : clips) allMuted = allMuted && c->isMuted();
            if (! allMuted) for (int i = clips.size(); --i >= 0;) if (clips[i]->isMuted()) clips.remove (i);
            for (int i = 0; i < clips.size();)
                if (const auto why = cannotMatch (*clips[i]); why.isNotEmpty()) { out.leftOut.add (clips[i]->getName() + " (" + why + ")"); clips.remove (i); }
                else ++i;
        }
        std::sort (clips.begin(), clips.end(), [] (auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
        if (clips.isEmpty()) { out.problem = "none of these clips can be matched: " + out.leftOut.joinIntoString (", "); return out; }

        AudioFormatManager fm; fm.registerBasicFormats();
        struct In { te::WaveAudioClip* c; AudioBuffer<float> b; };
        std::vector<In> in;
        const double t0 = clips.getFirst()->getPosition().getStart().inSeconds();
        double end = t0;
        for (auto* c : clips) end = jmax (end, c->getPosition().getEnd().inSeconds());
        if (end - t0 > 600.0) { out.problem = several ? "these clips are longer than 10 minutes together - take fewer" : "the clip is longer than 10 minutes - split it first"; return out; }
        v.rate = 0;
        int total = 0, channels = 1;
        for (auto* c : clips)
        {
            std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (c->getOriginalFile()));
            if (r == nullptr || r->sampleRate <= 0) { out.problem = several ? "the audio file of " + c->getName() + " cannot be read" : String ("the clip's audio file cannot be read"); return out; }
            if (v.rate == 0) v.rate = r->sampleRate;
            if (std::abs (r->sampleRate - v.rate) > 0.5) { out.problem = "the clips' files have different sample rates: glue them first"; return out; }
            const auto pos = c->getPosition();
            const double at = pos.getStart().inSeconds() - t0;
            Piece p;
            p.clip = c->itemID;
            p.toFile = (int64) std::llround ((pos.getOffset().inSeconds() - at) * v.rate);
            p.from = (int) std::llround (at * v.rate);
            p.to = p.from + (int) std::llround (pos.getLength().inSeconds() * v.rate);
            if (p.toFile + p.from < 0) p.from = (int) -p.toFile;
            p.to = (int) jmin ((int64) p.to, (int64) r->lengthInSamples - p.toFile);
            if (p.to <= p.from) { if (several) { out.leftOut.add (c->getName() + " (no sound)"); continue; } out.problem = "the clip is too short"; return out; }
            In i { c, AudioBuffer<float> ((int) std::max (1u, r->numChannels), p.to - p.from) };
            r->read (&i.b, 0, p.to - p.from, p.toFile + p.from, true, true);
            in.push_back (std::move (i));
            out.list.push_back (p);
            total = jmax (total, p.to);
            channels = jmax (channels, in.back().b.getNumChannels());
        }
        if (total < (int) (v.rate * 0.5)) { out.problem = several ? "these clips are too short" : "the clip is too short"; return out; }

        for (auto& p : out.list)
            for (auto& o : out.list)
            {
                if (&o == &p) continue;
                if (o.to >= p.from - 2 && o.from < p.from) p.fadeIn = false;
                if (o.from <= p.to + 2 && o.to > p.to)     p.fadeOut = false;
            }

        // one clip at a place: its sound as it is. Several (a crossfade): the mix, by how loud each one plays there, brought back to
        // the level of one: each of them gets this sound, so with its fade it plays the same mix again
        std::vector<uint8> covers ((size_t) total, 0);
        for (auto& p : out.list) for (int i = p.from; i < p.to; ++i) if (covers[(size_t) i] < 200) ++covers[(size_t) i];
        v.channels.setSize (channels, total);
        v.channels.clear();
        std::vector<float> weight ((size_t) total, 0.0f);
        for (size_t k = 0; k < in.size(); ++k)
        {
            const auto& p = out.list[k];
            const auto& b = in[k].b;
            for (int i = p.from; i < p.to; ++i)
            {
                float w = 1.0f;
                if (covers[(size_t) i] > 1) { w = playedGain (*in[k].c, t0 + i / v.rate) + 1.0e-5f; weight[(size_t) i] += w; }
                for (int ch = 0; ch < channels; ++ch)
                    v.channels.addSample (ch, i, w * b.getSample (jmin (ch, b.getNumChannels() - 1), i - p.from));
            }
        }
        for (int i = 0; i < total; ++i)
            if (covers[(size_t) i] > 1)
                for (int ch = 0; ch < channels; ++ch) v.channels.setSample (ch, i, v.channels.getSample (ch, i) / weight[(size_t) i]);

        v.clipName = several && in.size() > 1 ? String ((int) in.size()) + " clips" : in.front().c->getName();
        v.editStart = t0;
        v.length = total / v.rate;
        v.fileStart = out.list.front().toFile;
        v.mono.sampleRate = v.rate;
        v.mono.samples.assign ((size_t) total, 0.0f);
        for (int ch = 0; ch < channels; ++ch)
            for (int i = 0; i < total; ++i) v.mono.samples[(size_t) i] += v.channels.getSample (ch, i) / (float) channels;
        return out;
    }

    // the matched sound into copies of the clips' files (the rest bit for bit), as a new take of each clip; take 1 is the original
    // recording, so the clip menu's Takes go back to it. Pieces of one recording share one new file. One undo step.
    // live (Match's "Live on the track", 2026-11-10): the clips' live take is written again in place (the same file, the cache told), so the
    // track plays every edit without a pile of takes; the first live render makes that take. Returns the text for the status line
    inline String placeTakes (te::Edit& edit, const std::vector<Piece>& pieces, double rate, const AudioBuffer<float>& region, bool live, const File& dir)
    {
        struct Group { File src, liveFile, out; int64 toFile = 0; bool reuse = false; std::vector<const Piece*> pieces; std::vector<te::WaveAudioClip::Ptr> clips; };
        std::vector<Group> groups;
        for (auto& p : pieces)
        {
            auto* w = dynamic_cast<te::WaveAudioClip*> (te::findClipForID (edit, p.clip));
            if (w == nullptr || w->getTrack() == nullptr) continue;
            // the original recording (a matched take may be the one playing now)
            const File orig (w->state.getProperty ("matchOriginal").toString());
            // (2026-12-24) ... only when the clip plays one of its takes: a file made later by the external editor is the source itself
            const auto playing = w->getOriginalFile();
            const File liveFile (w->state.getProperty ("matchLive").toString());
            bool matchedTake = playing == orig || playing == liveFile || playing.getFileNameWithoutExtension().containsIgnoreCase (" matched");
            { const auto n = playing.getFileNameWithoutExtension(); if (n.lastIndexOf ("_edit") > n.lastIndexOf (" matched")) matchedTake = false; }
            const File src = orig.existsAsFile() && matchedTake ? orig : playing;
            const bool reuse = live && liveFile.existsAsFile() && playing == liveFile;
            auto g = std::find_if (groups.begin(), groups.end(), [&] (auto& x) { return x.src == src && x.toFile == p.toFile && x.reuse == reuse && (! reuse || x.liveFile == liveFile); });
            if (g == groups.end()) { groups.push_back ({ src, liveFile, {}, p.toFile, reuse, {}, {} }); g = std::prev (groups.end()); }
            g->pieces.push_back (&p);
            g->clips.push_back (w);
        }
        if (groups.empty()) return pieces.size() > 1 ? "the clips were removed meanwhile" : "the clip was removed meanwhile";

        // every file first, then the clips: a file that cannot be written changes nothing
        auto fail = [&] (const String& why) { for (auto& g : groups) if (g.out != File()) g.out.deleteFile(); return why; };
        dir.createDirectory();
        AudioFormatManager fm; fm.registerBasicFormats();
        const int fade = (int) (rate * 0.01);
        for (auto& g : groups)
        {
            std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (g.src));
            if (r == nullptr) return fail (pieces.size() > 1 ? "the file " + g.src.getFileName() + " cannot be read" : String ("the clip's file cannot be read"));
            AudioBuffer<float> all ((int) r->numChannels, (int) r->lengthInSamples);
            r->read (&all, 0, all.getNumSamples(), 0, true, true);
            for (auto* p : g.pieces)
            {
                const int from = (int) jmax ((int64) p->from, -g.toFile);
                const int to = (int) jmin ((int64) jmin (p->to, region.getNumSamples()), (int64) all.getNumSamples() - g.toFile);
                for (int ch = 0; ch < all.getNumChannels(); ++ch)
                {
                    const int rc = std::min (ch, region.getNumChannels() - 1);
                    for (int i = from; i < to; ++i)
                    {
                        float a = 1.0f;
                        if (p->fadeIn && i - from < fade) a = (float) (i - from) / (float) fade;
                        if (p->fadeOut && to - 1 - i < fade) a = std::min (a, (float) (to - 1 - i) / (float) fade);
                        const int k = (int) (g.toFile + i);
                        all.setSample (ch, k, all.getSample (ch, k) * (1.0f - a) + region.getSample (rc, i) * a);
                    }
                }
            }
            g.out = g.reuse ? g.liveFile.getSiblingFile (g.liveFile.getFileNameWithoutExtension() + " (writing).wav")
                            : dir.getNonexistentChildFile (File::createLegalFileName (g.src.getFileNameWithoutExtension() + (live ? " matched live" : " matched")), ".wav", false);
            WavAudioFormat wav;
            std::unique_ptr<OutputStream> os (g.out.createOutputStream());
            std::unique_ptr<AudioFormatWriter> wr (os != nullptr ? wav.createWriterFor (os.get(), r->sampleRate, (unsigned) all.getNumChannels(),
                                                                                                    r->usesFloatingPointData ? 32 : jmax (24, (int) r->bitsPerSample), {}, 0) : nullptr);      // (2026-12-26, main-5: a float recording over 0 dB was clipped)
            if (wr == nullptr) { os.reset(); return fail ("could not write " + g.out.getFullPathName()); }
            os.release();
            // (2026-11-14, review D6) the result is checked: a write cut short (full disk) was moved over the good file
            const bool written = wr->writeFromAudioSampleBuffer (all, 0, all.getNumSamples()) && wr->flush();
            wr.reset();
            if (! written) return fail ("could not write " + g.out.getFullPathName() + " (is the disk full?) - nothing was changed");
        }

        auto& um = edit.getUndoManager();
        um.beginNewTransaction ("Match to Reference");
        int placed = 0;
        String problem, name;
        for (auto& g : groups)
        {
            if (g.reuse)
            {
                // the new sound over the old file, then the engine re-reads it
                auto& files = edit.engine.getAudioFileManager();
                files.releaseFile (te::AudioFile (edit.engine, g.liveFile));
                // the sound it replaces is kept next to it (one step back, review D6: it was overwritten with no way back)
                g.liveFile.copyFileTo (g.liveFile.getSiblingFile (g.liveFile.getFileNameWithoutExtension() + " (previous).wav"));
                if (! g.out.moveFileTo (g.liveFile)) { problem = "could not update " + g.liveFile.getFileName(); g.out.deleteFile(); continue; }
                files.forceFileUpdate (te::AudioFile (edit.engine, g.liveFile));
                for (auto& w : g.clips) { w->sourceMediaChanged(); ++placed; }
                continue;
            }
            for (auto& w : g.clips)
            {
                if (w->state.getChildWithName (te::IDs::TAKES).getNumChildren() == 0) w->addTake (g.src);       // take 1: the original recording
                w->addTake (g.out);
                if (live) w->state.setProperty ("matchLive", g.out.getFullPathName(), nullptr);
                TrackHelpers::selectTake (*w, w->state.getChildWithName (te::IDs::TAKES).getNumChildren() - 1);
                w->state.setProperty ("matchOriginal", g.src.getFullPathName(), &um);
                w->sourceMediaChanged();
                ++placed;
            }
            name = g.out.getFileName();
        }
        edit.restartPlayback();
        if (problem.isNotEmpty()) return problem;
        if (name.isEmpty()) return "live - the track plays the matched voice";
        return (placed > 1 ? String (placed) + " clips play their matched takes" : "the clip plays the matched take (" + name + ")") + "; clip menu > Takes goes back";
    }
}

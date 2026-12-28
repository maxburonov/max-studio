#pragma once
// How fast a clip runs through its file (used by the tools and by plug-ins that read a clip's file themselves).
namespace Tools
{
    // (2026-12-24) seconds of the file in one second of the song: the clip's speed or, when it follows the tempo, the
    // song's tempo over the file's own (the speed stays 1 then and says nothing). A tempo change inside the clip is not
    // followed: the tempo at its start counts
    inline double fileRate (te::AudioClipBase& c)
    {
        if (c.getAutoTempo())
        {
            const double own = c.getLoopInfo().getBpm (c.getWaveInfo());
            if (own > 0) return jmax (0.001, c.edit.tempoSequence.getTempoAt (c.getPosition().getStart()).getBpm() / own);
        }
        return jmax (0.001, c.getSpeedRatio());
    }
    // (2026-12-26, c10-6) the clip does not follow the tempo any more and goes on as it was heard: the same speed, place, part of
    // the file and loop (without it the speed goes back to 1)
    inline void stopFollowing (te::AudioClipBase& c)
    {
        if (! c.getAutoTempo()) return;
        const double rate = fileRate (c);
        const auto pos = c.getPosition();
        const bool looped = c.isLooping();
        const auto loop = c.getLoopRange();
        c.setAutoTempo (false);
        c.setSpeedRatio (rate);
        if (looped) c.setLoopRange (loop);
        c.setPosition (pos);
    }
}

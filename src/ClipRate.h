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
}

// Max Breath on the user's own vocals, checked against his breath labels (breath_labels.csv: id,file,start,end,label).
//   mspitch_breathrt <labels.csv> <voices folder> [underDb=20]
// For each labelled segment the song is played through the plug-in core (from 30 s before it, so the voice level is
// known) twice: as it sounds (the applied change over the segment, dB) and in Listen mode (how much of the segment
// the plug-in calls a breath: 0 dB = all of it, very negative = none). "found" = Listen within 6 dB of the input.
#include "mspitch/core/WavIO.h"
#include "mspitch/dsp/BreathControl.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace mspitch;

static double runDb (const std::vector<float>& x, double sr, size_t a, size_t b, size_t s0, size_t s1, BreathControl::Settings st)
{
    BreathControl bc; bc.prepare (sr, 512); bc.set (st);
    const size_t lat = (size_t) bc.latencySamples();
    std::vector<float> buf (x.begin() + (long) s0, x.begin() + (long) s1);
    buf.resize (buf.size() + lat, 0.0f);
    for (size_t i = 0; i < buf.size(); i += 512)
    {
        float* ch[1] = { buf.data() + i };
        bc.process (ch, 1, (int) std::min<size_t> (512, buf.size() - i));
    }
    double pi = 0, po = 0;
    for (size_t i = a; i < b; ++i) { pi += (double) x[i] * x[i]; const double o = buf[i - s0 + lat]; po += o * o; }
    return 10.0 * std::log10 ((po + 1e-20) / (pi + 1e-20));
}

int main (int argc, char** argv)
{
    if (argc < 3) { std::printf ("usage: mspitch_breathrt <labels.csv> <voices folder> [underDb]\n"); return 1; }
    const double under = argc > 3 ? std::atof (argv[3]) : 20.0;
    std::ifstream in (argv[1]); std::string line; std::getline (in, line);
    std::map<std::string, Signal> songs;
    int tp = 0, fn = 0, fp = 0, tn = 0;
    while (std::getline (in, line))
    {
        std::stringstream ss (line); std::string id, file, a, b, l;
        std::getline (ss, id, ','); std::getline (ss, file, ','); std::getline (ss, a, ','); std::getline (ss, b, ','); std::getline (ss, l, ',');
        if (! songs.count (file)) { std::string err; if (! readWav (std::string (argv[2]) + "/" + file, songs[file], -1, &err)) { std::printf ("%s: %s\n", file.c_str(), err.c_str()); continue; } }
        const Signal& s = songs[file];
        const double sr = s.sampleRate;
        const size_t sa = (size_t) (std::stod (a) * sr), sb = std::min (s.samples.size(), (size_t) (std::stod (b) * sr));
        const size_t s0 = sa > (size_t) (30 * sr) ? sa - (size_t) (30 * sr) : 0, s1 = std::min (s.samples.size(), sb + (size_t) sr);
        BreathControl::Settings st; st.underDb = under;
        const double change = runDb (s.samples, sr, sa, sb, s0, s1, st);
        st.listen = true;
        const double heard = runDb (s.samples, sr, sa, sb, s0, s1, st);
        const bool found = heard > -6.0, breath = l == "1";
        (breath ? (found ? tp : fn) : (found ? fp : tn))++;
        std::printf ("%s %s %7.2f-%7.2f label %d  found %d  change %6.2f dB  listen %7.2f dB\n", id.c_str(), file.c_str(), std::stod (a), std::stod (b), breath ? 1 : 0, found ? 1 : 0, change, heard);
    }
    std::printf ("breaths found %d of %d; not-breaths taken as breath %d of %d; correct %d of %d\n", tp, tp + fn, fp, fp + tn, tp + tn, tp + tn + fp + fn);
    return 0;
}

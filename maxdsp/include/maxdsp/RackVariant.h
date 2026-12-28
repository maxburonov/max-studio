#pragma once
// Max Virtual Mix Rack (306, Lab 1.6): a switch's other positions (circuits, modes, tones) as fitted sections on top of
// the default position: H_word / H_default measured with the section's amount up (tools/vmrfit/variantfit.py), up to
// three RBJ peaks / shelves. Their gains follow the section's amount (dB x amount / the measured amount).
#include <string>
#include <vector>

namespace maxdsp
{
    struct RackVariantSec { char kind; double f0, gain, q; };   // kind: 'p' peak, 'l' low shelf, 'h' high shelf
    struct RackVariantData { const char* module; const char* control; const char* word; const char* amount; double measuredAmount; int n; RackVariantSec s[3]; };
    namespace rackvariant { std::vector<const RackVariantData*> of (const std::string& module); }

    class RackVariants
    {
    public:
        void prepare (const std::string& module, double sampleRate);
        bool empty() const { return all.empty(); }
        // a switch / amount of this module changed (true when it is one of the variants' controls)
        bool setChoice (const std::string& control, const std::string& word);
        bool setKnob (const std::string& control, double value);
        void setSectionOff (const std::string& section, bool off);
        void reset();
        float process (float x, int ch);
        double responseDb (double hz) const;
        // (2026-12-26, plugins-25) the sections made on one side (wanted: allocates) are taken on the audio side (take: does not)
        struct Biq { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] {}, z2[2] {}; };
        static constexpr int maxSections = 24;
        const std::vector<Biq>& wanted() const { return next; }
        void take (const Biq* s, int n) { next.assign (s, s + n); dirty = true; }
    private:
        std::vector<const RackVariantData*> all; double sr = 48000.0;
        std::vector<std::pair<std::string, std::string>> words;     // control -> chosen word
        std::vector<std::pair<std::string, double>> amounts;        // amount control -> value
        std::vector<std::string> off;
        std::vector<Biq> secs, next; bool dirty = false;
        void rebuild();
    };
}

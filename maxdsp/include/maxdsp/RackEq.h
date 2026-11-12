#pragma once
// Max Virtual Mix Rack (299): the EQ modules' fitted data (src/RackEqData.inc from tools/vmrfit/gen_rack_eq.py):
// each module's base response (parallel sections) and, per measured gain setting, its band (2nd-order sections).
// Knob positions between measured settings are made by the module code; this is the measured table.
#include "maxdsp/RackFilters.h"
#include <vector>

namespace maxdsp
{
    struct RackEqBandData { const char* setting; int numSos; Sos sos[3]; double testDb[6]; };
    struct RackEqModuleData { const char* name; double g0; int numPar; Sos par[3]; double testDb[6]; const RackEqBandData* bands; int numBands; };
    // (306, Lab 1.6) a band's frequency or Q knob: the knob's measured steps (Hz / Q) and what the band's fitted biquad
    // had there (centre Hz / Q, tools/vmrfit/paramfit.py); the band's measured gain sections are moved by the ratio to
    // the knob's default
    struct RackEqShapeData { const char* module; const char* control; const char* band; int isQ; int n; double knob[12]; double val[12]; double def; };
    namespace rackeq
    {
        int numShapes();
        const RackEqShapeData& shape (int i);
        int numModules();
        const RackEqModuleData& module (int i);
        const RackEqModuleData* find (const char* name);
        const double* testHz();   // 6 frequencies the testDb values are at
    }

    // one band of a rack EQ module at any knob value: the two measured settings around it run side by side and their
    // outputs are blended (the measured neighbours are close in phase, so the blend is a smooth in-between response;
    // at a measured value it is exactly that setting). prefix = the Lab's control name, e.g. "HF_Gain".
    class RackEqBand
    {
    public:
        bool set (const RackEqModuleData& m, const char* prefix, double value, double sampleRate);
        void setValue (double value);   // moves between the measured settings (no new filters)
        void setShape (double freqScale, double qScale);   // (306) moves the band in frequency / Q (no allocation)
        void reset();
        float process (float x, int ch);
        double magnitudeDb (double hz) const;
        int numMeasured() const { return (int) pts.size(); }
    private:
        struct Pt { double value; SosChain chain; };
        std::vector<Pt> pts; int lo = 0, hi = 0; double w = 0;
    };
}

#pragma once
// Max Virtual Mix Rack (299): the EQ modules' fitted data (src/RackEqData.inc from tools/vmrfit/gen_rack_eq.py):
// each module's base response (parallel sections) and, per measured gain setting, its band (2nd-order sections).
// Knob positions between measured settings are made by the module code; this is the measured table.
#include "maxdsp/RackFilters.h"

namespace maxdsp
{
    struct RackEqBandData { const char* setting; int numSos; Sos sos[2]; double testDb[6]; };
    struct RackEqModuleData { const char* name; double g0; int numPar; Sos par[3]; double testDb[6]; const RackEqBandData* bands; int numBands; };
    namespace rackeq
    {
        int numModules();
        const RackEqModuleData& module (int i);
        const RackEqModuleData* find (const char* name);
        const double* testHz();   // 6 frequencies the testDb values are at
    }
}

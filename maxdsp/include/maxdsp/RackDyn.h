#pragma once
// Max Virtual Mix Rack (299): the compressor / gate modules - CompModel or GateModel with parameters fitted per measured
// setting (tools/vmrfit/gen_rack_dyn.py -> src/RackDynData.inc). A module's parameters for any set of knob values:
//   default + sum over the moved controls of (that control's curve at its value - default),
// each control's curve linear between its measured settings (each setting was measured moving that one control).
#include "maxdsp/CompModel.h"
#include "maxdsp/GateModel.h"
#include <string>
#include <utility>
#include <vector>

namespace maxdsp
{
    struct RackDynSetting { const char* setting; double value; int numParams; double p[24]; };
    struct RackDynModule { const char* name; int isGate; int numParams; double def[24]; const RackDynSetting* settings; int numSettings; };
    namespace rackdyn
    {
        int numModules();
        const RackDynModule& module (int i);
        const RackDynModule* find (const char* name);
        // the parameter vector for knob values given as { control name as the Lab wrote it ("Attack"), value }
        std::vector<double> params (const RackDynModule& m, const std::vector<std::pair<std::string, double>>& knobs);
        CompModel::Params compParams (const std::vector<double>& v);   // compraw.cpp's order
        GateModel::Params gateParams (const std::vector<double>& v);   // gateraw.cpp's order
    }
}

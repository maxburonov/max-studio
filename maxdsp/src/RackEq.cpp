#include "maxdsp/RackEq.h"
#include <cstring>

namespace maxdsp
{
    namespace
    {
#include "RackEqData.inc"
    }
    namespace rackeq
    {
        int numModules() { return (int) (sizeof (rackEqModules) / sizeof (rackEqModules[0])); }
        const RackEqModuleData& module (int i) { return rackEqModules[i]; }
        const RackEqModuleData* find (const char* name)
        {
            for (auto& m : rackEqModules) if (std::strcmp (m.name, name) == 0) return &m;
            return nullptr;
        }
        const double* testHz() { return rackEqTestHz; }
    }
}

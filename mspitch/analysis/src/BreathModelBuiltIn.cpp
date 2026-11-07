// The breath model trained on the user's own vocals (40 songs, T9 data/voices, 2026-11-07) with
// tools/mspitch_voices train; the same as mspitch/models/breath-model.json. Regenerate both together.
#include "mspitch/analysis/Breaths.h"

namespace mspitch
{
    bool BreathModel::loadBuiltIn()
    {
        static const char* text = R"MSJSON({
 "b": 4.896685684438422,
 "format": "mspitch-breath-model",
 "mean": [
  0.19987528344671235,
  45.08023820861677,
  32.09035094108842,
  -6.122385559600906,
  3.876260063945576,
  0.2627258041175061,
  1.003390022675742,
  1.064712018140594
 ],
 "sd": [
  0.1343227586576156,
  15.632139522599974,
  15.511123270122917,
  10.017907356582581,
  2.1420437994210855,
  0.17283990796098508,
  3.957092867404111,
  4.0838652488274905
 ],
 "trainedOn": "the user's own vocals: 40 files, 4386 candidates, 1981 breath / 224 not used for training",
 "w": [
  0.45533201115405325,
  1.1179360888852938,
  -1.1364320891566384,
  -0.710297569409195,
  0.03757735031060373,
  0.8858322078013343,
  -0.5311072142449501,
  -0.3302756277486673
 ]
})MSJSON";
        return loadFromText (text);
    }
}

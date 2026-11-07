// The breath model trained on the user's own vocals (39 songs, T9 data/voices, 2026-11-07; 035 left out: a reverb return) with
// tools/mspitch_voices train; the same as mspitch/models/breath-model.json. Regenerate both together.
#include "mspitch/analysis/Breaths.h"

namespace mspitch
{
    bool BreathModel::loadBuiltIn()
    {
        static const char* text = R"MSJSON({
 "b": 4.902645015801651,
 "format": "mspitch-breath-model",
 "mean": [
  0.199146963375058,
  45.3222198748262,
  32.303390776587875,
  -5.856924723189628,
  3.9134045975892366,
  0.2656101178699577,
  1.0075683820120787,
  1.0784561891516191
 ],
 "sd": [
  0.13482974104164283,
  15.60666497782607,
  15.502265650726757,
  9.745468695101462,
  2.13668748131286,
  0.17206991260297352,
  3.9911371981000503,
  4.124076992257425
 ],
 "trainedOn": "the user's own vocals: 39 files (035 left out: a reverb return, not a voice), 4291 candidates, 1934 breath / 223 not used for training",
 "w": [
  0.44532641368226855,
  1.1240419572076819,
  -1.128402031170402,
  -0.7080097485623753,
  0.040581347262764654,
  0.8982302285354536,
  -0.5385044590410388,
  -0.33355328130471334
 ]
})MSJSON";
        return loadFromText (text);
    }
}

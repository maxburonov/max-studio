# Neural research tools for Match to Reference (2026-11-10)

- `rmvpe_run.py <wav> <out.txt>`: RMVPE pitch (rmvpe.onnx from the RVC project, MIT) through ONNX Runtime; "t hz conf" per 10 ms.
  The app's own runner is `src/Neural.h` (Neural::Rmvpe).
- `contentvec.py <wav> <out.npz>`: ContentVec / HuBERT base features (hubert_base.pt from the RVC project), inference
  written in numpy; `tof32.py` -> the binary the tool reads (VM_CV_VOCAL / VM_CV_REF). Measured: no alignment gain.
- `ptread.py`: reads a PyTorch checkpoint without running its pickle (an opcode reader that only builds plain data).
- `mkhard.py`: a "produced" version of a test take (reverb, pad, hats); `cmp_trackers.py`: trackers against the
  self-test's known pitch (truth.csv).
- `falsh.py`: steady 200 ms stretches against the song's scale (SCALE=pitch classes); `agree.py`: notes lined up with
  the same note.
The model files are not in the repository (Models / "AI models" on the drive).

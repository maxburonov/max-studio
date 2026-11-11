#pragma once
// The neural models Max Studio can use (Neural.h runs them: Neural Engine + GPU on a Mac, the CPU elsewhere).
// They are not in the app: the first use downloads them (GitHub) into <Max Studio folder>/Models, or
// ~/Library/Application Support/Max Studio/Models. Without them everything works as before (DSP).
#if MAXSTUDIO_NEURAL
 #include "Neural.h"
#endif

namespace NeuralModels
{
    struct Info { const char* file; const char* url; int64 bytes; int nFft; float compensate; bool vocals; const char* what; };

    // UVR MDX-Net vocal model (Kim_Vocal_2): vocals out, the instrumental is the mix minus them
    inline const Info vocals { "Kim_Vocal_2.onnx",
                               "https://github.com/TRvlvr/model_repo/releases/download/all_public_uvr_models/Kim_Vocal_2.onnx",
                               66759214, 7680, 1.009f, true, "the vocal / instrumental model" };

    // HT-Demucs (Meta, MIT), ONNX by hi-ogawa/demucs-onnx: the Stem Splitter's 4 stems (drums, bass, other, vocals).
    // Every model file uses the shared dft.bin next to it (its STFT weights). "Best" = the four fine-tuned
    // specialists (htdemucs_ft), each one used for its own stem: better, about 4x the time.
    #define MAXSTUDIO_DEMUCS_URL "https://github.com/hi-ogawa/demucs-onnx/releases/download/models-2026-07-11/"
    inline const Info demucsData { "dft.bin", MAXSTUDIO_DEMUCS_URL "dft.bin", 135708672, 0, 1.0f, false, "the 4-stem model's spectrum data" };
    inline const Info demucs     { "htdemucs.onnx", MAXSTUDIO_DEMUCS_URL "htdemucs.onnx", 168708913, 0, 1.0f, false, "the 4-stem model" };
    inline const Info demucsFt[4] {
        { "htdemucs_ft_drums.onnx",  MAXSTUDIO_DEMUCS_URL "htdemucs_ft_drums.onnx",  168708913, 0, 1.0f, false, "the drums model" },
        { "htdemucs_ft_bass.onnx",   MAXSTUDIO_DEMUCS_URL "htdemucs_ft_bass.onnx",   168708913, 0, 1.0f, false, "the bass model" },
        { "htdemucs_ft_other.onnx",  MAXSTUDIO_DEMUCS_URL "htdemucs_ft_other.onnx",  168708913, 0, 1.0f, false, "the other-instruments model" },
        { "htdemucs_ft_vocals.onnx", MAXSTUDIO_DEMUCS_URL "htdemucs_ft_vocals.onnx", 168708913, 0, 1.0f, false, "the vocals model" } };
    #undef MAXSTUDIO_DEMUCS_URL

    // the files a Stem Splitter run needs (best: the specialists of the wanted stems)
    inline std::vector<const Info*> stemFiles (bool best, const bool wanted[4])
    {
        std::vector<const Info*> v { &demucsData };
        if (! best) v.push_back (&demucs);
        else for (int k = 0; k < 4; ++k) if (wanted[k]) v.push_back (&demucsFt[k]);
        return v;
    }

    inline bool available()
    {
       #if MAXSTUDIO_NEURAL
        return true;
       #else
        return false;
       #endif
    }


    inline File dir()
    {
        File drive ("/Volumes/T9/Max Studio");
        auto d = drive.isDirectory() ? drive.getChildFile ("Models")
                                     : File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Max Studio").getChildFile ("Models");
        if (auto env = SystemStats::getEnvironmentVariable ("MAXSTUDIO_MODELS", {}); env.isNotEmpty()) d = File (env);
        return d;
    }

    inline File fileOf (const Info& m) { return dir().getChildFile (m.file); }
    inline bool have (const Info& m)   { auto f = fileOf (m); return f.existsAsFile() && f.getSize() == m.bytes; }

    // blocking: call it on a background thread. progress 0..1; returns false when it failed or was cancelled
    inline bool download (const Info& m, std::function<bool (float)> progress = {})
    {
        if (have (m)) return true;
        dir().createDirectory();
        auto part = dir().getChildFile (String (m.file) + ".part");
        part.deleteFile();
        auto in = URL (m.url).createInputStream (URL::InputStreamOptions (URL::ParameterHandling::inAddress)
                                                     .withConnectionTimeoutMs (20000).withNumRedirectsToFollow (8));
        if (in == nullptr) return false;
        {
            FileOutputStream out (part);
            if (! out.openedOk()) return false;
            HeapBlock<char> buf (1 << 16);
            int64 got = 0;
            for (;;)
            {
                auto n = in->read (buf, 1 << 16);
                if (n <= 0) break;
                out.write (buf, (size_t) n);
                got += n;
                if (progress && ! progress ((float) got / (float) m.bytes)) return false;
            }
            out.flush();
        }
        if (part.getSize() != m.bytes) { part.deleteFile(); return false; }
        return part.moveFileTo (fileOf (m));
    }

    inline std::atomic<bool>& neuralEngineWanted() { static std::atomic<bool> b { true }; return b; }   // set from Settings
    inline bool useNeuralEngine()
    {
       #if JUCE_MAC
        return neuralEngineWanted() && SystemStats::getEnvironmentVariable ("MAXSTUDIO_NO_ANE", {}).isEmpty();
       #else
        return false;    // (only Macs have one)
       #endif
    }

   #if MAXSTUDIO_NEURAL
    // the loaded vocal splitter, shared (one model in memory); nullptr when it is not downloaded / failed
    inline std::shared_ptr<Neural::MdxSplitter> splitter (String* error = nullptr)
    {
        static std::mutex lock;
        static std::shared_ptr<Neural::MdxSplitter> s;
        std::lock_guard<std::mutex> g (lock);
        if (s == nullptr && have (vocals))
        {
            const auto path = fileOf (vocals).getFullPathName().toStdString();
            auto load = [&] (bool ane) -> std::shared_ptr<Neural::MdxSplitter>
            {
                auto n = std::make_shared<Neural::MdxSplitter>();
                if (n->load (path, vocals.nFft, vocals.compensate, vocals.vocals, ane)) return n;
                if (error != nullptr) *error = n->model.error;
                return {};
            };
            if (! useNeuralEngine()) s = load (false);
            else
            {
                // the Neural Engine is not always the faster one for this model: the first time, one piece is
                // timed on both and the faster is kept (remembered; Settings > Performance > Use the Neural Engine)
                auto choice = Settings::get().getValue ("neural.mdxDevice", {});
                if (choice == "cpu") s = load (false);
                else if (choice == "ane") s = load (true);
                else
                {
                    auto ane = load (true), cpu = load (false);
                    auto timeIt = [] (Neural::MdxSplitter& m)
                    {
                        std::vector<float> x ((size_t) (m.hop * (m.dimT - 1)), 0.001f), a, b, c, d;
                        m.split (x, x, a, b, c, d);                                   // (first run: compiling)
                        auto t0 = Time::getMillisecondCounterHiRes();
                        m.split (x, x, a, b, c, d);
                        return Time::getMillisecondCounterHiRes() - t0;
                    };
                    const double tA = ane != nullptr ? timeIt (*ane) : 1.0e9, tC = cpu != nullptr ? timeIt (*cpu) : 1.0e9;
                    s = tA <= tC ? ane : cpu;
                    if (s != nullptr)
                    {
                        Settings::get().setValue ("neural.mdxDevice", tA <= tC ? "ane" : "cpu");
                        Settings::get().setValue ("neural.mdxTimes", String (tA, 0) + " ms Neural Engine / " + String (tC, 0) + " ms CPU");
                        Settings::get().saveIfNeeded();
                    }
                }
            }
        }
        return s;
    }
    // one split at a time (the model is not shared between threads)
    inline std::mutex& runLock() { static std::mutex m; return m; }
   #endif

   #if MAXSTUDIO_NEURAL
    // HT-Demucs: loaded for one Stem Splitter run (one model in memory at a time; ~0.5-1 GB while it works).
    // The first time, one segment is timed on the CPU and on the Neural Engine + GPU and the faster is kept.
    inline std::shared_ptr<Neural::DemucsSplitter> loadDemucs (const Info& m, String* error = nullptr,
                                                               std::function<void (const String&)> step = {})
    {
        if (! have (m) || ! have (demucsData)) { if (error != nullptr) *error = "the model is not downloaded"; return {}; }
        const auto path = fileOf (m).getFullPathName().toStdString();
        auto load = [&] (bool ane) -> std::shared_ptr<Neural::DemucsSplitter>
        {
            auto d = std::make_shared<Neural::DemucsSplitter>();
            if (d->load (path, ane)) return d;
            if (error != nullptr) *error = d->model.error;
            return {};
        };
        if (! useNeuralEngine()) return load (false);
        auto choice = Settings::get().getValue ("neural.demucsDevice", {});
        if (choice == "cpu") return load (false);
        if (choice == "ane") { if (auto d = load (true)) return d; return load (false); }

        if (step) step ("Finding the faster of CPU and Neural Engine (only the first time)");
        // a test segment (a chord over a beat, so every stem has something); the Neural Engine is used only when it
        // gives the same stems as the CPU (CoreML can also run a model and return wrong numbers without an error)
        std::vector<float> x ((size_t) 2 * Neural::DemucsSplitter::segment);
        for (int i = 0; i < Neural::DemucsSplitter::segment; ++i)
        {
            const double t = i / 44100.0, ph = std::fmod (t, 0.5);
            const double y = 0.3 * std::sin (6.2832 * 55 * t) + 0.6 * std::exp (-ph * 25) * std::sin (6.2832 * 60 * ph)
                           + 0.1 * (std::sin (6.2832 * 261.6 * t) + std::sin (6.2832 * 329.6 * t) + std::sin (6.2832 * 392 * t));
            x[(size_t) i] = x[(size_t) (Neural::DemucsSplitter::segment + i)] = (float) y;
        }
        auto timeIt = [&x] (Neural::DemucsSplitter& d, std::vector<float>& y)
        {
            auto in = x;
            if (! d.runSegment (in, y)) return 1.0e9;                         // (first run: compiling)
            in = x;
            auto t0 = Time::getMillisecondCounterHiRes();
            if (! d.runSegment (in, y)) return 1.0e9;
            return Time::getMillisecondCounterHiRes() - t0;
        };
        double tA = 1.0e9, tC = 1.0e9;
        std::vector<float> yA, yC;
        std::shared_ptr<Neural::DemucsSplitter> best;
        if (auto c = load (false)) { tC = timeIt (*c, yC); if (tC < 1.0e9) best = c; }
        if (auto a = load (true))
        {
            tA = timeIt (*a, yA);
            double diff = 0, ref = 0;
            for (size_t i = 0; i < yA.size() && i < yC.size(); ++i) { diff += (double) (yA[i] - yC[i]) * (yA[i] - yC[i]); ref += (double) yC[i] * yC[i]; }
            const bool same = best == nullptr || (yA.size() == yC.size() && diff <= 0.01 * ref);
            if (! same) tA = 1.0e9;                                            // wrong numbers: not used
            if (tA < tC) best = a;
        }
        if (best != nullptr)
        {
            Settings::get().setValue ("neural.demucsDevice", tA <= tC ? "ane" : "cpu");
            Settings::get().setValue ("neural.demucsTimes", String (tA, 0) + " ms Neural Engine / " + String (tC, 0) + " ms CPU per 7.8 s");
            Settings::get().saveIfNeeded();
        }
        return best;
    }

    inline String demucsDevice()
    {
        auto c = Settings::get().getValue ("neural.demucsDevice", {});
        return c == "cpu" ? String ("CPU") : c == "ane" ? String ("Neural Engine") : (useNeuralEngine() ? String ("Neural Engine") : String ("CPU"));
    }

    // stereo 44.1 kHz -> the wanted stems (out[k * 2 + ch], k: drums, bass, other, vocals). best: the specialists.
    // step: what is happening now (for the progress panel). false when cancelled or failed (error says why).
    inline bool separateStems (const std::vector<float>& L, const std::vector<float>& R, const bool wanted[4], bool best,
                               std::vector<float> out[8], std::function<bool (float)> progress, String& error,
                               std::function<void (const String&)> step = {})
    {
        std::lock_guard<std::mutex> g (runLock());
        std::vector<int> passes;                 // -1: the one 4-stem model; k: the specialist of stem k
        if (! best) passes.push_back (-1);
        else for (int k = 0; k < 4; ++k) if (wanted[k]) passes.push_back (k);
        for (size_t p = 0; p < passes.size(); ++p)
        {
            const int k = passes[p];
            const Info& m = k < 0 ? demucs : demucsFt[k];
            if (step) step ("Loading " + String (m.what));
            auto d = loadDemucs (m, &error, step);
            if (d == nullptr) { if (error.isEmpty()) error = "the model could not be loaded"; return false; }
            bool w[4] = { false, false, false, false };
            for (int j = 0; j < 4; ++j) w[j] = k < 0 ? wanted[j] : j == k;
            std::vector<float> got[8];
            const String what = k < 0 ? String ("Separating the stems") : "Separating " + String (Neural::DemucsSplitter::stemName (k)).toLowerCase();
            auto prog = [&] (float f)
            {
                if (step) step (what + " on the " + (d->model.device == "CPU" ? String ("CPU") : String ("Neural Engine")));
                return ! progress || progress (((float) p + f) / (float) passes.size());
            };
            bool ok = d->separate (L, R, w, got, prog);
            if (! ok && d->model.device != "CPU" && d->model.error.size() > 0)
            {
                // the Neural Engine could not run it: the CPU from now on
                Settings::get().setValue ("neural.demucsDevice", "cpu"); Settings::get().saveIfNeeded();
                d.reset();
                d = loadDemucs (m, &error, step);
                ok = d != nullptr && d->separate (L, R, w, got, prog);
            }
            if (! ok) { if (error.isEmpty() && d != nullptr) error = d->model.error; return false; }
            for (int j = 0; j < 8; ++j) if (w[j / 2]) out[j] = std::move (got[j]);
        }
        return true;
    }
   #else
    inline String demucsDevice() { return "CPU"; }
    inline bool separateStems (const std::vector<float>&, const std::vector<float>&, const bool*, bool, std::vector<float>*,
                               std::function<bool (float)>, String& error, std::function<void (const String&)> = {})
    { error = "this build has no ONNX Runtime"; return false; }
   #endif

    inline String device()
    {
       #if MAXSTUDIO_NEURAL && JUCE_MAC
        if (useNeuralEngine()) return "Neural Engine";
       #endif
        return "CPU";
    }
    // where the vocal splitter runs (after its first use picked the faster)
    inline String splitterDevice()
    {
        auto c = Settings::get().getValue ("neural.mdxDevice", {});
        return c == "cpu" ? String ("CPU") : c == "ane" ? String ("Neural Engine") : device();
    }

    // Basic Pitch (Spotify, Apache 2.0; 230 KB, inside the app): audio -> notes, also chords (polyphonic)
    inline bool haveNotes()
    {
       #if MAXSTUDIO_NEURAL
        int size = 0;
        return MaxStudioData::getNamedResource ("BasicPitch_onnx", size) != nullptr;
       #else
        return false;
       #endif
    }

    // RMVPE (the RVC project's pitch model, MIT; hosted by the RVC project on Hugging Face): the reference's pitch for
    // Match to Reference. Looked for in Models, then in <Max Studio folder>/AI models (where the user put it, 2026-11-10)
    inline const Info rmvpe { "rmvpe.onnx", "https://huggingface.co/lj1995/VoiceConversionWebUI/resolve/main/rmvpe.onnx",
                              361688443, 0, 1.0f, false, "the vocal pitch model (RMVPE)" };
    inline File rmvpeFile()
    {
        if (have (rmvpe)) return fileOf (rmvpe);
        for (auto d : { File ("/Volumes/T9/Max Studio/AI models"), dir().getSiblingFile ("AI models") })
            if (auto f = d.getChildFile (rmvpe.file); f.existsAsFile() && f.getSize() == rmvpe.bytes) return f;
        return {};
    }

    // mono audio at any rate -> 16 kHz: a windowed-sinc low-pass at 7.2 kHz (63 taps at the source rate), then linear steps
    inline std::vector<float> to16k (const std::vector<float>& a, double rate)
    {
        std::vector<float> lp (a.size());
        {
            const double fc = 7200.0 / rate;
            const int half = (int) std::ceil (31.0 * rate / 48000.0);
            std::vector<float> h ((size_t) (2 * half + 1));
            double sum = 0;
            for (int i = -half; i <= half; ++i)
            {
                const double sinc = i == 0 ? 2.0 * fc : std::sin (2.0 * MathConstants<double>::pi * fc * i) / (MathConstants<double>::pi * i);
                const double w = 0.42 + 0.5 * std::cos (MathConstants<double>::pi * i / half) + 0.08 * std::cos (2.0 * MathConstants<double>::pi * i / half);
                h[(size_t) (i + half)] = (float) (sinc * w); sum += sinc * w;
            }
            for (auto& x : h) x = (float) (x / sum);
            for (size_t i = 0; i < a.size(); ++i)
            {
                float acc = 0;
                for (int k = -half; k <= half; ++k)
                {
                    const long j = (long) i + k;
                    if (j >= 0 && j < (long) a.size()) acc += h[(size_t) (k + half)] * a[(size_t) j];
                }
                lp[i] = acc;
            }
        }
        const double step = rate / (double) 16000.0;
        std::vector<float> x ((size_t) ((double) lp.size() / step));
        for (size_t i = 0; i < x.size(); ++i)
        {
            auto p = (double) i * step; auto k = (size_t) p; auto fr = (float) (p - (double) k);
            x[i] = lp[k] + fr * (lp[std::min (k + 1, lp.size() - 1)] - lp[k]);
        }
        return x;
    }

    // mono audio at any rate -> the voice's pitch, Hz per 10 ms (0 = unvoiced), and the model's confidence (0..1) when
    // asked for. false when there is no model.
    inline bool vocalPitch (const std::vector<float>& a, double rate, std::vector<double>& hz, std::function<bool (float)> progress = {},
                            std::vector<double>* confidence = nullptr)
    {
       #if MAXSTUDIO_NEURAL
        static std::mutex lock;
        static std::shared_ptr<Neural::Rmvpe> model;
        std::lock_guard<std::mutex> g (lock);
        if (model == nullptr)
        {
            auto f = rmvpeFile();
            if (! f.existsAsFile()) return false;
            auto m = std::make_shared<Neural::Rmvpe>();
            if (! m->load (f.getFullPathName().toStdString(), useNeuralEngine()) && ! m->load (f.getFullPathName().toStdString(), false)) return false;
            model = m;
        }
        const auto x = to16k (a, rate);
        std::vector<float> f0, conf;
        if (! model->pitch (x, f0, conf, progress)) return false;
        hz.assign (f0.begin(), f0.end());
        if (confidence != nullptr) confidence->assign (conf.begin(), conf.end());
        return true;
       #else
        (void) a; (void) rate; (void) hz; (void) progress; (void) confidence;
        return false;
       #endif
    }

    // ContentVec (the RVC project's content model, MIT): what is sung per 20 ms, for Max Rebuild. The two ONNX files are
    // made from hubert_base.pt by maxdsp/tools/vocalmatch/neural/cv_onnx.py; looked for in Models, then in
    // <Max Studio folder>/AI models.
    inline File contentVecFile (const char* name)
    {
        for (auto d : { dir(), File ("/Volumes/T9/Max Studio/AI models"), dir().getSiblingFile ("AI models") })
            if (auto f = d.getChildFile (name); f.existsAsFile() && f.getSize() > 0) return f;
        return {};
    }
    inline bool haveContentVec() { return contentVecFile ("contentvec_l9.onnx").existsAsFile() && contentVecFile ("contentvec_stats.onnx").existsAsFile(); }

    // mono audio at any rate -> rows x 768 features (20 ms per row). false when there is no model (or cancelled)
    inline bool contentFeatures (const std::vector<float>& a, double rate, std::vector<float>& data, int& rows, std::function<bool (float)> progress = {})
    {
       #if MAXSTUDIO_NEURAL
        static std::mutex lock;
        static std::shared_ptr<Neural::ContentVec> model;
        std::lock_guard<std::mutex> g (lock);
        if (model == nullptr)
        {
            auto f = contentVecFile ("contentvec_l9.onnx"), st = contentVecFile ("contentvec_stats.onnx");
            if (! f.existsAsFile() || ! st.existsAsFile()) return false;
            auto m = std::make_shared<Neural::ContentVec>();
            if (! m->load (f.getFullPathName().toStdString(), st.getFullPathName().toStdString(), useNeuralEngine())
                && ! m->load (f.getFullPathName().toStdString(), st.getFullPathName().toStdString(), false)) return false;
            model = m;
        }
        return model->features (to16k (a, rate), data, rows, progress);
       #else
        (void) a; (void) rate; (void) data; (void) rows; (void) progress;
        return false;
       #endif
    }

    struct NoteOut { double start, len; int pitch, vel; };

    // mono audio at any rate -> notes (seconds from the start of the audio). monophonic: one note at a time
    // (a voice, a bass line): where notes overlap the louder one stays. false when no model.
    // why the last audio-to-MIDI run failed (empty when it worked) - shown by the self-test and the status line
    inline String& notesError() { static String e; return e; }

    inline bool notes (const std::vector<float>& a, double rate, bool monophonic, std::vector<NoteOut>& out,
                       std::function<bool (float)> progress = {})
    {
       #if MAXSTUDIO_NEURAL
        static std::mutex lock;
        static std::shared_ptr<Neural::BasicPitch> bp;
        static bool onCpu = false;              // (302) the Neural Engine load / run failed once: the CPU from then on
        std::lock_guard<std::mutex> g (lock);
        notesError() = {};
        auto open = [&] (bool neural) -> bool
        {
            int size = 0;
            auto* data = MaxStudioData::getNamedResource ("BasicPitch_onnx", size);
            if (data == nullptr) { notesError() = "the model is not in this build"; return false; }
            auto f = dir().getChildFile ("BasicPitch.onnx");
            if (! f.existsAsFile() || f.getSize() != size) { dir().createDirectory(); f.replaceWithData (data, (size_t) size); }
            auto n = std::make_shared<Neural::BasicPitch>();
            if (! n->load (f.getFullPathName().toStdString(), neural))
            {
                notesError() = String ("load on the ") + (neural ? "Neural Engine" : "CPU") + ": " + String (n->model.error);
                return false;
            }
            bp = n;
            return true;
        };
        if (bp == nullptr && ! open (useNeuralEngine() && ! onCpu))
        {
            if (! useNeuralEngine() || onCpu) return false;
            const auto first = notesError();
            onCpu = true;
            if (! open (false)) { notesError() = first + "; " + notesError(); return false; }
        }
        // -> 22050 Hz (linear; the model looks at pitch, not at the top octave)
        const double step = rate / (double) Neural::BasicPitch::sr;
        std::vector<float> x ((size_t) ((double) a.size() / step));
        for (size_t i = 0; i < x.size(); ++i)
        {
            auto p = (double) i * step; auto k = (size_t) p; auto fr = (float) (p - (double) k);
            x[i] = a[k] + fr * (a[std::min (k + 1, a.size() - 1)] - a[k]);
        }
        std::vector<Neural::BasicPitch::Note> got;
        if (! bp->notes (x, got, progress))
        {
            if (bp->model.error.empty()) return false;                     // stopped by the user (progress said no)
            String why = "run: " + String (bp->model.error);
            if (! onCpu && useNeuralEngine())                              // once more on the CPU
            {
                onCpu = true; bp = nullptr;
                if (open (false) && bp->notes (x, got, progress)) why = {};
                else why << "; on the CPU: " << (bp != nullptr ? String (bp->model.error) : notesError());
            }
            if (why.isNotEmpty()) { notesError() = why; return false; }
        }
        out.clear();
        for (auto& n : got) out.push_back ({ n.start, n.len, n.pitch, jlimit (1, 127, (int) std::round (n.amp * 127.0f)) });
        if (monophonic && ! out.empty())
        {
            // loudest first; a note is kept only where nothing louder is already sounding
            std::vector<NoteOut> byAmp = out, kept;
            std::stable_sort (byAmp.begin(), byAmp.end(), [] (const NoteOut& p, const NoteOut& q) { return p.vel > q.vel; });
            for (auto& n : byAmp)
            {
                bool clash = false;
                for (auto& k : kept)
                    if (n.start < k.start + k.len - 0.03 && k.start < n.start + n.len - 0.03) { clash = true; break; }
                if (! clash) kept.push_back (n);
            }
            std::sort (kept.begin(), kept.end(), [] (const NoteOut& p, const NoteOut& q) { return p.start < q.start; });
            out = kept;
        }
        return true;
       #else
        (void) a; (void) rate; (void) monophonic; (void) out; (void) progress;
        return false;
       #endif
    }

    // stereo 44.1 kHz -> vocals + instrumental. false when no model (or cancelled)
    inline bool split (const std::vector<float>& L, const std::vector<float>& R,
                       std::vector<float>& vL, std::vector<float>& vR, std::vector<float>& iL, std::vector<float>& iR,
                       std::function<bool (float)> progress = {})
    {
       #if MAXSTUDIO_NEURAL
        auto s = splitter();
        if (s == nullptr) return false;
        std::lock_guard<std::mutex> g (runLock());
        return s->split (L, R, vL, vR, iL, iR, progress);
       #else
        (void) L; (void) R; (void) vL; (void) vR; (void) iL; (void) iR; (void) progress;
        return false;
       #endif
    }

    // a file's audio between two times, as stereo at 44.1 kHz (linear resampling)
    inline bool readStereo (const File& f, double offsetSec, double lengthSec, double speed,
                            std::vector<float>& L, std::vector<float>& R, double rate = 44100.0)
    {
        AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr) return false;
        const double sr = r->sampleRate, step = sr * speed / rate;
        const int64 s0 = (int64) (offsetSec * speed * sr);
        const int64 sn = std::min<int64> ((int64) (lengthSec * speed * sr) + 2, r->lengthInSamples - s0);
        if (sn <= 2) return false;
        AudioBuffer<float> buf (2, (int) sn);
        r->read (&buf, 0, (int) sn, s0, true, true);
        if (r->numChannels < 2) buf.copyFrom (1, 0, buf, 0, 0, (int) sn);
        // going down in rate (e.g. 48 kHz to 22.05 kHz): a 4th-order low-pass under the new Nyquist first,
        // else everything above it folds back as aliases (linear interpolation alone does not filter)
        if (step > 1.0001)
        {
            const double fc = 0.45 * sr / step;
            for (int c = 0; c < 2; ++c)
                for (double q : { 0.5412, 1.3066 })
                {
                    IIRFilter flt; flt.setCoefficients (IIRCoefficients::makeLowPass (sr, fc, q));
                    flt.processSamples (buf.getWritePointer (c), (int) sn);
                }
        }
        const auto n = (size_t) ((double) (sn - 1) / step);
        L.resize (n); R.resize (n);
        auto* a = buf.getReadPointer (0); auto* b = buf.getReadPointer (1);
        for (size_t o = 0; o < n; ++o)
        {
            auto p = (double) o * step; auto i = (int) p; auto fr = (float) (p - i);
            auto j = std::min (i + 1, (int) sn - 1);
            L[o] = a[i] + fr * (a[j] - a[i]); R[o] = b[i] + fr * (b[j] - b[i]);
        }
        return true;
    }
}

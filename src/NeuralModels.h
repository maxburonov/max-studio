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
                               66759214, 7680, 1.009f, true, "Vocal / instrumental split (MDX-Net)" };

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

    struct NoteOut { double start, len; int pitch, vel; };

    // mono audio at any rate -> notes (seconds from the start of the audio). monophonic: one note at a time
    // (a voice, a bass line): where notes overlap the louder one stays. false when no model.
    inline bool notes (const std::vector<float>& a, double rate, bool monophonic, std::vector<NoteOut>& out,
                       std::function<bool (float)> progress = {})
    {
       #if MAXSTUDIO_NEURAL
        static std::mutex lock;
        static std::shared_ptr<Neural::BasicPitch> bp;
        std::lock_guard<std::mutex> g (lock);
        if (bp == nullptr)
        {
            int size = 0;
            auto* data = MaxStudioData::getNamedResource ("BasicPitch_onnx", size);
            if (data == nullptr) return false;
            auto f = dir().getChildFile ("BasicPitch.onnx");
            if (! f.existsAsFile() || f.getSize() != size) { dir().createDirectory(); f.replaceWithData (data, (size_t) size); }
            auto n = std::make_shared<Neural::BasicPitch>();
            if (! n->load (f.getFullPathName().toStdString(), useNeuralEngine())) return false;
            bp = n;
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
        if (! bp->notes (x, got, progress)) return false;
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

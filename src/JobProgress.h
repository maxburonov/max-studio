#pragma once
// included from Main.cpp

//==============================================================================
// "What is happening": every wait in Max Studio shows a small panel (like Logic's progress windows), in the
// middle of the main window: what is being done, the current step, a bar (or a moving stripe when the length is not
// known), the time left, and Cancel where the job can stop. Several jobs stack. Thread-safe: a job is started,
// updated and finished from any thread; the panel follows on the screen.
namespace Jobs
{
    struct Job
    {
        int id = 0;
        String title, detail;
        float progress = -1.0f;                 // 0..1, or < 0: no length known (a moving stripe)
        double started = 0;
        bool cancellable = false;
        std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>> (false);
        bool corner = false;                    // the user goes on working: the panel stands in the corner, not in the middle
        std::shared_ptr<Component::SafePointer<Component>> window;      // the job's own window: no panel while it is open
    };

    struct Registry
    {
        std::mutex lock;
        std::vector<Job> jobs;
        int nextId = 1;
        std::atomic<int> version { 0 };
        static Registry& get() { static Registry r; return r; }
    };

    // the job the current background thread works for (runInBackground sets it), so deep code can report progress
    inline thread_local int currentJob = 0;

    inline int start (const String& title, const String& detail = {}, bool cancellable = false)
    {
        auto& r = Registry::get();
        std::lock_guard<std::mutex> g (r.lock);
        Job j; j.id = r.nextId++; j.title = title; j.detail = detail; j.cancellable = cancellable;
        j.started = Time::getMillisecondCounterHiRes();
        r.jobs.push_back (j);
        ++r.version;
        return j.id;
    }

    // (2026-12-26, render-settings-39) a job that does not hold the screen; `window` = its own progress window (message thread)
    inline void inBackground (int id, Component* window = nullptr)
    {
        auto& r = Registry::get();
        std::lock_guard<std::mutex> g (r.lock);
        for (auto& j : r.jobs)
            if (j.id == id) { j.corner = true; if (window != nullptr) j.window = std::make_shared<Component::SafePointer<Component>> (window); }
        ++r.version;
    }

    // progress < 0 keeps the moving stripe; an empty detail keeps the old one
    inline void update (int id, float progress, const String& detail = {})
    {
        auto& r = Registry::get();
        std::lock_guard<std::mutex> g (r.lock);
        for (auto& j : r.jobs)
            if (j.id == id) { j.progress = progress < 0 ? -1.0f : jlimit (0.0f, 1.0f, progress); if (detail.isNotEmpty()) j.detail = detail; }
        ++r.version;
    }
    inline void updateCurrent (float progress, const String& detail = {}) { if (currentJob != 0) update (currentJob, progress, detail); }

    inline void finish (int id)
    {
        auto& r = Registry::get();
        std::lock_guard<std::mutex> g (r.lock);
        r.jobs.erase (std::remove_if (r.jobs.begin(), r.jobs.end(), [id] (const Job& j) { return j.id == id; }), r.jobs.end());
        ++r.version;
    }

    // (2026-12-26, code-18) quitting: every job counts as cancelled, and the threads at work are waited for (true: none is left)
    inline std::atomic<bool> quitting { false };
    inline std::atomic<int> threadsAtWork { 0 };
    struct Running { Running() { ++threadsAtWork; } ~Running() { --threadsAtWork; } JUCE_DECLARE_NON_COPYABLE (Running) };
    inline bool stopAll (int timeoutMs)
    {
        quitting = true;
        { auto& r = Registry::get(); std::lock_guard<std::mutex> g (r.lock); for (auto& j : r.jobs) j.cancelled->store (true); }
        for (const auto until = Time::getMillisecondCounter() + (uint32) timeoutMs; threadsAtWork.load() > 0 && Time::getMillisecondCounter() < until;) Thread::sleep (5);
        return threadsAtWork.load() == 0;
    }

    inline bool isCancelled (int id)
    {
        if (quitting.load()) return true;
        auto& r = Registry::get();
        std::lock_guard<std::mutex> g (r.lock);
        for (auto& j : r.jobs) if (j.id == id) return j.cancelled->load();
        return false;
    }
    inline void setCancellable (int id, bool c)
    {
        auto& r = Registry::get();
        std::lock_guard<std::mutex> g (r.lock);
        for (auto& j : r.jobs) if (j.id == id) j.cancellable = c;
        ++r.version;
    }
    inline bool currentCancelled() { return currentJob != 0 && isCancelled (currentJob); }

    inline std::vector<Job> snapshot()
    {
        auto& r = Registry::get();
        std::lock_guard<std::mutex> g (r.lock);
        return r.jobs;
    }

    // RAII for jobs run on the message thread or a thread of its own
    struct Scoped
    {
        int id;
        int before = 0;                          // (2026-12-26, design-11) deep code (a render) finds the panel that is open already
        Scoped (const String& title, const String& detail = {}, bool cancellable = false) : id (start (title, detail, cancellable)), before (currentJob) { currentJob = id; }
        ~Scoped() { currentJob = before; finish (id); }
        JUCE_DECLARE_NON_COPYABLE (Scoped)
        void set (float p, const String& d = {}) const { update (id, p, d); }
        bool cancelled() const { return isCancelled (id); }
    };

    //==========================================================================
    // the panels, drawn over the main window (only the panels take the mouse)
    class Overlay : public Component, private Timer
    {
    public:
        Overlay() { setInterceptsMouseClicks (true, false); startTimerHz (30); shown() = this; }
        ~Overlay() override { if (shown() == this) shown() = nullptr; }
        static Overlay*& shown() { static Overlay* o = nullptr; return o; }        // (the one of the main window)
        void inputAttemptWhenModal() override {}                                   // (a render holds the screen: clicks beside the panel do nothing)

        bool hitTest (int x, int y) override
        {
            for (auto& b : boxes) if (b.area.contains (x, y)) return true;
            return false;
        }

        void paint (Graphics& g) override
        {
            for (auto& b : boxes)
            {
                auto r = b.area.toFloat();
                // a soft shadow, the dark glass card
                for (int i = 6; i > 0; --i)
                {
                    g.setColour (Colours::black.withAlpha (0.035f * (float) i));
                    g.fillRoundedRectangle (r.expanded ((float) (7 - i)).translated (0, 3.0f), 12.0f);
                }
                g.setColour (Colour (0xf2232529)); g.fillRoundedRectangle (r, 10.0f);
                g.setColour (Colours::white.withAlpha (0.10f)); g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);

                auto in = b.area.reduced (16, 12);
                auto top = in.removeFromTop (18);
                g.setColour (Colours::white.withAlpha (0.94f)); g.setFont (FontOptions (UI::fs (13.0f), Font::bold));
                auto right = top.removeFromRight (120);
                g.drawText (b.job.title, top, Justification::centredLeft, true);
                g.setColour (Colours::white.withAlpha (0.55f)); g.setFont (FontOptions (UI::fs (11.0f)));
                g.drawText (timeText (b.job), right, Justification::centredRight, true);
                in.removeFromTop (8);
                auto barRow = in.removeFromTop (8);
                if (b.job.cancellable) barRow.removeFromRight (86);
                auto bar = barRow.toFloat();
                g.setColour (Colours::white.withAlpha (0.10f)); g.fillRoundedRectangle (bar, 4.0f);
                g.setColour (Colour (0xff3a86ff));
                if (b.job.progress >= 0)
                    g.fillRoundedRectangle (bar.withWidth (jmax (8.0f, bar.getWidth() * b.job.progress)), 4.0f);
                else
                {
                    // no length known: a stripe sweeping across
                    auto t = (float) std::fmod (Time::getMillisecondCounterHiRes() / 1400.0, 1.0);
                    auto w = bar.getWidth() * 0.28f, x = bar.getX() - w + (bar.getWidth() + w) * t;
                    Graphics::ScopedSaveState s (g);
                    g.reduceClipRegion (bar.toNearestInt());
                    g.fillRoundedRectangle (Rectangle<float> (x, bar.getY(), w, bar.getHeight()), 4.0f);
                }
                in.removeFromTop (7);
                g.setColour (Colours::white.withAlpha (0.62f)); g.setFont (FontOptions (UI::fs (11.0f)));
                g.drawText (b.job.detail, in.removeFromTop (16), Justification::centredLeft, true);
                if (b.job.cancellable)
                {
                    auto cr = b.cancel.toFloat();
                    const bool stop = b.job.cancelled->load();
                    g.setColour (Colours::white.withAlpha (stop ? 0.05f : (b.cancel.contains (getMouseXYRelative()) ? 0.20f : 0.12f)));
                    g.fillRoundedRectangle (cr, 6.0f);
                    g.setColour (Colours::white.withAlpha (stop ? 0.4f : 0.9f)); g.setFont (FontOptions (UI::fs (11.5f)));
                    g.drawText (stop ? "Stopping" : "Cancel", b.cancel, Justification::centred);
                }
            }
        }

        void mouseDown (const MouseEvent& e) override
        {
            for (auto& b : boxes)
                if (b.job.cancellable && b.cancel.contains (e.getPosition())) { *b.job.cancelled = true; repaint(); }
        }
        void mouseMove (const MouseEvent&) override { repaintBoxes(); }
        void mouseExit (const MouseEvent&) override { repaintBoxes(); }

        int count() const { return (int) boxes.size(); }
        int topInset = 64;            // under the control bar

        // before a wait that holds the screen (opening a project, freezing): draw the panel right now
        void refreshNow()
        {
            seenVersion = -1;
            timerCallback();
            if (auto* peer = getPeer()) peer->performAnyPendingRepaintsNow();
        }

    private:
        struct Box { Job job; Rectangle<int> area, cancel; };
        std::vector<Box> boxes;
        int seenVersion = -1;
        // (2026-12-26, render-settings-23) only the panels: it is see-through, so everything under it was drawn again 30 times a second
        void repaintBoxes() { for (auto& b : boxes) repaint (b.area.expanded (8).withTrimmedBottom (-4)); }

        static String timeText (const Job& j)
        {
            auto el = (Time::getMillisecondCounterHiRes() - j.started) / 1000.0;
            auto mmss = [] (double s) { auto t = (int) std::round (s); return String::formatted ("%d:%02d", t / 60, t % 60); };
            if (j.progress > 0.03f && j.progress < 1.0f && el > 2.0) return mmss (el / j.progress - el) + " left";
            if (j.progress >= 0) return String ((int) std::round (j.progress * 100.0f)) + "%";
            return mmss (el);
        }

        void timerCallback() override
        {
            auto& r = Registry::get();
            const auto v = r.version.load();
            const bool animating = std::any_of (boxes.begin(), boxes.end(), [] (const Box& b) { return b.job.progress < 0 || b.job.progress > 0; });
            if (v == seenVersion && ! animating) return;
            seenVersion = v;
            auto jobs = snapshot();
            repaintBoxes();                       // (where they were)
            boxes.clear();
            const int w = jmin (460, getWidth() - 40), h = 78, gap = 8;
            // in the middle of the window (several jobs: the stack is centred), never over the control bar
            // (2026-12-26, render-settings-39) ... those that hold the screen; the others stack up from the bottom right corner
            jobs.erase (std::remove_if (jobs.begin(), jobs.end(), [] (const Job& j) { return j.window != nullptr && *j.window != nullptr && (*j.window)->isShowing(); }), jobs.end());
            const int holding = (int) std::count_if (jobs.begin(), jobs.end(), [] (const Job& j) { return ! j.corner; });
            const int stackH = holding * (h + gap) - gap;
            int y = jmax (topInset, (getHeight() - stackH) / 2), low = getHeight() - 16 - h;
            for (auto& j : jobs)
            {
                Box b; b.job = j;
                b.area = Rectangle<int> ((getWidth() - w) / 2, y, w, h);
                if (j.corner) { b.area.setPosition (getWidth() - 16 - w, jmax (topInset, low)); low -= h + gap; }
                b.cancel = Rectangle<int> (b.area.getRight() - 16 - 78, b.area.getY() + 32, 78, 24);
                boxes.push_back (b);
                if (! j.corner) y += h + gap;
            }
            setVisible (! boxes.empty());
            if (! boxes.empty()) toFront (false);
            repaintBoxes();
        }
    };
}

#pragma once
#include "Common.h"

//==============================================================================
// Generic editor for Tracktion built-in plugins (they have no GUI of their own)
struct InternalPluginEditor : public te::Plugin::EditorComponent
{
    InternalPluginEditor (te::Plugin& p) : plugin (p)
    {
        for (auto param : plugin.getAutomatableParameters())
        {
            auto* row = rows.add (new Row (*param));
            addAndMakeVisible (row);
        }
        setSize (380, jmax (60, rows.size() * 34 + 16));
    }

    bool allowWindowResizing() override                 { return true; }
    ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    void paint (Graphics& g) override { g.fillAll (P().bg1); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        for (auto* row : rows)
            row->setBounds (r.removeFromTop (34));
    }

    struct Row : public Component, private te::AutomatableParameter::Listener
    {
        Row (te::AutomatableParameter& p) : param (p)
        {
            addAndMakeVisible (label);
            addAndMakeVisible (slider);
            label.setText (param.getParameterName(), dontSendNotification);
            label.setColour (Label::textColourId, P().text2);
            auto range = param.getValueRange();
            slider.setSliderStyle (Slider::LinearHorizontal);
            slider.setTextBoxStyle (Slider::TextBoxRight, false, 70, 20);
            slider.setRange (range.getStart(), range.getEnd(), 0.0);
            slider.setValue (param.getCurrentValue(), dontSendNotification);
            slider.onValueChange = [this] { param.setParameter ((float) slider.getValue(), sendNotification); };
            slider.textFromValueFunction = [this] (double) { return param.getCurrentValueAsString(); };
            param.addListener (this);
        }
        ~Row() override { param.removeListener (this); }
        void resized() override
        {
            auto r = getLocalBounds();
            label.setBounds (r.removeFromLeft (130));
            slider.setBounds (r);
        }
        void curveHasChanged (te::AutomatableParameter&) override {}
        void currentValueChanged (te::AutomatableParameter&) override
        {
            slider.setValue (param.getCurrentValue(), dontSendNotification);
        }
        te::AutomatableParameter& param;
        Label label;
        Slider slider;
    };

    te::Plugin& plugin;
    OwnedArray<Row> rows;
};

//==============================================================================
// Strip on top of every plugin window: Side Chain source (one click, any track)
// and Bypass. The plugin's own editor sits below it.
class PluginFrame : public Component
{
public:
    static constexpr int headerH = 30;

    PluginFrame (te::Plugin& p, Component& ed) : plugin (p), editor (ed)
    {
        addAndMakeVisible (editor);
        addAndMakeVisible (bypass);
        bypass.setClickingTogglesState (false);
        bypass.onClick = [this] { plugin.setEnabled (! plugin.isEnabled()); updateBypass(); };
        updateBypass();
        if (plugin.canSidechain())
        {
            addAndMakeVisible (scBox);
            scBox.setTextWhenNothingSelected ("Side Chain: none");
            refreshSources();
            scBox.onChange = [this]
            {
                auto i = scBox.getSelectedItemIndex();
                if (i <= 0) plugin.setSidechainSourceID ({});
                else if (isPositiveAndBelow (i - 1, sources.size()))
                {
                    plugin.setSidechainSourceID (sources[i - 1]);
                    plugin.guessSidechainRouting();
                }
            };
        }
        setSize (editor.getWidth(), editor.getHeight() + headerH);
    }

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().removeFromTop (headerH);
        g.setColour (P().bg2); g.fillRect (r);
        g.setColour (P().line); g.fillRect (r.removeFromBottom (1));
        if (plugin.canSidechain())
        {
            g.setColour (P().text3); g.setFont (FontOptions (10.0f, Font::bold));
            g.drawText ("SIDE CHAIN", getLocalBounds().removeFromTop (headerH).withTrimmedLeft (10), Justification::centredLeft);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto h = r.removeFromTop (headerH).reduced (6, 4);
        bypass.setBounds (h.removeFromRight (74));
        if (scBox.isVisible()) scBox.setBounds (h.withTrimmedLeft (74).removeFromLeft (220));
        editor.setBounds (r);
    }

    void childBoundsChanged (Component* c) override
    {
        if (c == &editor && (getWidth() != editor.getWidth() || getHeight() != editor.getHeight() + headerH))
            setSize (editor.getWidth(), editor.getHeight() + headerH);
    }

private:
    te::Plugin& plugin;
    Component& editor;
    ComboBox scBox;
    UI::FlatButton bypass { "Bypass" };
    Array<te::EditItemID> sources;

    void updateBypass() { bypass.setToggleState (! plugin.isEnabled(), dontSendNotification); bypass.repaint(); }

    void refreshSources()
    {
        scBox.clear (dontSendNotification);
        sources.clear();
        scBox.addItem ("None", 1);
        int sel = 1;
        auto owner = plugin.getOwnerTrack();
        for (auto t : te::getAudioTracks (plugin.edit))
        {
            if (t == owner) continue;
            sources.add (t->itemID);
            scBox.addItem (t->getName(), sources.size() + 1);
            if (plugin.getSidechainSourceID() == t->itemID) sel = sources.size() + 1;
        }
        scBox.setSelectedId (sel, dontSendNotification);
    }
};

//==============================================================================
// Cmd+Z for a plugin's own controls: every knob move in a plugin window (a "gesture") becomes one undo step
class PluginParamUndo : private AudioProcessorListener
{
public:
    explicit PluginParamUndo (te::ExternalPlugin& p) : plugin (&p)
    {
        if (auto* pi = p.getAudioPluginInstance()) { instance = pi; pi->addListener (this); }
    }
    ~PluginParamUndo() override { if (instance != nullptr) instance->removeListener (this); }

private:
    struct Change : public UndoableAction
    {
        Change (te::Plugin::Ptr p, int i, float o, float n) : plugin (std::move (p)), index (i), oldV (o), newV (n) {}
        bool perform() override { return set (newV); }
        bool undo() override    { return set (oldV); }
        bool set (float v)
        {
            if (auto ext = dynamic_cast<te::ExternalPlugin*> (plugin.get()))
                if (auto* pi = ext->getAudioPluginInstance())
                    if (auto* prm = pi->getParameters()[index]) { prm->setValueNotifyingHost (v); return true; }
            return false;
        }
        te::Plugin::Ptr plugin; int index; float oldV, newV;
    };

    te::Plugin::Ptr plugin;
    AudioPluginInstance* instance = nullptr;
    CriticalSection lock;
    std::map<int, float> started;

    void audioProcessorParameterChanged (AudioProcessor*, int, float) override {}
    void audioProcessorChanged (AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin (AudioProcessor* p, int i) override
    {
        if (auto* prm = p->getParameters()[i]) { const ScopedLock sl (lock); started[i] = prm->getValue(); }
    }
    void audioProcessorParameterChangeGestureEnd (AudioProcessor* p, int i) override
    {
        float oldV;
        { const ScopedLock sl (lock); auto it = started.find (i); if (it == started.end()) return; oldV = it->second; started.erase (it); }
        auto* prm = p->getParameters()[i];
        if (prm == nullptr) return;
        auto newV = prm->getValue();
        if (std::abs (newV - oldV) < 1.0e-6f) return;
        auto name = prm->getName (40);
        MessageManager::callAsync ([pl = plugin, i, oldV, newV, name]
        {
            auto& um = pl->edit.getUndoManager();
            um.beginNewTransaction (pl->getName() + ": " + name);
            um.perform (new Change (pl, i, oldV, newV));
        });
    }
};

class PluginWindow : public DocumentWindow, private Timer
{
public:
    PluginWindow (te::Plugin& plug)
        : DocumentWindow (plug.getName(), P().bg1, DocumentWindow::closeButton, true),
          plugin (plug)
    {
        getConstrainer()->setMinimumOnscreenAmounts (0x10000, 50, 30, 50);
        setResizeLimits (100, 50, 4000, 4000);
        setUsingNativeTitleBar (true);
        recreateEditor();
        setBoundsConstrained (getLocalBounds() + plugin.windowState->choosePositionForPluginWindow());
        updateStoredBounds = true;
        // a plugin window floats over the DAW (like Logic) until it is closed: clicking the arrange
        // or the mixer never hides it. It floats only while Max Studio is the active app, so it does
        // not sit over other programs.
        startTimer (250);
        timerCallback();
        if (auto ext = dynamic_cast<te::ExternalPlugin*> (&plugin)) paramUndo = std::make_unique<PluginParamUndo> (*ext);
    }

    void timerCallback() override
    {
        auto front = Process::isForegroundProcess();
        if (front != isAlwaysOnTop()) setAlwaysOnTop (front);
    }

    ~PluginWindow() override
    {
        stopTimer();
        updateStoredBounds = false;
        plugin.edit.flushPluginStateIfNeeded (plugin);
        setEditor (nullptr);
    }

    static std::unique_ptr<Component> create (te::Plugin& plugin)
    {
        if (auto ext = dynamic_cast<te::ExternalPlugin*> (&plugin))
            if (ext->getAudioPluginInstance() == nullptr)
                return nullptr;

        auto w = std::make_unique<PluginWindow> (plugin);
        if (w->getEditor() == nullptr)
            return {};

        w->setVisible (true);
        w->toFront (true);
        w->nudgeLater();
        return w;
    }

    // Some plugin GUIs (Metal / OpenGL ones, e.g. shell-hosted bundles) stay white until
    // their view gets a real layout pass after the window is on screen: give it a 1-px
    // resize and back, once early and once after the GUI had time to load.
    void nudgeLater()
    {
        for (int delay : { 250, 1200 })
            Timer::callAfterDelay (delay, [sp = SafePointer<PluginWindow> (this)]
            {
                if (sp == nullptr || sp->editor == nullptr) return;
                auto b = sp->getBounds();
                sp->updateStoredBounds = false;
                sp->setBounds (b.withWidth (b.getWidth() + 1));
                Timer::callAfterDelay (40, [sp, b]
                {
                    if (sp == nullptr) return;
                    sp->setBounds (b);
                    if (sp->editor != nullptr) sp->editor->repaint();
                    sp->updateStoredBounds = true;
                });
            });
    }

    te::Plugin::EditorComponent* getEditor() const { return editor.get(); }

    void setEditor (std::unique_ptr<te::Plugin::EditorComponent> newEditor)
    {
        JUCE_AUTORELEASEPOOL
        {
            setConstrainer (nullptr);
            clearContentComponent();
            frame.reset();
            editor.reset();

            frame.reset();
            if (newEditor != nullptr)
            {
                editor = std::move (newEditor);
                frame = std::make_unique<PluginFrame> (plugin, *editor);
                setContentNonOwned (frame.get(), true);
            }

            setResizable (editor == nullptr || editor->allowWindowResizing(), false);
        }
    }

    void recreateEditor()
    {
        setEditor (nullptr);
        auto ed = plugin.createEditor();
        if (ed == nullptr && dynamic_cast<te::ExternalPlugin*> (&plugin) == nullptr)
            ed = std::make_unique<InternalPluginEditor> (plugin);
        setEditor (std::move (ed));
    }

    void recreateEditorAsync()
    {
        setEditor (nullptr);
        Timer::callAfterDelay (50, [sp = SafePointer<PluginWindow> (this)]
        {
            if (sp != nullptr)
                sp->recreateEditor();
        });
    }

private:
    void moved() override
    {
        if (updateStoredBounds)
        {
            plugin.windowState->lastWindowBounds = getBounds();
            plugin.edit.pluginChanged (plugin);
        }
    }

    void userTriedToCloseWindow() override          { plugin.windowState->closeWindowExplicitly(); }
public:
    void closeButtonPressed() override              { userTriedToCloseWindow(); }
    static inline std::function<bool (const KeyPress&)> onKey;   // Esc, Alt+number (set by the main window)
    bool keyPressed (const KeyPress& k) override
    {
        if (onKey && onKey (k)) return true;
        return DocumentWindow::keyPressed (k);
    }
private:
    float getDesktopScaleFactor() const override    { return 1.0f; }

    std::unique_ptr<te::Plugin::EditorComponent> editor;
    std::unique_ptr<PluginFrame> frame;
    std::unique_ptr<PluginParamUndo> paramUndo;
    te::Plugin& plugin;
    bool updateStoredBounds = false;
};

//==============================================================================
// "Generic controls": every parameter of any plugin as sliders, for a plugin whose own
// window doesn't draw.
struct GenericPluginPanel : public Component
{
    GenericPluginPanel (te::Plugin::Ptr p) : plugin (p), editor (*p)
    {
        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&editor, false);
        viewport.setScrollBarsShown (true, false);
        setSize (420, jmin (640, editor.getHeight()));
    }
    void resized() override
    {
        viewport.setBounds (getLocalBounds());
        editor.setSize (getWidth() - viewport.getScrollBarThickness(), editor.getHeight());
    }
    te::Plugin::Ptr plugin;
    InternalPluginEditor editor;
    Viewport viewport;
};

//==============================================================================
// Plugins are scanned in a separate process: a plugin that crashes while being
// scanned (some copy-protected or broken VST3/AU) can't take Max Studio down.
bool maxPerfFlag (const char* key, bool def);     // Settings > Performance (defined in Main.cpp)

class MaxEngineBehaviour : public te::EngineBehaviour
{
public:
    // room for 16 inserts + instrument + up to 12 sends + volume / meter on a track, and a full master chain
    // (the engine's defaults are 16 per track and only 4 on the master, so the 4th master plugin silently failed)
    te::EditLimits getEditLimits() override
    {
        te::EditLimits l;
        l.maxPluginsOnClip = 16;
        l.maxPluginsOnTrack = 64;
        l.maxNumMasterPlugins = 32;
        return l;
    }
    bool canScanPluginsOutOfProcess() override { return true; }
    // Reaper-like efficiency (Settings > Performance)
    bool enableReadAheadForTimeStretchNodes() override { return maxPerfFlag ("perf.readAhead", true); }
    bool shouldBypassedPluginsBeRemovedFromPlaybackGraph() override { return maxPerfFlag ("perf.dropBypassed", false); }
};

//==============================================================================
class MaxUIBehaviour : public te::UIBehaviour
{
public:
    // the open project: MIDI controller mappings / MIDI learn go to it
    static inline te::Edit* focusedEdit = nullptr;
    te::Edit* getCurrentlyFocusedEdit() override { return focusedEdit; }
    te::Edit* getLastFocusedEdit() override      { return focusedEdit; }

    std::unique_ptr<Component> createPluginWindow (te::PluginWindowState& pws) override
    {
        if (auto ws = dynamic_cast<te::Plugin::WindowState*> (&pws))
            return PluginWindow::create (ws->plugin);

        return {};
    }

    void recreatePluginWindowContentAsync (te::Plugin& p) override
    {
        if (auto* w = dynamic_cast<PluginWindow*> (p.windowState->pluginWindow.get()))
            return w->recreateEditorAsync();

        UIBehaviour::recreatePluginWindowContentAsync (p);
    }

    void showWarningMessage (const String& message) override
    {
        std::cout << "WARNING " << message << std::endl;
        if (message.containsIgnoreCase ("submix")) return;      // internal note, not for the user
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Max Studio", message);
    }

    // Tracktion's base class does nothing here, which is why renders never ran.
    void runTaskWithProgressBar (te::ThreadPoolJobWithProgress& job) override
    {
        struct Runner : public ThreadWithProgressWindow
        {
            Runner (te::ThreadPoolJobWithProgress& j)
                : ThreadWithProgressWindow (j.getJobName().isNotEmpty() ? j.getJobName() : String ("Rendering"), true, true), task (j) {}
            void run() override
            {
                while (! threadShouldExit())
                {
                    if (task.runJob() != ThreadPoolJob::jobNeedsRunningAgain) break;
                    setProgress (jlimit (0.0, 1.0, (double) task.getCurrentTaskProgress()));
                }
                if (threadShouldExit()) task.signalJobShouldExit();
            }
            te::ThreadPoolJobWithProgress& task;
        };
        Runner r (job);
       #if JUCE_MODAL_LOOPS_PERMITTED
        r.runThread();
       #else
        while (job.runJob() == ThreadPoolJob::jobNeedsRunningAgain) {}
       #endif
    }

    void showWarningAlert (const String& title, const String& message) override
    {
        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, title, message);
    }
};

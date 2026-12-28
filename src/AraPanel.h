#pragma once
// included from Main.cpp

//==============================================================================
// Melodyne (any ARA 2 plugin) docked along the bottom of the arrange, so the
// project stays visible and editable above it. Float = its own window again.
class AraPanel : public Component, private Timer
{
public:
    std::function<void()> onClose;

    bool showFor (te::WaveAudioClip& clip)
    {
       #if TRACKTION_ENABLE_ARA
        auto proxy = clip.getARAProxy();
        if (proxy == nullptr || ! proxy->isValid()) return false;
        auto* plug = proxy->getPlugin();
        if (plug == nullptr) return false;
        if (plug->windowState != nullptr && plug->windowState->isWindowShowing())
            plug->windowState->closeWindowExplicitly();
        if (current.get() != plug || editor == nullptr)
        {
            editor.reset();
            current = plug;
            editor = plug->createEditor();
            if (editor == nullptr) return false;
            addAndMakeVisible (*editor);
        }
        clipRef = &clip;
        shownAt = Time::getMillisecondCounter(); resends = 0;      // (2026-12-24: a second clip was sent to Melodyne only once)
        startTimerHz (10);       // re-sends the selection once the panel is really on screen, follows analysis
        title = plug->getName() + String (CharPointer_UTF8 ("  \xc2\xb7  ")) + clip.getName();
        resized();
        repaint();
        return true;
       #else
        juce::ignoreUnused (clip);
        return false;
       #endif
    }

    void release()
    {
        stopTimer();
        editor.reset();
        current = nullptr;
        clipRef = nullptr;
    }

    bool hasEditor() const { return editor != nullptr; }

    // the clip is gone (deleted, undone), no longer uses Melodyne, or its plugin was rebuilt:
    // returns false when the panel must close (an editor of a removed plugin would crash)
    bool checkStillValid()
    {
       #if TRACKTION_ENABLE_ARA
        if (editor == nullptr) return true;
        auto* clip = dynamic_cast<te::WaveAudioClip*> (clipRef.get());
        if (clip == nullptr || clip->getTrack() == nullptr || ! clip->isUsingARA()) { release(); return false; }
        auto proxy = clip->getARAProxy();
        if (proxy != nullptr && proxy->isValid() && proxy->getPlugin() != nullptr && proxy->getPlugin() != current.get())
        {
            auto& c = *clip;
            editor.reset(); current = nullptr;
            if (! showFor (c)) { release(); return false; }
        }
        // (2026-12-26, plugins-32) a clip renamed while its panel is open
        if (current != nullptr)
            if (const auto now = current->getName() + String (CharPointer_UTF8 ("  \xc2\xb7  ")) + clip->getName(); now != title) { title = now; repaint (0, 0, getWidth(), headerH); }
       #endif
        return true;
    }

    bool isShowingClip (te::Clip* c) const { return c != nullptr && clipRef.get() == c && editor != nullptr; }

    void paint (Graphics& g) override
    {
        auto& c = P();
        g.fillAll (c.bg0);
        auto head = getLocalBounds().removeFromTop (headerH);
        g.setColour (c.bg2); g.fillRect (head);
        g.setColour (c.line); g.fillRect (head.removeFromBottom (1));
        g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
        auto th = head.reduced (10, 0).withTrimmedRight (220);
        if (analysing)
        {
            auto st = th.removeFromRight (230);
            auto bar = st.removeFromRight (110).withSizeKeepingCentre (110, 6).toFloat();
            g.setColour (c.bg0); g.fillRoundedRectangle (bar, 3.0f);
            g.setColour (c.accent); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * jlimit (0.03f, 1.0f, progress)), 3.0f);
            g.setColour (c.text2); g.setFont (FontOptions (UI::fs (11.0f)));
            g.drawText ("Analysing audio  " + String (roundToInt (progress * 100.0f)) + "%", st.withTrimmedRight (8), Justification::centredRight);
            g.setColour (c.text); g.setFont (FontOptions (UI::fs (12.0f), Font::bold));
        }
        g.drawText (title, th, Justification::centredLeft, true);
        if (editor == nullptr)
        {
            g.setColour (c.text3); g.setFont (FontOptions (UI::fs (12.0f)));
            g.drawText ("Select an audio clip and press Cmd+M", getLocalBounds().withTrimmedTop (headerH), Justification::centred);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto head = r.removeFromTop (headerH).reduced (6, 3);
        closeB.setBounds (head.removeFromRight (24)); head.removeFromRight (4);
        floatB.setBounds (head.removeFromRight (70)); head.removeFromRight (4);
        selB.setBounds (head.removeFromRight (70));
        if (editor != nullptr) editor->setBounds (r);
    }

    AraPanel()
    {
        addAndMakeVisible (closeB); addAndMakeVisible (floatB);
        closeB.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (selB);
        selB.setTooltip ("Show the selected clip in Melodyne again");
        selB.onClick = [this] { resends = 0; shownAt = Time::getMillisecondCounter(); startTimerHz (10); };
        floatB.setTooltip ("Open in its own window");
        floatB.onClick = [this]
        {
            auto p = current;
            release();
            if (p != nullptr) p->showWindowExplicitly();
            if (onClose) onClose();
        };
    }

private:
    juce::uint32 shownAt = 0;
    bool analysing = false, wasAnalysing = false;
    float progress = 0;
    int resends = 0;

    void timerCallback() override
    {
       #if TRACKTION_ENABLE_ARA
        auto* clip = dynamic_cast<te::AudioClipBase*> (clipRef.get());
        if (clip == nullptr || editor == nullptr) { stopTimer(); return; }
        auto now = Time::getMillisecondCounter();
        auto age = now - shownAt;
        auto proxy = clip->getARAProxy();
        if (proxy == nullptr || ! proxy->isValid()) return;      // still loading / being rebuilt
        // Melodyne only shows a clip once its own view is on screen and it has been told which
        // region to show: send that a few times while the panel settles
        if (proxy != nullptr && isShowing() && (resends < 6 && (age > 150u * (juce::uint32) (resends + 1) * (juce::uint32) (resends + 1))))
        { proxy->notifyViewSelection(); ++resends; }
        auto st = te::ARAAnalysisStatus::state.load();
        auto recent = now - te::ARAAnalysisStatus::stamp.load() < 4000u && te::ARAAnalysisStatus::stamp.load() >= shownAt - 2000u;
        // only the plugin's own progress reports: asking the document directly (isAnalysingContent)
        // makes it start extra analyses and could crash some plugins
        bool a = recent && st != 2;
        progress = te::ARAAnalysisStatus::progress.load();
        if (a != analysing) { analysing = a; repaint(); }
        else if (analysing) repaint (0, 0, getWidth(), headerH);
        if (wasAnalysing && ! analysing && proxy != nullptr) proxy->notifyViewSelection();   // show the result
        wasAnalysing = analysing;
        if (! analysing && resends >= 6 && age > 20000u) stopTimer();
       #endif
    }

    static constexpr int headerH = 28;
    te::Plugin::Ptr current;
    te::Clip::Ptr clipRef;
    std::unique_ptr<te::Plugin::EditorComponent> editor;
    String title { "Melodyne" };
    UI::FlatButton selB { "Refresh" }, floatB { "Float" }, closeB { CharPointer_UTF8 ("\xc3\x97") };
};

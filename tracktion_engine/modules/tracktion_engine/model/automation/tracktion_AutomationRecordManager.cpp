/*
    ,--.                     ,--.     ,--.  ,--.
  ,-'  '-.,--.--.,--,--.,---.|  |,-.,-'  '-.`--' ,---. ,--,--,      Copyright 2024
  '-.  .-'|  .--' ,-.  | .--'|     /'-.  .-',--.| .-. ||      \   Tracktion Software
    |  |  |  |  \ '-'  \ `--.|  \  \  |  |  |  |' '-' '|  ||  |       Corporation
    `---' `--'   `--`--'`---'`--'`--' `---' `--' `---' `--''--'    www.tracktion.com

    Tracktion Engine uses a GPL/commercial licence - see LICENCE.md for details.
*/

#include <ranges>

namespace tracktion::inline engine
{
    //==============================================================================
    //==============================================================================
    class AutomationRecordManagerBase
    {
    public:
        //==============================================================================
        virtual ~AutomationRecordManagerBase() {}

        //==============================================================================
        virtual bool isReadingAutomation() const noexcept = 0;
        virtual void setReadingAutomation (bool) = 0;

        virtual bool isWritingAutomation() const noexcept = 0;
        virtual void setWritingAutomation (bool) = 0;

        //==============================================================================
        virtual bool isRecordingAutomation() const = 0;
        virtual bool isParameterRecording (AutomatableParameter*) const = 0;
        virtual void punchOut (bool toEnd) = 0;

        //==============================================================================
        virtual void postFirstAutomationChange (AutomatableParameter&, float originalValue, AutomationTrigger) = 0;
        virtual void postAutomationChange (AutomatableParameter&, TimePosition time, float value) = 0;
        virtual void parameterBeingDeleted (AutomatableParameter&) = 0;
    };

    namespace v2
    {
        class AutomationRecordManager   : public AutomationRecordManagerBase,
                                          private juce::ChangeListener
        {
        public:
            //==============================================================================
            AutomationRecordManager (Edit& ed)
                : engine (ed.engine), edit (ed)
            {
                if (edit.shouldPlay())
                {
                    auto getMessageManagerLock = []() -> std::unique_ptr<juce::MessageManagerLock>
                    {
                        if (auto job = juce::ThreadPoolJob::getCurrentThreadPoolJob())
                            return std::make_unique<juce::MessageManagerLock> (job);

                        if (auto t = juce::Thread::getCurrentThread())
                            return std::make_unique<juce::MessageManagerLock> (t);

                        return {};
                    };

                    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
                    {
                        edit.getTransport().addChangeListener (this);
                    }
                    else if (auto mml = getMessageManagerLock(); mml && mml->lockWasGained())
                    {
                        edit.getTransport().addChangeListener (this);
                    }
                    else
                    {
                        callBlocking ([this]
                                      { edit.getTransport().addChangeListener (this); });
                    }
                }

                readingAutomation.referTo (edit.getTransport().state, IDs::automationRead, nullptr, true);
                writingAutomation.referTo (edit.getTransport().state, IDs::automationWrite, nullptr, true);
            }

            ~AutomationRecordManager() override
            {
                if (edit.shouldPlay())
                    edit.getTransport().removeChangeListener (this);
            }

            //==============================================================================
            bool isReadingAutomation() const noexcept override
            {
                return readingAutomation.get();
            }

            void setReadingAutomation (bool b) override
            {
                if (readingAutomation.get() != b)
                {
                    readingAutomation = b;

                    engine.getExternalControllerManager().automationModeChanged (readingAutomation.get(), writingAutomation.get());
                }
            }

            bool isWritingAutomation() const noexcept override
            {
                return writingAutomation.get();
            }

            void setWritingAutomation (bool b) override
            {
                if (writingAutomation != b)
                {
                    writingAutomation = b;

                    if (! b)
                        punchOut (false);       // Max Studio (2026-12-26): what is being written ends here, not at Stop

                    engine.getExternalControllerManager().automationModeChanged (readingAutomation.get(), writingAutomation.get());
                }
            }

            //==============================================================================
            bool isRecordingAutomation() const override
            {
                const juce::ScopedLock sl (lock);
                return recordedParams.size() > 0;
            }

            bool isParameterRecording (AutomatableParameter* param) const override
            {
                const juce::ScopedLock sl (lock);

                for (auto p : recordedParams)
                    if (&p->parameter == param)
                        return true;

                return false;
            }

            void punchInWriteParams (TimePosition pos)
            {
                const juce::ScopedLock sl (lock);

                auto punchInWriteParam = [this, pos] (auto& ap)
                {
                    // Max Studio (2026-12-26, app4-2): the line's value where it begins; it plays from now on (the last value set by hand played)
                    const auto value = isReadingAutomation() && ! ap.getCurve().bypass.get() ? ap.getCurve().getValueAt (pos, ap.getCurrentBaseValue())
                                                                                             : ap.getCurrentBaseValue();
                    postFirstAutomationChange (ap, value, AutomationTrigger::touch);
                    postAutomationChange (ap, pos, value);
                    ap.startRecordingStatus (value);
                };

                bool stepBegun = false;

                for (auto p : getAllPlugins (edit, false))
                    if (auto t = p->getOwnerTrack())
                        if (t->automationMode == AutomationMode::write)
                            for (auto ap : p->getAutomatableParameters())
                                if (ap->hasAutomationPoints())
                                {
                                    // Max Studio (2026-12-26, app4-8): a step of its own (Undo took the edit before it back too)
                                    if (! std::exchange (stepBegun, true))
                                        edit.getUndoManager().beginNewTransaction (TRANS("Write automation"));

                                    punchInWriteParam (*ap);
                                }
            }

            void punchOut (bool toEnd) override
            {
                const juce::ScopedLock sl (lock);

                if (recordedParams.isEmpty())
                    return;

                if (flushTimer.isTimerRunning())
                    flushTimer.timerCallback();

                // Punch out any remaining parameters (which will include those on latch mode)
                // Do this in reverse order as punching out will modify the array
                for (int i = recordedParams.size(); --i >= 0;)
                    punchOut (recordedParams.getUnchecked (i)->parameter, toEnd);

                recordedParams.clear();
                flushTimer.stopTimer();
            }

            //==============================================================================
            Engine& engine;

        private:
            //==============================================================================
            AutomationRecordManager (const AutomationRecordManager&) = delete;

            /*  Max Studio (2026-12-26, app4-3 / 5 / 8): one pass = one undo step, whatever else is done while it runs. The curve is written
                without the undo manager; this action is put in the step in which the pass begins, and has the points before and after it.
                Undo puts the very same point objects back, so that the older steps still find theirs.
            */
            struct PassAction : public juce::UndoableAction
            {
                struct Snapshot
                {
                    std::vector<juce::ValueTree> points;
                    int indexInParent = -1;
                    juce::var value;            // the property that the parameter is attached to
                };

                struct Pass
                {
                    juce::ValueTree curveState, parentState, valueState;
                    juce::Identifier valueID;
                    Snapshot before, after;
                    bool active = true;

                    Snapshot take() const
                    {
                        Snapshot s;
                        s.points.reserve ((size_t) curveState.getNumChildren());

                        for (auto v : curveState)
                            s.points.push_back (v);

                        s.indexInParent = parentState.indexOf (curveState);

                        if (valueState.isValid())
                            s.value = valueState[valueID];

                        return s;
                    }

                    void restore (const Snapshot& s)
                    {
                        curveState.removeAllChildren (nullptr);

                        for (auto& v : s.points)
                            curveState.appendChild (v, nullptr);

                        if (const auto index = parentState.indexOf (curveState); index != s.indexInParent)
                        {
                            if (s.indexInParent < 0)    parentState.removeChild (curveState, nullptr);
                            else if (index < 0)         parentState.addChild (curveState, std::min (s.indexInParent, parentState.getNumChildren()), nullptr);
                            else                        parentState.moveChild (index, std::min (s.indexInParent, parentState.getNumChildren() - 1), nullptr);
                        }

                        if (valueState.isValid())
                        {
                            if (s.value.isVoid())       valueState.removeProperty (valueID, nullptr);
                            else                        valueState.setProperty (valueID, s.value, nullptr);
                        }
                    }
                };

                PassAction (AutomationRecordManager& o, std::shared_ptr<Pass> p) : owner (o), pass (std::move (p)) {}

                bool perform() override
                {
                    if (! std::exchange (first, false))
                        pass->restore (pass->after);

                    return true;
                }

                bool undo() override
                {
                    if (pass->active)
                        owner.finishPass (*pass);

                    pass->restore (pass->before);
                    return true;
                }

                int getSizeInUnits() override       { return 10 + (int) (pass->before.points.size() + pass->after.points.size()); }

                AutomationRecordManager& owner;     // (lives as long as the Edit and its undo manager)
                std::shared_ptr<Pass> pass;
                bool first = true;
            };

            struct AutomationParamData : public AutomatableParameter::Listener,
                                         public juce::Timer
            {
                AutomationParamData (AutomationRecordManager& o, AutomatableParameter& p, float value, AutomationTrigger t)
                    : owner (o), parameter (p), originalValue (value), trigger (t)
                {
                    auto& curve = p.getCurve();
                    pass->curveState = curve.state;
                    pass->parentState = curve.parentState;
                    std::tie (pass->valueState, pass->valueID) = p.getAttachedProperty();
                    pass->before = pass->take();
                    keepLine();
                }

                ~AutomationParamData() override
                {
                    if (std::exchange (pass->active, false))
                        pass->after = pass->take();
                }

                void changed()
                {
                    if (trigger == AutomationTrigger::value)
                        startTimer (2000);
                }

                struct Change
                {
                    inline Change (TimePosition t, float v) noexcept
                        : time (t), value (v) {}

                    TimePosition time;
                    float value;
                };

                //==============================================================================
                /** The audio thread can take a new value a moment before the message thread compares it with the last one: that move was not sent. */
                void addMissedMove (TimePosition playhead)
                {
                    const auto playing = parameter.snapToState (parameter.getValueRange().clipValue (parameter.getCurrentExplicitValue()));

                    if (parameter.isCurrentlyRecording() && playing != (changes.isEmpty() ? held : parameter.snapToState (changes.getReference (changes.size() - 1).value)))
                        changes.add ({ playhead, playing });
                }

                /*  Max Studio (2026-12-26, app4-3 / 5): the pass is written as it is heard: a value stays until the next move, and behind the
                    pass (or in front of the start of a cycle) the line is the one that was there: after "Touch return time", at least 1 ms.
                */
                void write (TimePosition playhead)
                {
                    for (auto& c : changes)
                    {
                        const auto time = std::max (0_tp, c.time);
                        const auto value = parameter.snapToState (c.value);

                        if (! begun)
                        {
                            begun = true;
                            held = value;
                            beginSection (time);
                            continue;
                        }

                        moveTo (time);

                        if (value != held)
                        {
                            const auto t = std::max (time, lastPoint);
                            clear (t);

                            // Moves that follow each other are joined by a line, after a pause the value held until now
                            if (t - lastPoint > 0.05s)
                                add (t, held);

                            add (t, value);
                            held = value;
                            lastPoint = t;
                        }
                    }

                    changes.clearQuick();

                    if (! begun)
                        return;

                    moveTo (std::max (0_tp, playhead));

                    auto returned = position + std::max (glideTime, TimeDuration (1ms));

                    if (const auto loopEnd = getLoop().getEnd(); isLooping() && position <= loopEnd)
                        returned = std::min (returned, loopEnd);

                    clear (returned);
                    add (position, held);
                    addLineFrom (returned);
                    sectionEnd = returned;
                }

                /** Removes the points of the pass that say nothing: the line through the others passes them by within 0.3 % of the range. */
                void thinOut()
                {
                    if (! begun || parameter.isDiscrete())
                        return;

                    sections.addRange ({ sectionStart, sectionEnd });
                    auto& curve = parameter.getCurve();

                    for (auto r : sections.getRanges())
                    {
                        int from = curve.nextIndexAfter (r.getStart()), to = from;

                        while (to < curve.getNumPoints() && curve.getPointTime (to) <= r.getEnd())
                            ++to;

                        from = std::max (0, from - 1);
                        to = std::min (to, curve.getNumPoints() - 1);
                        std::vector<int> unneeded;

                        for (int a = from; a < to;)
                        {
                            int b = a;

                            while (b < to && curve.getPointCurve (b) == 0.0f)
                                ++b;

                            findUnneeded (curve, a, b, unneeded);
                            a = std::max (b, a + 1);
                        }

                        std::ranges::sort (unneeded, std::greater<>());

                        for (int i : unneeded)
                            curve.removePoint (i, nullptr);
                    }
                }

                AutomationRecordManager& owner;
                AutomatableParameter& parameter;
                const AutomationMode mode = getAutomationMode (parameter);
                juce::Array<Change> changes;
                const float originalValue;
                const AutomationTrigger trigger;
                const TimeDuration glideTime = tracktion::AutomationRecordManager::getGlideSeconds (parameter.getEngine());
                std::shared_ptr<PassAction::Pass> pass = std::make_shared<PassAction::Pass>();

            private:
                const ScopedListener listener { parameter, *this};
                const TransportControl::ReallocationInhibitor reallocationInhibitor { owner.edit.getTransport() };

                std::unique_ptr<AutomationCurve> line;      // the curve as it was when the pass, or this round of the cycle, began
                bool begun = false;
                float held = 0.0f;                          // the value that plays
                TimePosition position, lastPoint;           // the playhead; the last point that stays
                TimePosition sectionStart, sectionEnd;
                juce::SparseSet<TimePosition> sections;

                TimeRange getLoop() const                   { return owner.edit.getTransport().getLoopRange(); }
                bool isLooping() const                      { return owner.edit.getTransport().looping; }

                void keepLine()
                {
                    line = std::make_unique<AutomationCurve> (parameter.getEdit(), AutomationCurve::TimeBase::time,
                                                              juce::ValueTree(), parameter.getCurve().state.createCopy());
                }

                void add (TimePosition t, float v, float c = 0.0f)
                {
                    parameter.getCurve().addPoint (t, v, parameter.isDiscrete() ? 1.0f : c, nullptr);
                }

                /** Removes the points behind the last one that stays. */
                void clear (TimePosition end)               { clear (lastPoint, end); }

                void clear (TimePosition start, TimePosition end)
                {
                    auto& curve = parameter.getCurve();

                    for (int i = curve.getNumPoints(); --i >= 0;)
                    {
                        const auto t = curve.getPointTime (i);

                        if (t <= start)
                            break;

                        if (t <= end)
                            curve.removePoint (i, nullptr);
                    }
                }

                /** The playhead moves on, or back to the start of the cycle. */
                void moveTo (TimePosition t)
                {
                    if (t + 20ms < position)
                    {
                        const auto loop = getLoop();
                        const auto end   = isLooping() ? std::max (position, loop.getEnd()) : position;
                        const auto start = isLooping() ? std::min (loop.getStart(), t) : t;

                        clear (end);
                        add (end, held);
                        addLineFrom (end);
                        sections.addRange ({ sectionStart, end });
                        keepLine();
                        beginSection (start);
                    }

                    position = std::max (position, t);
                }

                void beginSection (TimePosition start)
                {
                    auto& curve = parameter.getCurve();

                    // A bent piece of the line that is cut here keeps its shape as straight ones. (Undo needs the old point as it was: a new one in its place)
                    if (const int i = curve.nextIndexAfter (start) - 1; i >= 0 && i < curve.getNumPoints() - 1 && isBent (curve.getPointCurve (i)))
                    {
                        const auto t = curve.getPointTime (i);
                        std::vector<Change> pieces { { t, curve.getPointValue (i) } };
                        addPieces (curve, t, start, pieces);
                        curve.removePoint (i, nullptr);

                        for (auto& piece : pieces)
                            add (piece.time, piece.value);
                    }

                    clear (start - TimeDuration (1us), start);
                    add (start, line->getValueAt (start, originalValue));
                    add (start, held);
                    position = lastPoint = sectionStart = sectionEnd = start;
                }

                /** Puts the old line back from this time on. */
                void addLineFrom (TimePosition t)
                {
                    int i = line->getNumPoints();

                    while (--i >= 0 && line->getPointTime (i) > t + 1us)
                    {}

                    if (i < 0 || i == line->getNumPoints() - 1)
                        return add (t, i < 0 ? line->getValueAt (t, originalValue) : line->getPointValue (i));

                    const auto bend = line->getPointCurve (i);

                    if (t - line->getPointTime (i) < 2us)
                        return add (t, line->getPointValue (i), bend);

                    if (! isBent (bend))
                        return add (t, line->getValueAt (t, originalValue), bend);

                    // Inside a bent piece: straight ones as far as the next point of the line (they may be there already)
                    auto& curve = parameter.getCurve();
                    const auto next = line->getPointTime (i + 1);
                    const auto i2 = curve.nextIndexAfter (t + 1us);

                    if (i2 >= curve.getNumPoints() || curve.getPointTime (i2) > next - TimeDuration (1us))
                    {
                        std::vector<Change> pieces;
                        addPieces (*line, t, next, pieces);

                        for (auto& piece : pieces)
                            add (piece.time, piece.value);
                    }

                    clear (t - TimeDuration (1us), t);
                    add (t, line->getValueAt (t, originalValue));
                }

                /** Straight pieces that follow a bent one between two times (without the points at both ends). */
                void addPieces (const AutomationCurve& curve, TimePosition start, TimePosition end, std::vector<Change>& pieces) const
                {
                    const auto edge = TimeDuration (50us);      // (the steepest shapes jump at one end)

                    if (end - start < edge * 4.0)
                        return;

                    auto at = [&curve] (double t) { return curve.getValueAt (TimePosition::fromSeconds (t), 0.0f); };
                    const double s = (start + edge).inSeconds(), e = (end - edge).inSeconds();

                    std::function<void (double, float, double, float, int)> split = [&] (double t1, float v1, double t2, float v2, int depth)
                    {
                        bool straight = depth > 2;

                        for (double f : { 0.25, 0.5, 0.75 })
                            straight = straight && distance (at (t1 + (t2 - t1) * f), v1 + (v2 - v1) * (float) f) <= 0.0005f;

                        if (straight || depth >= 12 || t2 - t1 < 0.002)
                            return;

                        const double m = 0.5 * (t1 + t2);
                        const float v = at (m);
                        split (t1, v1, m, v, depth + 1);
                        pieces.push_back ({ TimePosition::fromSeconds (m), v });
                        split (m, v, t2, v2, depth + 1);
                    };

                    pieces.push_back ({ TimePosition::fromSeconds (s), at (s) });
                    split (s, at (s), e, at (e), 0);
                    pieces.push_back ({ TimePosition::fromSeconds (e), at (e) });
                }

                static bool isBent (float c)                { return c != 0.0f && std::abs (c) < 0.999f; }

                /** How far two values are from each other as the knob shows them (a frequency's range is far from even). */
                float distance (float a, float b) const
                {
                    const auto limits = parameter.getValueRange();
                    a = limits.clipValue (a);
                    b = limits.clipValue (b);
                    const float d = std::abs (parameter.valueRange.convertTo0to1 (a) - parameter.valueRange.convertTo0to1 (b));

                    // Frequencies and times: 2 % of the value counts as 0.3 % of the range, whatever the range's shape is
                    return limits.getStart() > 0.0f ? std::max (d, 0.15f * std::abs (a - b) / std::min (a, b)) : d;
                }

                void findUnneeded (const AutomationCurve& curve, int a, int b, std::vector<int>& result) const
                {
                    std::vector<std::pair<int, int>> todo { { a, b } };

                    while (! todo.empty())
                    {
                        const auto [from, to] = todo.back();
                        todo.pop_back();

                        if (to - from < 2)
                            continue;

                        const double t1 = curve.getPointTime (from).inSeconds(), t2 = curve.getPointTime (to).inSeconds();
                        const float v1 = curve.getPointValue (from), v2 = curve.getPointValue (to);
                        float furthest = 0.0f;
                        int index = from + 1;

                        for (int i = from + 1; i < to; ++i)
                        {
                            const double t = curve.getPointTime (i).inSeconds();
                            const float expected = t <= t1 ? v1 : t >= t2 ? v2 : v1 + (float) ((t - t1) / (t2 - t1)) * (v2 - v1);

                            if (const float d = distance (curve.getPointValue (i), expected); d > furthest)
                            {
                                furthest = d;
                                index = i;
                            }
                        }

                        if (furthest > 0.003f && t2 > t1)
                        {
                            todo.push_back ({ from, index });
                            todo.push_back ({ index, to });
                        }
                        else
                        {
                            for (int i = from + 1; i < to; ++i)
                                result.push_back (i);
                        }
                    }
                }

                void curveHasChanged (AutomatableParameter&) override {}

                void parameterChangeGestureEnd (AutomatableParameter&) override
                {
                    owner.parameterChangeGestureEnd (parameter);
                }

                void timerCallback() override
                {
                    stopTimer();
                    owner.parameterChangeGestureEnd (parameter);
                }
            };

            Edit& edit;
            juce::CriticalSection lock;
            juce::OwnedArray<AutomationParamData> recordedParams;
            juce::CachedValue<AtomicWrapper<bool>> readingAutomation, writingAutomation;
            bool wasPlaying = false;
            LambdaTimer flushTimer { [this] { flushAutomation(); } };

            void postFirstAutomationChange (AutomatableParameter& param, float originalValue, AutomationTrigger trigger) override
            {
                TRACKTION_ASSERT_MESSAGE_THREAD
                auto mode = getAutomationMode (param);

                if (mode == AutomationMode::read)
                {
                    param.resetRecordingStatus();
                    return;
                }
                else if (mode == AutomationMode::touch
                         || mode == AutomationMode::latch
                         || mode == AutomationMode::write)
                {
                    if (param.getCurve().bypass.get())
                        param.getCurve().bypass = false;
                }

                // Max Studio (2026-12-26): its pass goes on (a rebuilt graph had only reset the parameter's flag)
                if (isParameterRecording (&param))
                    return;

                flushTimer.startTimerHz (10);

                auto entry = std::make_unique<AutomationParamData> (*this, param, originalValue, trigger);
                entry->changed();
                edit.getUndoManager().perform (new PassAction (*this, entry->pass));

                const juce::ScopedLock sl (lock);
                recordedParams.add (entry.release());
            }

            void postAutomationChange (AutomatableParameter& param, TimePosition time, float value) override
            {
                TRACKTION_ASSERT_MESSAGE_THREAD
                const juce::ScopedLock sl (lock);

                for (auto p : recordedParams)
                {
                    if (&p->parameter == &param)
                    {
                        p->changes.add (AutomationParamData::Change (time, value));
                        p->changed();
                        break;
                    }
                }
            }

            void punchOut (AutomatableParameter& param, bool toEnd)
            {
                auto recordedParam = std::ranges::find_if (recordedParams,
                                                           [&param] (auto& p) { return &p->parameter == &param; });

                if (recordedParam == recordedParams.end())
                    return;

                auto& data = *(*recordedParam);
                auto endTime = getPlayhead();

                if (toEnd)
                    endTime = std::max (endTime, toPosition (param.getCurve().getLength()) + 1_td);

                data.write (endTime);

                if (engine.getPropertyStorage().getProperty (SettingID::simplifyAfterRecording, true))
                    data.thinOut();

                data.pass->active = false;
                data.pass->after = data.pass->take();
                edit.markAsChanged();

                param.updateStream();       // Max Studio (2026-12-26): the new line is ready before it plays again
                param.resetRecordingStatus();

                if (data.mode == AutomationMode::write)
                    setToLatch (param);

                recordedParams.removeObject (*recordedParam);

                if (recordedParams.isEmpty())
                    flushTimer.stopTimer();
            }

            /** Undo of a pass that still runs. */
            void finishPass (PassAction::Pass& pass)
            {
                const juce::ScopedLock sl (lock);

                for (int i = recordedParams.size(); --i >= 0;)
                    if (auto p = recordedParams.getUnchecked (i); p->pass.get() == &pass)
                        return punchOut (p->parameter, false);
            }

            TimePosition getPlayhead() const
            {
                auto& tc = edit.getTransport();

                if (auto epc = tc.isPlayContextActive() ? tc.getCurrentPlaybackContext() : nullptr)
                    return epc->getPosition();

                return tc.getPosition();
            }

            // Max Studio (2026-12-26, app4-8): without the undo manager, it was an extra step without a name
            static void setToLatch (AutomatableParameter& param)
            {
                if (auto t = param.getTrack())
                    t->state.setProperty (IDs::automationMode, juce::VariantConverter<AutomationMode>::toVar (AutomationMode::latch), nullptr);
            }

            void parameterBeingDeleted (AutomatableParameter& param) override
            {
                const juce::ScopedLock sl (lock);

                for (int i = recordedParams.size(); --i >= 0;)
                    if (&recordedParams.getUnchecked (i)->parameter == &param)
                        recordedParams.remove (i);
            }

            void parameterChangeGestureEnd (AutomatableParameter& param)
            {
                // Touch: Punch out
                // Latch: Do nothing until play stops (continue writing existing value)
                // Write: Punch out - change to latch mode
                const juce::ScopedLock sl (lock);

                for (int i = recordedParams.size(); --i >= 0;)
                {
                    if (auto recParam = recordedParams.getUnchecked (i))
                    {
                        if (&recParam->parameter == &param)
                        {
                            using enum AutomationMode;

                            switch (recParam->mode)
                            {
                                case read:
                                    break;
                                case touch:
                                    punchOut (param, false);
                                    break;
                                case latch:
                                    break;
                                case write:
                                    punchOut (param, false);
                                    break;
                            };
                        }
                    }
                }
            }

            void flushAutomation()
            {
                const juce::ScopedLock sl (lock);

                if (recordedParams.isEmpty())
                    return;

                const auto playhead = getPlayhead();

                for (auto paramData : recordedParams)
                {
                    if (edit.getTransport().isPlaying())
                        paramData->addMissedMove (playhead);

                    paramData->write (playhead);
                }
            }

            void changeListenerCallback (juce::ChangeBroadcaster* source) override
            {
                // called back when transport state changes
                auto& tc = edit.getTransport();

                if (source == &tc)
                {
                    const bool isPlaying = tc.isPlaying()
                                           || tc.isRecording();

                    if (wasPlaying != isPlaying)
                    {
                        wasPlaying = isPlaying;

                        if (isPlaying)
                        {
                            if (isWritingAutomation())
                                punchInWriteParams (tc.getPosition());
                        }
                        else
                        {
                            punchOut (false);

                            const juce::ScopedLock sl (lock);
                            jassert (recordedParams.isEmpty());
                            recordedParams.clear();
                        }
                    }
                }
            }
        };
    }

    //==============================================================================
    //==============================================================================
    AutomationRecordManager::AutomationRecordManager (Edit& ed)
        : engine (ed.engine)
    {
        pimpl = std::make_unique<v2::AutomationRecordManager> (ed);
    }

    AutomationRecordManager::~AutomationRecordManager()
    {
    }

    bool AutomationRecordManager::isReadingAutomation() const noexcept
    {
        return pimpl->isReadingAutomation();
    }

    void AutomationRecordManager::setReadingAutomation (bool b)
    {
        auto old = isReadingAutomation();
        pimpl->setReadingAutomation (b);

        if (old != b)
            listeners.call (&Listener::automationModeChanged);
    }

    bool AutomationRecordManager::isWritingAutomation() const noexcept
    {
        return pimpl->isWritingAutomation();
    }

    void AutomationRecordManager::setWritingAutomation (bool b)
    {
        auto old = isWritingAutomation();
        pimpl->setWritingAutomation (b);

        if (old != b)
            listeners.call (&Listener::automationModeChanged);
    }

    void AutomationRecordManager::toggleWriteAutomationMode()
    {
        punchOut (false);

        setWritingAutomation (! isWritingAutomation());
    }

    //==============================================================================
    bool AutomationRecordManager::isRecordingAutomation() const
    {
        return pimpl->isRecordingAutomation();
    }

    bool AutomationRecordManager::isParameterRecording (AutomatableParameter* param) const
    {
        return pimpl->isParameterRecording (param);
    }

    void AutomationRecordManager::punchOut (bool toEnd)
    {
        pimpl->punchOut (toEnd);
    }

    //==============================================================================
    void AutomationRecordManager::addListener (Listener* l)
    {
        listeners.add (l);
    }

    void AutomationRecordManager::removeListener (Listener* l)
    {
        listeners.remove (l);
    }

    //==============================================================================
    TimeDuration AutomationRecordManager::getGlideSeconds (Engine& e)
    {
        return TimeDuration::fromSeconds (static_cast<double> (e.getPropertyStorage().getProperty (SettingID::glideLength)));
    }

    void AutomationRecordManager::setGlideSeconds (Engine& e, TimeDuration secs)
    {
        e.getPropertyStorage().setProperty (SettingID::glideLength, secs.inSeconds());
    }

    //==============================================================================
    void AutomationRecordManager::postFirstAutomationChange (AutomatableParameter& param, float originalValue, AutomationTrigger trigger)
    {
        pimpl->postFirstAutomationChange (param, originalValue, trigger);
    }

    void AutomationRecordManager::postAutomationChange (AutomatableParameter& param, TimePosition time, float value)
    {
        pimpl->postAutomationChange (param, time, value);
    }

    void AutomationRecordManager::parameterBeingDeleted (AutomatableParameter& param)
    {
        pimpl->parameterBeingDeleted (param);
    }
} // namespace tracktion::inline engine

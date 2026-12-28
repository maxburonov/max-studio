#pragma once
#include "Common.h"
#include "Loudness.h"
#include "MasterTap.h"
#include "ChannelEQ.h"
#include "MaxVerb.h"
#include "MaxComp.h"
#include "MaxBreath.h"
#include "MaxGlow.h"
#include "MaxTape.h"
#include "MaxRack.h"
#include "MaxVoicePlugin.h"
#include "MaxGBus.h"
#include "MaxAType.h"
#include "MaxRemix.h"
#include "MaxSampler.h"
#include "MaxGuide.h"

//==============================================================================
// Master monitoring utility: MONO / phase. Never applied when rendering.
class MonitorPlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Monitor"; }
    static const char* xmlTypeName;

    static inline std::atomic<bool> mono { false }, polarity { false };
    static inline std::atomic<float> dimGain { 1.0f };               // DIM: only what is heard, never the fader or a render
    static inline std::atomic<bool> silenceForReference { false };   // B (reference) is playing

    MonitorPlugin (te::PluginCreationInfo info) : Plugin (info) {}
    ~MonitorPlugin() override { notifyListenersOfDeletion(); }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getSelectableDescription() override          { return getName(); }
    void initialise (const te::PluginInitialisationInfo& info) override
    {
        LoudnessMeter::get().prepare (info.sampleRate);
        SpectrumAnalyzer::get().prepare (info.sampleRate);
        HQSpectrum::get().prepare (info.sampleRate);
        AudioTap::get().sampleRate = info.sampleRate;
    }
    void deinitialise() override {}
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr || rc.isRendering) return;
        auto& b = *rc.destBuffer;
        if (b.getNumChannels() < 1) return;
        // loudness is measured on the real mix, before any monitoring tricks
        LoudnessMeter::get().process (b.getReadPointer (0, rc.bufferStartSample),
                                      b.getNumChannels() > 1 ? b.getReadPointer (1, rc.bufferStartSample) : nullptr,
                                      rc.bufferNumSamples);
        SpectrumAnalyzer::get().push (b.getReadPointer (0, rc.bufferStartSample),
                                      b.getNumChannels() > 1 ? b.getReadPointer (1, rc.bufferStartSample) : nullptr,
                                      rc.bufferNumSamples);
        PhaseScope::get().push (b.getReadPointer (0, rc.bufferStartSample),
                                b.getNumChannels() > 1 ? b.getReadPointer (1, rc.bufferStartSample) : nullptr,
                                rc.bufferNumSamples);
        // the detailed analyzer and the network stream (both idle unless someone is watching / listening)
        HQSpectrum::get().push (b.getReadPointer (0, rc.bufferStartSample),
                                b.getNumChannels() > 1 ? b.getReadPointer (1, rc.bufferStartSample) : nullptr, rc.bufferNumSamples);
        LevelTap::get().push (b.getReadPointer (0, rc.bufferStartSample),
                              b.getNumChannels() > 1 ? b.getReadPointer (1, rc.bufferStartSample) : nullptr, rc.bufferNumSamples);
        AudioTap::get().push (b.getReadPointer (0, rc.bufferStartSample),
                              b.getNumChannels() > 1 ? b.getReadPointer (1, rc.bufferStartSample) : nullptr, rc.bufferNumSamples);
        if (silenceForReference) { b.clear (rc.bufferStartSample, rc.bufferNumSamples); return; }
        if (const float to = dimGain.load(); to != 1.0f || dimNow != 1.0f) { b.applyGainRamp (rc.bufferStartSample, rc.bufferNumSamples, dimNow, to); dimNow = to; }
        if (b.getNumChannels() < 2) return;
        auto* l = b.getWritePointer (0, rc.bufferStartSample);
        auto* r = b.getWritePointer (1, rc.bufferStartSample);
        if (mono)
            for (int i = 0; i < rc.bufferNumSamples; ++i) { auto m = 0.5f * (l[i] + r[i]); l[i] = m; r[i] = m; }
        if (polarity)
            for (int i = 0; i < rc.bufferNumSamples; ++i) { l[i] = -l[i]; }
    }

private:
    float dimNow = 1.0f;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MonitorPlugin)
};
inline const char* MonitorPlugin::xmlTypeName = "MaxMonitor";

//==============================================================================
// Transient shaper (used by the Step Rack per channel)
class TransientPlugin : public te::Plugin
{
public:
    static const char* getPluginName() { return "Transient"; }
    static const char* xmlTypeName;

    TransientPlugin (te::PluginCreationInfo info) : Plugin (info)
    {
        auto um = getUndoManager();
        attackValue.referTo (state, "attackDb", um, 0.0f);
        sustainValue.referTo (state, "sustainDb", um, 0.0f);
        speedValue.referTo (state, "speed", um, 50.0f);
        mixValue.referTo (state, "mix", um, 100.0f);
        guardValue.referTo (state, "clipGuard", um, 1.0f);
        smoothValue.referTo (state, "smooth", um, 0.0f);
        attackParam = addParam ("attack", "Attack", { -12.0f, 12.0f });
        sustainParam = addParam ("sustain", "Sustain", { -12.0f, 12.0f });
        speedParam = addParam ("speed", "Speed", { 0.0f, 100.0f });      // 0 = slow (smooth), 100 = fast (sharp)
        mixParam = addParam ("mix", "Mix", { 0.0f, 100.0f });
        attackParam->attachToCurrentValue (attackValue);
        sustainParam->attachToCurrentValue (sustainValue);
        speedParam->attachToCurrentValue (speedValue);
        mixParam->attachToCurrentValue (mixValue);
    }

    ~TransientPlugin() override
    {
        notifyListenersOfDeletion();
        attackParam->detachFromCurrentValue();
        sustainParam->detachFromCurrentValue();
        speedParam->detachFromCurrentValue();
        mixParam->detachFromCurrentValue();
    }

    String getName() const override                     { return getPluginName(); }
    String getPluginType() override                     { return xmlTypeName; }
    String getSelectableDescription() override          { return getName(); }
    BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
    int getNumOutputChannelsGivenInputs (int numInputs) override { return jlimit (1, 2, numInputs); }   // (mono stays mono)

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        sr = info.sampleRate;
        for (auto& v : fast) v = 0; for (auto& v : slow) v = 0; for (auto& v : gainSm) v = 1.0f;
        lastSpeed = -1; fresh = true; roundGuard = MaxState::fixed (state);
    }
    void deinitialise() override {}

    void applyToBuffer (const te::PluginRenderContext& rc) override
    {
        if (rc.destBuffer == nullptr || ! isEnabled()) return;
        float* all[2] = { rc.destBuffer->getWritePointer (0, rc.bufferStartSample), rc.destBuffer->getNumChannels() > 1 ? rc.destBuffer->getWritePointer (1, rc.bufferStartSample) : nullptr };
        maxdsp::silenceBadSamples (all, 2, rc.bufferNumSamples);            // (2026-12-26, app6-1) one bad sample stayed in the followers for good
        const auto aTo = attackParam->getCurrentValue(), sTo = sustainParam->getCurrentValue();
        const auto mixTo = jlimit (0.0f, 1.0f, mixParam->getCurrentValue() / 100.0f);
        if (fresh) { aNow = aTo; sNow = sTo; mixNow = mixTo; fresh = false; }
        if (std::abs (aTo) < 0.01f && std::abs (sTo) < 0.01f && std::abs (aNow) < 0.01f && std::abs (sNow) < 0.01f) return;
        // (2026-12-26, plugins-39) the three knobs glide (20 ms), they stepped per block
        const float glide = (float) (1.0 - std::exp (-1.0 / (0.02 * sr))), a0 = aNow, s0 = sNow, m0 = mixNow;
        auto guard = guardValue.get() > 0.5f;
        auto smooth = smoothValue.get() > 0.5f;           // Smooth: gain changes glide (per hit = instant)

        // Speed: how fast the detector follows (fast = only the click, slow = the whole body)
        auto speed = speedParam->getCurrentValue();
        if (std::abs (speed - lastSpeed) > 0.01f)
        {
            lastSpeed = speed;
            auto k = 1.0f - jlimit (0.0f, 100.0f, speed) / 100.0f;      // 0 fast .. 1 slow
            fastCoef = (float) std::exp (-1.0 / ((0.0005 + 0.004 * k) * sr));
            slowCoef = (float) std::exp (-1.0 / ((0.012 + 0.10 * k) * sr));
        }
        auto smoothCoef = (float) std::exp (-1.0 / (0.003 * sr));

        for (int ch = 0; ch < jmin (2, rc.destBuffer->getNumChannels()); ++ch)
        {
            auto* d = rc.destBuffer->getWritePointer (ch, rc.bufferStartSample);
            aNow = a0; sNow = s0; mixNow = m0;
            for (int i = 0; i < rc.bufferNumSamples; ++i)
            {
                const float a = (aNow += (aTo - aNow) * glide), s = (sNow += (sTo - sNow) * glide), mix = (mixNow += (mixTo - mixNow) * glide);
                auto dry = d[i];
                auto x = std::abs (dry);
                fast[ch] = x > fast[ch] ? x : fast[ch] * fastCoef + x * (1.0f - fastCoef);
                slow[ch] = slow[ch] * slowCoef + x * (1.0f - slowCoef);
                auto diff = jlimit (0.0f, 1.0f, (fast[ch] - slow[ch]) / (fast[ch] + 1.0e-6f));
                auto g = Decibels::decibelsToGain (a * diff + s * (1.0f - diff));
                gainSm[ch] = smooth ? gainSm[ch] * smoothCoef + g * (1.0f - smoothCoef) : g;
                auto wet = dry * gainSm[ch];
                // never clip the hit. (2026-12-26, plugins-4) a round knee from 0.8 on; the old one fell from 0.98 to 0.75
                // at once (it tore the loudest hits) - kept for projects saved before
                if (const float a2 = std::abs (wet); guard && roundGuard && a2 > 0.8f) wet = std::copysign (0.8f + 0.18f * std::tanh ((a2 - 0.8f) / 0.18f), wet);
                else if (guard && ! roundGuard && a2 > 0.98f) wet = 0.98f * std::tanh (wet / 0.98f);
                d[i] = dry + (wet - dry) * mix;
            }
        }
        if (! maxdsp::goodOrSilent (all, 2, rc.bufferNumSamples))
        { for (auto& v : fast) v = 0; for (auto& v : slow) v = 0; for (auto& v : gainSm) v = 1.0f; fresh = true; }
    }

    void restorePluginStateFromValueTree (const ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, attackValue, sustainValue, speedValue, mixValue, guardValue, smoothValue);
        for (auto p : getAutomatableParameters()) p->updateFromAttachedValue();
    }

    CachedValue<float> attackValue, sustainValue, speedValue, mixValue, guardValue, smoothValue;
    te::AutomatableParameter::Ptr attackParam, sustainParam, speedParam, mixParam;

private:
    double sr = 44100;
    float fastCoef = 0, slowCoef = 0, lastSpeed = -1;
    float aNow = 0, sNow = 0, mixNow = 1; bool fresh = true, roundGuard = true;
    float fast[2] {}, slow[2] {}, gainSm[2] { 1.0f, 1.0f };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TransientPlugin)
};
inline const char* TransientPlugin::xmlTypeName = "MaxTransient";

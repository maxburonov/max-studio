/*
    ,--.                     ,--.     ,--.  ,--.
  ,-'  '-.,--.--.,--,--.,---.|  |,-.,-'  '-.`--' ,---. ,--,--,      Copyright 2024
  '-.  .-'|  .--' ,-.  | .--'|     /'-.  .-',--.| .-. ||      \   Tracktion Software
    |  |  |  |  \ '-'  \ `--.|  \  \  |  |  |  |' '-' '|  ||  |       Corporation
    `---' `--'   `--`--'`---'`--'`--' `---' `--' `---' `--''--'    www.tracktion.com

    Tracktion Engine uses a GPL/commercial licence - see LICENCE.md for details.
*/

namespace tracktion::inline engine {

struct VolAutomatableParameter : public AutomatableParameter
{
    VolAutomatableParameter (const juce::String& xmlTag, const juce::String& name,
                             Plugin& owner, juce::Range<float> r)
        : AutomatableParameter (xmlTag, name, owner, r)
    {
    }

    ~VolAutomatableParameter() override
    {
        notifyListenersOfDeletion();
    }

    juce::String valueToString (float value) override
    {
        return juce::Decibels::toString (volumeFaderPositionToDB (value) + 0.001);
    }

    float stringToValue (const juce::String& str) override
    {
        return decibelsToVolumeFaderPosition (dbStringToDb (str));
    }
};

//==============================================================================
struct PanAutomatableParameter : public AutomatableParameter
{
    PanAutomatableParameter (const juce::String& xmlTag, const juce::String& name,
                             Plugin& owner, juce::Range<float> r)
        : AutomatableParameter (xmlTag, name, owner, r)
    {
    }

    ~PanAutomatableParameter() override
    {
        notifyListenersOfDeletion();
    }

    juce::String valueToString (float value) override
    {
        return getPanString (value);
    }

    float stringToValue (const juce::String& str) override
    {
        const float v = str.retainCharacters ("0123456789.-").getFloatValue();
        return str.contains (TRANS("Left")) ? -v : v;
    }
};

//==============================================================================
struct MasterVolParameter  : public VolAutomatableParameter
{
    MasterVolParameter (const juce::String& xmlTag, const juce::String& name,
                        Plugin& owner, juce::Range<float> r)
        : VolAutomatableParameter (xmlTag, name, owner, r)
    {
    }

    ~MasterVolParameter() override
    {
        notifyListenersOfDeletion();
    }

    juce::String getPluginAndParamName() const override        { return getParameterName(); }
    juce::String getFullName() const override                  { return getParameterName(); }
};

//==============================================================================
struct MasterPanParameter  : public PanAutomatableParameter
{
    MasterPanParameter (const juce::String& xmlTag, const juce::String& name,
                        Plugin& owner, juce::Range<float> r)
        : PanAutomatableParameter (xmlTag, name, owner, r)
    {
    }

    ~MasterPanParameter() override
    {
        notifyListenersOfDeletion();
    }

    juce::String getPluginAndParamName() const override        { return getParameterName(); }
    juce::String getFullName() const override                  { return getParameterName(); }
};

//==============================================================================
VolumeAndPanPlugin::VolumeAndPanPlugin (PluginCreationInfo info, bool isMasterVolumeNode)
    : Plugin (info),
      isMasterVolume (isMasterVolumeNode)
{
    auto um = getUndoManager();

    volume.referTo (state, IDs::volume, um, decibelsToVolumeFaderPosition (0));
    pan.referTo (state, IDs::pan, um);
    applyToMidi.referTo (state, IDs::applyToMidi, um);
    ignoreVca.referTo (state, IDs::ignoreVca, um);
    polarity.referTo (state, IDs::polarity, um);
    panLaw.referTo (state, IDs::panLaw, um, (int) PanLawDefault);     // Max Studio: follow the project / app pan law unless set
    stereoPanMode.referTo (state, "maxPanMode", um, 0);
    stereoWidth.referTo (state, "maxWidth", um, 1.0f);
    stereoPanRight.referTo (state, "maxPanRight", um, 1.0f);

    if (isMasterVolumeNode)
    {
        addAutomatableParameter (volParam = new MasterVolParameter ("master volume", TRANS("Master volume"), *this, { 0.0f, 1.0f }));
        addAutomatableParameter (panParam = new MasterPanParameter ("master pan", TRANS("Master pan"), *this, { -1.0f, 1.0f }));
    }
    else
    {
        addAutomatableParameter (volParam = new VolAutomatableParameter ("volume", TRANS("Volume"), *this, { 0.0f, 1.0f }));
        addAutomatableParameter (panParam = new PanAutomatableParameter ("pan", TRANS("Pan"), *this, { -1.0f, 1.0f }));
    }

    volParam->attachToCurrentValue (volume);
    panParam->attachToCurrentValue (pan);
    syncRealtimeCopies();
}

void VolumeAndPanPlugin::syncRealtimeCopies()
{
    // read from the tree itself: this plug-in's listener can run before the CachedValues have caught up
    auto num = [this] (const juce::Identifier& id, double def) { return state.hasProperty (id) ? (double) state[id] : def; };
    rtPanMode  = (int) num ("maxPanMode", 0.0);
    rtPanLaw   = (int) num (IDs::panLaw, (double) PanLawDefault);
    rtWidth    = (float) num ("maxWidth", 1.0);
    rtPanRight = (float) num ("maxPanRight", 1.0);
    rtPolarity    = num (IDs::polarity, 0.0) != 0.0;
    rtApplyToMidi = num (IDs::applyToMidi, 0.0) != 0.0;
}

void VolumeAndPanPlugin::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& i)
{
    Plugin::valueTreePropertyChanged (v, i);
    if (v == state)
        syncRealtimeCopies();
}

VolumeAndPanPlugin::VolumeAndPanPlugin (Edit& ed, const juce::ValueTree& v, bool isMaster)
    : VolumeAndPanPlugin (PluginCreationInfo (ed, v, false), isMaster)
{
}

VolumeAndPanPlugin::~VolumeAndPanPlugin()
{
    notifyListenersOfDeletion();

    volParam->detachFromCurrentValue();
    panParam->detachFromCurrentValue();
}

juce::ValueTree VolumeAndPanPlugin::create()
{
    juce::ValueTree v (IDs::PLUGIN);
    v.setProperty (IDs::type, xmlTypeName, nullptr);
    return v;
}

const char* VolumeAndPanPlugin::xmlTypeName = "volume";

//==============================================================================
static bool isFedByOtherTracks (AudioTrack& track)     // Max Studio (sound-6)
{
    for (auto p : track.pluginList)
        if (dynamic_cast<AuxReturnPlugin*> (p) != nullptr)
            return true;

    for (auto t : getAudioTracks (track.edit))
        if (t != &track && t->getOutput().getDestinationTrack() == &track)
            return true;

    return false;
}

void VolumeAndPanPlugin::refreshSourceChannels()
{
    bool stereo = true;    // the master, a folder / submix, an instrument: stereo

    if (! isMasterVolume)
        if (auto at = dynamic_cast<AudioTrack*> (getOwnerTrack()))
        {
            const auto& clips = at->getClips();
            bool anyStereo = false, anyClip = false;

            for (auto c : clips)
            {
                anyClip = true;

                if (auto ac = dynamic_cast<AudioClipBase*> (c))
                    anyStereo = anyStereo || ac->getActiveChannels().size() > 1;
                else
                    anyStereo = true;    // MIDI and other clips: an instrument plays them, in stereo
            }

            // no clips (a live input, an empty track): mono, the law applies
            stereo = anyClip && anyStereo;

            // Max Studio (2026-12-26, sound-6): an instrument plays in stereo before its first clip too (its level jumped by 3 dB when
            // that clip was recorded). A bus and a track that other tracks play into: only in projects made from now on ("maxBusLaw"
            // of the project's settings), in the older ones every bus would get louder
            // (app10-3: in an older project an instrument without clips that other tracks play keeps its old level too)
            const bool busLaw = (bool) edit.state.getChildWithName ("MAXSETTINGS").getProperty ("mix_busLaw", false);

            if (! anyClip && (busLaw || ! isFedByOtherTracks (*at)))
                for (auto p : at->pluginList)
                    stereo = stereo || p->isSynth();

            if (! stereo && busLaw)
                stereo = isFedByOtherTracks (*at);
        }

    sourceIsStereo = stereo;
}

void VolumeAndPanPlugin::initialise (const PluginInitialisationInfo& info)
{
    refreshVCATrack();
    refreshSourceChannels();

    setSmoothedValueTargets (info.startTime, true);

    smoothedGainL.reset (info.sampleRate, smoothingRampTimeSeconds);
    smoothedGainR.reset (info.sampleRate, smoothingRampTimeSeconds);
    smoothedGain.reset (info.sampleRate, smoothingRampTimeSeconds);
}

void VolumeAndPanPlugin::initialiseWithoutStopping (const PluginInitialisationInfo&)
{
    TRACKTION_ASSERT_MESSAGE_THREAD
    refreshVCATrack();
    refreshSourceChannels();
}

void VolumeAndPanPlugin::deinitialise()
{
    juce::ReferenceCountedObjectPtr<AudioTrack> deleter;

    {
        const std::scoped_lock sl (vcaTrackLock);
        std::swap (vcaTrack, deleter);
    }
}

//==============================================================================
static float getParentVcaDb (Track& track, TimePosition time)
{
    float posOffset = 0.0f;

    for (FolderTrack::Ptr p = track.getParentFolderTrack(); p != nullptr; p = p->getParentFolderTrack())
    {
        float db = p->getVcaDb (time);

        if (db < -96.0f)
            return -100.0f;

        posOffset += decibelsToVolumeFaderPosition (db)
                       - decibelsToVolumeFaderPosition (0.0f);
    }

    return volumeFaderPositionToDB (decibelsToVolumeFaderPosition (0) + posOffset);
}

float VolumeAndPanPlugin::getVCAPosDelta (TimePosition time)
{
    const std::scoped_lock sl (vcaTrackLock);

    if (vcaTrack != nullptr)
        return decibelsToVolumeFaderPosition (getParentVcaDb (*vcaTrack, time))
                 - decibelsToVolumeFaderPosition (0.0f);

    return {};
}

void VolumeAndPanPlugin::gainsFor (float sliderPos, float& gainL, float& gainR) const
{
    const auto law = getPanLaw();

    // (Max Studio 2026-11-14, review AE1) "0 dB" (linear) is balance for every source: the engine's linear law gave
    // gain x (1 - pan) per side, i.e. +6 dB on the side a track is panned to (stereo sources too) - mixes clipped buses and
    // did not match other DAWs. Other laws: balance for stereo sources and the master, the law for mono sources.
    if (rtPanMode.load() != 2 && (law == PanLawLinear || isMasterVolume || sourceIsStereo.load()))
    {
        // balance - 0 dB in the centre, the far side turned down
        const float g = volumeFaderPositionToGain (sliderPos), p = juce::jlimit (-1.0f, 1.0f, getPan());
        gainL = g * juce::jmin (1.0f, 1.0f - p);
        gainR = g * juce::jmin (1.0f, 1.0f + p);
    }
    else
    {
        getGainsFromVolumeFaderPositionAndPan (sliderPos, getPan(), law, gainL, gainR);
    }
}

float VolumeAndPanPlugin::getMonoClipCentreGain() const
{
    const auto law = getPanLaw();
    float l = 1.0f, r = 1.0f;

    if (law != PanLawLinear && rtPanMode.load() != 2 && ! isMasterVolume && isEnabled())
        getGainsFromVolumeFaderPositionAndPan (decibelsToVolumeFaderPosition (0.0f), 0.0f, law, l, r);

    return l;
}

void VolumeAndPanPlugin::addMonoClipGains (float& left, float& right) const
{
    const auto law = getPanLaw();
    const int mode = rtPanMode.load();

    // (the "0 dB" law is balance for mono sources too, and dual pan places both sides of every source by the law)
    if (law == PanLawLinear || mode == 2 || isMasterVolume || ! isEnabled())
        return;

    const float p = juce::jlimit (-0.999f, 0.999f, getPan());
    float l, r;
    getGainsFromVolumeFaderPositionAndPan (decibelsToVolumeFaderPosition (0.0f), p, law, l, r);
    l /= juce::jmin (1.0f, 1.0f - p);
    r /= juce::jmin (1.0f, 1.0f + p);

    if (mode == 1)      // stereo pan folds the far side into the near one first
    {
        const float a = std::abs (p);
        if (p > 0.0f) r = r * (1.0f + a) - a * l;
        else          l = l * (1.0f + a) - a * r;
    }

    left  *= juce::jlimit (0.0f, 2.0f, l);
    right *= juce::jlimit (0.0f, 2.0f, r);
}

void VolumeAndPanPlugin::setSmoothedValueTargets (TimePosition time, bool updateGain)
{
    auto sliderPos = getSliderPos() + getVCAPosDelta (time);

    float gainL, gainR;
    gainsFor (sliderPos, gainL, gainR);

    if (rtPolarity.load())
    {
        gainL = -gainL;
        gainR = -gainR;
    }

    smoothedGainL.setTargetValue (gainL);
    smoothedGainR.setTargetValue (gainR);

    if (updateGain)
    {
        auto gain = volumeFaderPositionToGain (sliderPos);

        if (rtPolarity.load())
            gain = -gain;

        smoothedGain.setTargetValue (gain);
    }
}

void VolumeAndPanPlugin::applyToBuffer (const PluginRenderContext& fc)
{
    if (isEnabled())
    {
        SCOPED_REALTIME_CHECK

        if (auto buffer = fc.destBuffer)
        {
            const auto numChansIn = buffer->getNumChannels();

            if (numChansIn < 1)
                return;

            setSmoothedValueTargets (fc.editTime.getStart(), numChansIn > 2);

            // (Max Studio 302) width, then stereo pan, on a stereo signal (before the pan-law gains)
            if (numChansIn == 2)
            {
                const float w = juce::jlimit (-1.0f, 1.0f, rtWidth.load());
                const int mode = rtPanMode.load();
                const float p = juce::jlimit (-1.0f, 1.0f, getPan());
                auto* l = buffer->getWritePointer (0, fc.bufferStartSample);
                auto* r = buffer->getWritePointer (1, fc.bufferStartSample);
                // (2026-11-14, review AE8) a width change is ramped over the block (no zipper steps)
                const float w0 = lastWidth;
                lastWidth = w;
                if (std::abs (w - 1.0f) > 1.0e-4f || std::abs (w0 - 1.0f) > 1.0e-4f)
                {
                    const float step = fc.bufferNumSamples > 0 ? (w - w0) / (float) fc.bufferNumSamples : 0.0f;
                    for (int i = 0; i < fc.bufferNumSamples; ++i)
                    {
                        const float wi = w0 + step * (float) (i + 1);
                        const float m = 0.5f * (l[i] + r[i]), s = 0.5f * (l[i] - r[i]) * wi;
                        l[i] = m + s; r[i] = m - s;
                    }
                }
                if (mode == 2)
                {
                    // dual pan: each channel placed by itself (the pan law shapes both), then the fader (smoothed)
                    setSmoothedValueTargets (fc.editTime.getStart(), true);
                    float aL, aR, bL, bR;
                    const float unity = decibelsToVolumeFaderPosition (0.0f);
                    // (2026-11-14, review AE1) under the "0 dB" law each channel is placed by balance too (it boosted +6 dB)
                    auto place = [this, unity] (float pp, float& gL, float& gR)
                    {
                        if (getPanLaw() == PanLawLinear) { gL = juce::jmin (1.0f, 1.0f - pp); gR = juce::jmin (1.0f, 1.0f + pp); }
                        else getGainsFromVolumeFaderPositionAndPan (unity, pp, getPanLaw(), gL, gR);
                    };
                    place (p, aL, aR);
                    place (juce::jlimit (-1.0f, 1.0f, rtPanRight.load()), bL, bR);
                    // (2026-11-14, review AE8) the four gains ramp from the last block's (no zipper on pan moves)
                    const float now[4] = { aL, aR, bL, bR };
                    if (! dualGainsValid) { for (int k = 0; k < 4; ++k) dualGains[k] = now[k]; dualGainsValid = true; }
                    const float inv = fc.bufferNumSamples > 0 ? 1.0f / (float) fc.bufferNumSamples : 0.0f;
                    for (int i = 0; i < fc.bufferNumSamples; ++i)
                    {
                        const float t = (float) (i + 1) * inv;
                        const float gaL = dualGains[0] + (aL - dualGains[0]) * t, gaR = dualGains[1] + (aR - dualGains[1]) * t;
                        const float gbL = dualGains[2] + (bL - dualGains[2]) * t, gbR = dualGains[3] + (bR - dualGains[3]) * t;
                        const float x = l[i], y = r[i];
                        l[i] = x * gaL + y * gbL;
                        r[i] = x * gaR + y * gbR;
                    }
                    for (int k = 0; k < 4; ++k) dualGains[k] = now[k];
                    auto g0 = smoothedGain;
                    smoothedGain.applyGain (l, fc.bufferNumSamples);
                    smoothedGain = g0;
                    smoothedGain.applyGain (r, fc.bufferNumSamples);
                    if (rtApplyToMidi.load() && fc.bufferForMidiMessages != nullptr)
                        fc.bufferForMidiMessages->multiplyVelocities (volumeFaderPositionToGain (getSliderPos()));
                    return;
                }
                const float p0 = lastFoldPan;
                lastFoldPan = mode == 1 ? p : 0.0f;
                if (mode == 1 && (std::abs (p) > 1.0e-4f || std::abs (p0) > 1.0e-4f))
                {
                    // the far side is folded into the near one: near = (near + |p| far) / (1 + |p|); the pan-law
                    // gains below then turn the far side down. (2026-11-14, review AE8) the amount ramps over the block
                    const float inv = fc.bufferNumSamples > 0 ? 1.0f / (float) fc.bufferNumSamples : 0.0f;
                    for (int i = 0; i < fc.bufferNumSamples; ++i)
                    {
                        const float pi = p0 + (p - p0) * (float) (i + 1) * inv, a = std::abs (pi), k = 1.0f / (1.0f + a);
                        if (pi > 0.0f) r[i] = (r[i] + a * l[i]) * k;
                        else           l[i] = (l[i] + a * r[i]) * k;
                    }
                }
            }

            smoothedGainL.applyGain (buffer->getWritePointer (0, fc.bufferStartSample), fc.bufferNumSamples);

            if (numChansIn > 1)
            {
                smoothedGainR.applyGain (buffer->getWritePointer (1, fc.bufferStartSample), fc.bufferNumSamples);

                // If the number of channels is greater than two, apply volume to the rest
                if (numChansIn > 2)
                {
                    auto originalGain = smoothedGain;

                    for (int i = 2; i < numChansIn; ++i)
                    {
                        smoothedGain = originalGain;
                        smoothedGain.applyGain (buffer->getWritePointer (i, fc.bufferStartSample), fc.bufferNumSamples);
                    }
                }
            }
        }

        if (rtApplyToMidi.load() && fc.bufferForMidiMessages != nullptr)
            fc.bufferForMidiMessages->multiplyVelocities (volumeFaderPositionToGain (getSliderPos()));
    }
}

void VolumeAndPanPlugin::refreshVCATrack()
{
    juce::ReferenceCountedObjectPtr<AudioTrack> newVcaTrack (ignoreVca ? nullptr : dynamic_cast<AudioTrack*> (getOwnerTrack()));

    {
        const std::scoped_lock sl (vcaTrackLock);
        std::swap (vcaTrack, newVcaTrack);
    }
}

float VolumeAndPanPlugin::getVolumeDb() const
{
    return volumeFaderPositionToDB (volParam->getCurrentValue());
}

void VolumeAndPanPlugin::setVolumeDb (float vol)
{
    setSliderPos (decibelsToVolumeFaderPosition (vol));
}

void VolumeAndPanPlugin::setSliderPos (float newV)
{
    volParam->setParameter (juce::jlimit (0.0f, 1.0f, newV), juce::sendNotification);
}

void VolumeAndPanPlugin::setPan (float p)
{
    if (p >= -0.005f && p <= 0.005f)
        p = 0.0f;

    panParam->setParameter (juce::jlimit (-1.0f, 1.0f, p), juce::sendNotification);
}

PanLaw VolumeAndPanPlugin::getPanLaw() const noexcept
{
    PanLaw p = (PanLaw) rtPanLaw.load();
    return p == PanLawDefault ? getDefaultPanLaw() : p;
}

//==============================================================================
void VolumeAndPanPlugin::setAppliedToMidiVolumes (bool b)
{
    if (b != applyToMidi)
    {
        applyToMidi = b;
        changed();
    }
}

void VolumeAndPanPlugin::muteOrUnmute()
{
    if (getVolumeDb() > -90.0f)
    {
        lastVolumeBeforeMute = getVolumeDb();
        setVolumeDb (lastVolumeBeforeMute - 0.01f); // needed so that automation is recorded correctly
        setVolumeDb (-100.0f);
    }
    else
    {
        if (lastVolumeBeforeMute < -100.0f)
            lastVolumeBeforeMute = 0.0f;

        setVolumeDb (getVolumeDb() + 0.01f); // needed so that automation is recorded correctly
        setVolumeDb (lastVolumeBeforeMute);
    }
}

void VolumeAndPanPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    copyPropertiesToCachedValues (v, volume, pan, panLaw, applyToMidi, ignoreVca, polarity, stereoPanMode, stereoWidth, stereoPanRight);
    syncRealtimeCopies();

    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

} // namespace tracktion::inline engine

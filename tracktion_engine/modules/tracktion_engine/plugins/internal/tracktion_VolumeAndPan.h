/*
    ,--.                     ,--.     ,--.  ,--.
  ,-'  '-.,--.--.,--,--.,---.|  |,-.,-'  '-.`--' ,---. ,--,--,      Copyright 2024
  '-.  .-'|  .--' ,-.  | .--'|     /'-.  .-',--.| .-. ||      \   Tracktion Software
    |  |  |  |  \ '-'  \ `--.|  \  \  |  |  |  |' '-' '|  ||  |       Corporation
    `---' `--'   `--`--'`---'`--'`--' `---' `--' `---' `--''--'    www.tracktion.com

    Tracktion Engine uses a GPL/commercial licence - see LICENCE.md for details.
*/

namespace tracktion::inline engine {

/**
    The built-in Tracktion volume/pan plugin.
*/
class VolumeAndPanPlugin  : public Plugin
{
public:
    VolumeAndPanPlugin (Edit&, const juce::ValueTree&, bool isMasterVolumeNode);
    VolumeAndPanPlugin (PluginCreationInfo, bool isMasterVolumeNode = false);
    ~VolumeAndPanPlugin() override;

    using Ptr = juce::ReferenceCountedObjectPtr<VolumeAndPanPlugin>;

    static const char* getPluginName()                      { return NEEDS_TRANS("Volume and Pan"); }
    static juce::ValueTree create();

    bool isMasterVolAndPan()                                { return isMasterVolume; }
    bool canBeAddedToRack() override                        { return ! isMasterVolume; }
    bool canBeMoved() override                              { return ! isMasterVolume; }

    //==============================================================================
    float getVolumeDb() const;
    float getSliderPos() const                              { return volParam->getCurrentValue(); }
    void setVolumeDb (float vol);
    void setSliderPos (float pos);

    float getPan() const                                    { return panParam->getCurrentValue(); }
    void setPan (float pan);

    void setPanLaw (PanLaw newPanLaw)                       { panLaw = (int) newPanLaw; }
    PanLaw getPanLaw() const noexcept;

    void setAppliedToMidiVolumes (bool);
    bool isAppliedToMidiVolumes() const                     { return applyToMidi; }

    void muteOrUnmute();

    bool shouldMeasureCpuUsage() const noexcept final       { return false; }

    //==============================================================================
    static const char* xmlTypeName;

    juce::String getName() const override                   { return TRANS("Volume & Pan Plugin"); }
    juce::String getPluginType() override                   { return xmlTypeName; }
    juce::String getShortName (int) override                { return "VolPan"; }
    juce::String getSelectableDescription() override        { return getName(); }

    void initialise (const PluginInitialisationInfo&) override;
    void initialiseWithoutStopping (const PluginInitialisationInfo&) override;
    void deinitialise() override;
    void applyToBuffer (const PluginRenderContext&) override;
    int getNumOutputChannelsGivenInputs (int numInputs) override    { return numInputs; }
    BusLayout getBusses() const override   { return BusLayout::singleInOut (ChannelConfiguration::stereo(), ChannelConfiguration::none()); }

    void restorePluginStateFromValueTree (const juce::ValueTree&) override;

    //==============================================================================
    juce::CachedValue<float> volume, pan;
    juce::CachedValue<bool> applyToMidi, ignoreVca, polarity;
    juce::CachedValue<int> panLaw;
    // (Max Studio 302) stereo tracks: pan mode (0 balance - each side turned down, as before; 1 stereo pan - the
    // side panned away from is folded into the other, so a stereo source moves as a whole) and width
    // (1 = as recorded, 0 = mono, -1 = sides swapped; mid / side)
    juce::CachedValue<int> stereoPanMode;      // 2 = dual pan: the left channel goes where pan says, the right where stereoPanRight says
    juce::CachedValue<float> stereoWidth, stereoPanRight;

    // NB the units used here are slider position
    AutomatableParameter::Ptr volParam, panParam;

    /// This is the time over which volume changes will be ramped, to avoid
    /// zipper noise.
    double smoothingRampTimeSeconds = 0.015;

private:
    float lastVolumeBeforeMute = 0.0f;
    juce::SmoothedValue<float> smoothedGainL, smoothedGainR, smoothedGain;

    RealTimeSpinLock vcaTrackLock;
    juce::ReferenceCountedObjectPtr<AudioTrack> vcaTrack;
    const bool isMasterVolume = false;

    // [Max Studio] the pan law only shapes a mono source: a stereo track (a stereo file, an instrument, a folder) and
    // the master keep 0 dB in the centre and only turn the far side down (balance), as other DAWs do (user 2026-11-13)
    std::atomic<bool> sourceIsStereo { false };

    // (Max Studio 2026-11-14, review P5) the audio thread reads these copies, not the CachedValues (a data race);
    // refreshed from the state on the message thread
    std::atomic<int> rtPanMode { 0 }, rtPanLaw { (int) PanLawDefault };
    std::atomic<float> rtWidth { 1.0f }, rtPanRight { 1.0f };
    std::atomic<bool> rtPolarity { false }, rtApplyToMidi { false };
    void syncRealtimeCopies();
    float lastWidth = 1.0f;                    // audio thread: the width used at the end of the last block
    float lastFoldPan = 0.0f, dualGains[4] {};   // audio thread: the last block's stereo-pan fold and dual-pan gains
    bool dualGainsValid = false;

public:
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void refreshSourceChannels();
    bool isSourceStereo() const { return sourceIsStereo.load(); }
    // the left / right gains for a fader position at the current pan (pan law, or balance for a stereo source)
    void gainsFor (float sliderPos, float& left, float& right) const;
    // (2026-12-26, app-1-1) a mono clip on a track that also has stereo clips gets balance at the fader like them: what it needs
    // before the fader, so that together they are the pan law's gains again (multiplied into left / right). Audio thread
    void addMonoClipGains (float& left, float& right) const;
    float getMonoClipCentreGain() const;    // (the same with the pan in the centre)

private:

    void setSmoothedValueTargets (TimePosition, bool);
    void refreshVCATrack();
    float getVCAPosDelta (TimePosition);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VolumeAndPanPlugin)
};

} // namespace tracktion::inline engine

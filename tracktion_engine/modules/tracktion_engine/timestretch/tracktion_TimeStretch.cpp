/*
    ,--.                     ,--.     ,--.  ,--.
  ,-'  '-.,--.--.,--,--.,---.|  |,-.,-'  '-.`--' ,---. ,--,--,      Copyright 2024
  '-.  .-'|  .--' ,-.  | .--'|     /'-.  .-',--.| .-. ||      \   Tracktion Software
    |  |  |  |  \ '-'  \ `--.|  \  \  |  |  |  |' '-' '|  ||  |       Corporation
    `---' `--'   `--`--'`---'`--'`--' `---' `--' `---' `--''--'    www.tracktion.com

    Tracktion Engine uses a GPL/commercial licence - see LICENCE.md for details.
*/

#if JUCE_WINDOWS && TRACKTION_ENABLE_TIMESTRETCH_ELASTIQUE
 #pragma comment (lib, "libelastiquePro.lib")
 #pragma comment (lib, "libelastiqueEfficient.lib")
 #pragma comment (lib, "libelastiqueSOLOIST.lib")
 #pragma comment (lib, "libResample.lib")
 #pragma comment (lib, "libzplVecLib.lib")
#endif

#if JUCE_WINDOWS && TRACKTION_ENABLE_TIMESTRETCH_ELASTIQUE_IPP
 #pragma comment (lib, "ippcore_l.lib")
 #pragma comment (lib, "ipps_l.lib")
 #pragma comment (lib, "ippvm_l.lib")
#endif

#if JUCE_WINDOWS
 #define NOMINMAX
#endif

namespace tracktion::inline engine {

TimeStretcher::ElastiqueProOptions::ElastiqueProOptions (const juce::String& string)
{
    if (string.isEmpty())
        return;

    if (string.startsWith ("1/"))
    {
        juce::StringArray tokens;
        tokens.addTokens (string, "/", {});

        if (tokens.size() == 5)
        {
            midSideStereo        = tokens[1].getIntValue() != 0;
            syncTimeStrPitchShft = tokens[2].getIntValue() != 0;
            preserveFormants     = tokens[3].getIntValue() != 0;
            envelopeOrder        = tokens[4].getIntValue();
            return;
        }
    }

    jassertfalse; //unknown string format
}

juce::String TimeStretcher::ElastiqueProOptions::toString() const
{
    // version / midside / sync / preserve / order
    return juce::String::formatted ("1/%d/%d/%d/%d",
                                    midSideStereo        ? 1 : 0,
                                    syncTimeStrPitchShft ? 1 : 0,
                                    preserveFormants     ? 1 : 0,
                                    envelopeOrder);
}

bool TimeStretcher::ElastiqueProOptions::operator== (const ElastiqueProOptions& other) const
{
    return midSideStereo        == other.midSideStereo
        && syncTimeStrPitchShft == other.syncTimeStrPitchShft
        && preserveFormants     == other.preserveFormants
        && envelopeOrder        == other.envelopeOrder;
}

bool TimeStretcher::ElastiqueProOptions::operator!= (const ElastiqueProOptions& other) const
{
    return ! operator== (other);
}

//==============================================================================
struct TimeStretcher::Stretcher
{
    virtual ~Stretcher() {}

    virtual bool isOk() const = 0;
    virtual void reset() = 0;
    virtual bool setSpeedAndPitch (float speedRatio, float semitonesUp) = 0;
    virtual int getFramesNeeded() const = 0;
    virtual int getMaxFramesNeeded() const = 0;
    virtual int processData (const float* const* inChannels, int numSamples, float* const* outChannels) = 0;
    virtual int flush (float* const* outChannels) = 0;
    virtual int getLatencySamples() const { return 0; }

    // Max Studio: how many output frames to throw away after feeding `leadIn` source frames before the
    // play position, so the next output frame is the play position. The plain sum holds only at speed 1.
    virtual int getPrimeDiscard (int leadIn) const { return leadIn + getLatencySamples(); }
};

//==============================================================================
#if TRACKTION_ENABLE_TIMESTRETCH_ELASTIQUE

struct ElastiqueStretcher  : public TimeStretcher::Stretcher
{
    ElastiqueStretcher (double sourceSampleRate, int samplesPerBlock, int numChannels,
                        TimeStretcher::Mode mode, TimeStretcher::ElastiqueProOptions options, float minFactor)
        : elastiqueMode (mode),
          elastiqueProOptions (options),
          samplesPerOutputBuffer (samplesPerBlock)
    {
        CRASH_TRACER
        jassert (sourceSampleRate > 0.0);
        int res = CElastiqueProV3If::CreateInstance (elastique, samplesPerBlock, numChannels, (float) sourceSampleRate,
                                                     getElastiqueMode (mode), minFactor);
        jassert (res == 0); juce::ignoreUnused (res);

        if (elastique == nullptr)
        {
            jassertfalse;
            TRACKTION_LOG_ERROR ("Cannot create Elastique");
        }
        else
        {
            // This must be called first, before any other functions and can not
            // be called again
            maxFramesNeeded = elastique->GetMaxFramesNeeded();

            if (mode == TimeStretcher::elastiquePro)
                elastique->SetStereoInputMode (elastiqueProOptions.midSideStereo ? CElastiqueProV3If::kMSMode : CElastiqueProV3If::kPlainStereoMode);
        }
    }

    ~ElastiqueStretcher() override
    {
        if (elastique != nullptr)
            CElastiqueProV3If::DestroyInstance (elastique);
    }

    bool isOk() const override      { return elastique != nullptr; }
    void reset() override           { elastique->Reset(); }

    bool setSpeedAndPitch (float speedRatio, float semitonesUp) override
    {
        float pitch = juce::jlimit (0.25f, 4.0f, Pitch::semitonesToRatio (semitonesUp));
        bool sync  = (elastiqueMode == TimeStretcher::elastiquePro) ? elastiqueProOptions.syncTimeStrPitchShft : false;
        int r = elastique->SetStretchPitchQFactor (speedRatio, pitch, sync);
        jassert (r == 0); juce::ignoreUnused (r);

        if (elastiqueMode == TimeStretcher::elastiquePro && elastiqueProOptions.preserveFormants)
        {
            elastique->SetEnvelopeFactor (pitch);
            elastique->SetEnvelopeOrder (elastiqueProOptions.envelopeOrder);
        }

        return r == 0;
    }

    int getFramesNeeded() const override
    {
        const int framesNeeded = elastique->GetFramesNeeded();
        jassert (framesNeeded <= maxFramesNeeded);
        return framesNeeded;
    }

    int getMaxFramesNeeded() const override
    {
        return maxFramesNeeded;
    }

    int processData (const float* const* inChannels, int numSamples, float* const* outChannels) override
    {
        CRASH_TRACER
        int err = elastique->ProcessData ((float**) inChannels, numSamples, (float**) outChannels);
        jassert (err == 0); juce::ignoreUnused (err);
        return samplesPerOutputBuffer;
    }

    int flush (float* const* outChannels) override
    {
        return elastique->FlushBuffer ((float**) outChannels);
    }

private:
    CElastiqueProV3If* elastique = nullptr;
    TimeStretcher::Mode elastiqueMode;
    TimeStretcher::ElastiqueProOptions elastiqueProOptions;
    const int samplesPerOutputBuffer;
    int maxFramesNeeded;

    static CElastiqueProV3If::ElastiqueMode_t getElastiqueMode (TimeStretcher::Mode mode)
    {
        switch (mode)
        {
            case TimeStretcher::elastiquePro:               return CElastiqueProV3If::kV3Pro;
            case TimeStretcher::elastiqueEfficient:         return CElastiqueProV3If::kV3Eff;
            case TimeStretcher::elastiqueMobile:            return CElastiqueProV3If::kV3mobile;
            case TimeStretcher::elastiqueMonophonic:        return CElastiqueProV3If::kV3Monophonic;
            case TimeStretcher::elastiqueDirectPro:         [[ fallthrough ]];
            case TimeStretcher::elastiqueDirectEfficient:   [[ fallthrough ]];
            case TimeStretcher::elastiqueDirectMobile:      [[ fallthrough ]];
            case TimeStretcher::disabled:                   [[ fallthrough ]];
            case TimeStretcher::elastiqueTransient:         [[ fallthrough ]];
            case TimeStretcher::elastiqueTonal:             [[ fallthrough ]];
            case TimeStretcher::soundtouchNormal:           [[ fallthrough ]];
            case TimeStretcher::soundtouchBetter:           [[ fallthrough ]];
            case TimeStretcher::ara:                   [[ fallthrough ]];
            case TimeStretcher::rubberbandMelodic:          [[ fallthrough ]];
            case TimeStretcher::rubberbandPercussive:       [[ fallthrough ]];
            case TimeStretcher::signalsmithDefault:         [[ fallthrough ]];
            case TimeStretcher::signalsmithCheaper:         [[ fallthrough ]];
            default:
                jassertfalse;
                return CElastiqueProV3If::kV3Pro;
        }
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ElastiqueStretcher)
};


struct ElastiqueDirectStretcher : public TimeStretcher::Stretcher
{
    ElastiqueDirectStretcher (double sourceSampleRate, int samplesPerBlock, int numChannels_,
                              TimeStretcher::Mode mode, TimeStretcher::ElastiqueProOptions options, float minFactor)
        : elastiqueMode (mode),
          elastiqueProOptions (options),
          samplesPerOutputBuffer (samplesPerBlock),
          numChannels (numChannels_),
          outputFifo (numChannels, samplesPerBlock)
    {
        CRASH_TRACER
        jassert (sourceSampleRate > 0.0);
        [[maybe_unused]] int res = CElastiqueProV3DirectIf::CreateInstance (elastique, numChannels, (float) sourceSampleRate,
                                                                            getElastiqueMode (mode), minFactor);
        jassert (res == 0);

        if (elastique == nullptr)
        {
            jassertfalse;
            TRACKTION_LOG_ERROR ("Cannot create Elastique Direct");
        }
        else
        {
            // This must be called first, before any other functions and can not
            // be called again
            maxFramesNeeded = elastique->GetMaxFramesNeeded();
            outputFifo.setSize (numChannels, maxFramesNeeded * 2);

            if (mode == TimeStretcher::elastiquePro)
                elastique->SetStereoInputMode (elastiqueProOptions.midSideStereo ? CElastiqueProV3DirectIf::kMSMode
                                                                                 : CElastiqueProV3DirectIf::kPlainStereoMode);
        }
    }

    ~ElastiqueDirectStretcher() override
    {
        if (elastique != nullptr)
            CElastiqueProV3DirectIf::DestroyInstance (elastique);
    }

    bool isOk() const override
    {
        return elastique != nullptr;
    }

    void reset() override
    {
        hasBeenReset = true;
        elastique->Reset();
        outputFifo.reset();

        newSpeedAndPitchPending = true;
    }

    bool setSpeedAndPitch (float speedRatio, float semitonesUp) override
    {
        newSpeedRatio = speedRatio;
        newSemitonesUp = semitonesUp;
        newSpeedAndPitchPending = true;
        tryToSetNewSpeedAndPitch();

        return true;
    }

    int getFramesNeeded() const override
    {
        tryToSetNewSpeedAndPitch();

        if (outputFifo.getNumReady() > samplesPerOutputBuffer)
            return 0;

        const int framesNeeded = hasBeenReset ? elastique->GetPreFramesNeeded()
                                              : elastique->GetFramesNeeded();
        jassert (framesNeeded <= maxFramesNeeded);

        return framesNeeded;
    }

    int getMaxFramesNeeded() const override
    {
        return maxFramesNeeded;
    }

    int processData (const float* const* inChannels, int numSamples, float* const* outChannels) override
    {
        CRASH_TRACER
        using namespace choc::buffer;

        if (numSamples > 0)
        {
            const auto numFrames = static_cast<FrameCount> (numSamples);
            const auto inputView = createChannelArrayView (inChannels,
                                                           static_cast<ChannelCount> (numChannels),
                                                           numFrames);

            if (std::exchange (hasBeenReset, false))
            {
                assert (numFrames == static_cast<FrameCount> (elastique->GetPreFramesNeeded()));
                processPreFrames (inputView);
            }
            else
            {
                assert (numSamples == elastique->GetFramesNeeded());
                processFrames (inputView);
            }
        }
        else
        {
            // This should only happen if there are enough frames in the fifo to return
            assert (outputFifo.getNumReady() >= samplesPerOutputBuffer);
        }

        // If enough samples are ready, output these now
        if (const int numReady = outputFifo.getNumReady(); numReady > 0)
        {
            const int numToReturn = std::min (numReady, samplesPerOutputBuffer);
            juce::AudioBuffer<float> outputView (outChannels, numChannels, numToReturn);

            if (! outputFifo.read (outputView, 0))
            {
                assert (false);
                return 0;
            }

            return outputView.getNumSamples();
        }

        jassertfalse;
        return 0;
    }

    int flush (float* const* outChannels) override
    {
        {
            AudioScratchBuffer scratchBuffer (numChannels, maxFramesNeeded);
            const int numFramesReturned = elastique->FlushBuffer ((float **) scratchBuffer.buffer.getArrayOfWritePointers());
            assert (numFramesReturned <= scratchBuffer.buffer.getNumSamples());
            assert (outputFifo.getFreeSpace() >= numFramesReturned);
            outputFifo.write (scratchBuffer.buffer, 0, numFramesReturned);
        }

        // If enough samples are ready, output these now
        if (const int numReady = outputFifo.getNumReady(); numReady > 0)
        {
            const int numToReturn = std::min (numReady, samplesPerOutputBuffer);
            juce::AudioBuffer<float> outputView (outChannels, numChannels, numToReturn);
            [[maybe_unused]] const bool success = outputFifo.read (outputView, 0);
            jassert (success);

            return outputView.getNumSamples();
        }

        return 0;
    }

private:
    CElastiqueProV3DirectIf* elastique = nullptr;
    TimeStretcher::Mode elastiqueMode;
    TimeStretcher::ElastiqueProOptions elastiqueProOptions;
    const int samplesPerOutputBuffer, numChannels;
    int maxFramesNeeded = 0;
    AudioFifo outputFifo;
    bool hasBeenReset = true;
    float newSpeedRatio, newSemitonesUp;
    mutable bool newSpeedAndPitchPending = false;

    static CElastiqueProV3DirectIf::ElastiqueVersion_t getElastiqueMode (TimeStretcher::Mode mode)
    {
        switch (mode)
        {
            case TimeStretcher::elastiqueDirectPro:         return CElastiqueProV3DirectIf::kV3Pro;
            case TimeStretcher::elastiqueDirectEfficient:   return CElastiqueProV3DirectIf::kV3Eff;
            case TimeStretcher::elastiqueDirectMobile:      return CElastiqueProV3DirectIf::kV3mobile;
            case TimeStretcher::elastiquePro:               [[ fallthrough ]];
            case TimeStretcher::elastiqueEfficient:         [[ fallthrough ]];
            case TimeStretcher::elastiqueMobile:            [[ fallthrough ]];
            case TimeStretcher::elastiqueMonophonic:        [[ fallthrough ]];
            case TimeStretcher::disabled:                   [[ fallthrough ]];
            case TimeStretcher::elastiqueTransient:         [[ fallthrough ]];
            case TimeStretcher::elastiqueTonal:             [[ fallthrough ]];
            case TimeStretcher::soundtouchNormal:           [[ fallthrough ]];
            case TimeStretcher::soundtouchBetter:           [[ fallthrough ]];
            case TimeStretcher::ara:                   [[ fallthrough ]];
            case TimeStretcher::rubberbandMelodic:          [[ fallthrough ]];
            case TimeStretcher::rubberbandPercussive:       [[ fallthrough ]];
            case TimeStretcher::signalsmithDefault:         [[ fallthrough ]];
            case TimeStretcher::signalsmithCheaper:         [[ fallthrough ]];
            default:
                jassertfalse;
                return CElastiqueProV3DirectIf::kV3Pro;
        }
    }

    void tryToSetNewSpeedAndPitch() const
    {
        if (! newSpeedAndPitchPending)
            return;

        float pitch = juce::jlimit (0.25f, 4.0f, Pitch::semitonesToRatio (newSemitonesUp));
        const bool sync = elastiqueMode == TimeStretcher::elastiqueDirectPro ? elastiqueProOptions.syncTimeStrPitchShft : false;
        const int res = elastique->SetStretchPitchQFactor (newSpeedRatio, pitch, sync);
        newSpeedAndPitchPending = res != 0;

        if (elastiqueMode == TimeStretcher::elastiqueDirectPro && elastiqueProOptions.preserveFormants)
        {
            elastique->SetEnvelopeFactor (pitch);
            elastique->SetEnvelopeOrder (elastiqueProOptions.envelopeOrder);
        }
    }

    int processPreFrames (const choc::buffer::ChannelArrayView<const float>& inFrames)
    {
        const int numInputFrames = static_cast<int> (inFrames.size.numFrames);
        assert (numInputFrames == elastique->GetPreFramesNeeded());

        AudioScratchBuffer scratchBuffer (numChannels, maxFramesNeeded);
        const int numPreProcessFrames = elastique->PreProcessData ((float **) inFrames.data.channels, numInputFrames,
                                                                   (float **) scratchBuffer.buffer.getArrayOfWritePointers(),
                                                                   samplesPerOutputBuffer >= 512 ? CElastiqueProV3DirectIf::kFastStartup
                                                                                                 : CElastiqueProV3DirectIf::kNormalStartup);

        assert (numPreProcessFrames <= scratchBuffer.buffer.getNumSamples());
        assert (outputFifo.getFreeSpace() >= numPreProcessFrames);
        outputFifo.write (scratchBuffer.buffer, 0, numPreProcessFrames);

        return numPreProcessFrames;
    }

    int processFrames (const choc::buffer::ChannelArrayView<const float>& inFrames)
    {
        const int numInputFrames = static_cast<int> (inFrames.size.numFrames);

        if (numInputFrames == 0)
            return 0;

        {
            assert (numInputFrames == elastique->GetFramesNeeded());
            [[maybe_unused]] const int err = elastique->ProcessData ((float **) inFrames.data.channels, numInputFrames);
            assert (err == 0);
        }

        for (int numProcessCalls = elastique->GetNumOfProcessCalls(); --numProcessCalls >= 0;)
        {
            [[maybe_unused]] const int err = elastique->ProcessData();
            assert (err == 0);
        }

        // N.B. GetFramesProcessed always returns a positive number until new data is supplied
        const int numFramesProcessed = elastique->GetFramesProcessed();
        AudioScratchBuffer scratchBuffer (numChannels, numFramesProcessed);
        const int numFramesReturned = elastique->GetProcessedData ((float **) scratchBuffer.buffer.getArrayOfWritePointers());
        assert (numFramesProcessed == numFramesReturned);
        assert (numFramesReturned <= scratchBuffer.buffer.getNumSamples());
        assert (outputFifo.getFreeSpace() >= numFramesReturned);
        outputFifo.write (scratchBuffer.buffer, 0, numFramesReturned);

        return numFramesReturned;
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ElastiqueDirectStretcher)
};


#endif

//==============================================================================
#if TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH

#include "../3rd_party/soundtouch/include/SoundTouch.h"

struct SoundTouchStretcher  : public TimeStretcher::Stretcher,
                              private soundtouch::SoundTouch
{
    SoundTouchStretcher (double sourceSampleRate, int samplesPerBlock,
                         int chans, bool betterQuality)
        : numChannels (chans), samplesPerOutputBuffer (samplesPerBlock)
    {
        CRASH_TRACER
        setChannels (static_cast<unsigned int> (numChannels));
        setSampleRate (static_cast<unsigned int> (sourceSampleRate));

        if (betterQuality)
        {
            setSetting (SETTING_USE_AA_FILTER, 1);
            setSetting (SETTING_AA_FILTER_LENGTH, 64);
            setSetting (SETTING_USE_QUICKSEEK, 0);
            setSetting (SETTING_SEQUENCE_MS, 60);
            setSetting (SETTING_SEEKWINDOW_MS, 25);
        }

        // SoundTouch buffers its initial latency worth of input before it emits anything and
        // that latency grows with the tempo, so size the maximum for the slowest supported
        // speed (0.25, i.e. tempo 4) plus one block's worth of input at the fastest (4)
        setTempo (1.0f / minSupportedSpeedRatio);
        maxFramesNeeded = getSetting (SETTING_INITIAL_LATENCY)
                            + juce::roundToInt (samplesPerOutputBuffer * maxSupportedSpeedRatio);
        setTempo (1.0f);
        initialLatency = getSetting (SETTING_INITIAL_LATENCY);
    }

    bool isOk() const override      { return true; }

    void reset() override
    {
        clear();
        hasProducedOutput = false;
    }

    bool setSpeedAndPitch (float speedRatio, float semitonesUp) override
    {
        setTempo (1.0f / speedRatio);
        setPitchSemiTones (semitonesUp);
        inputOutputSampleRatio = getInputOutputSampleRatio();
        initialLatency = getSetting (SETTING_INITIAL_LATENCY);

        return true;
    }

    int getFramesNeeded() const override
    {
        const int numAvailable = (int) numSamples();
        const int numRequiredForOneBlock = juce::roundToInt (samplesPerOutputBuffer * inputOutputSampleRatio);
        const int numRequiredForOutput = std::max (0, numRequiredForOneBlock - numAvailable);

        if (hasProducedOutput || numAvailable > 0)
            return numRequiredForOutput;

        // Until the first batch has been produced, SoundTouch needs its initial latency
        // worth of input buffered before it will emit anything, so ask for enough to get
        // the first block out in one go rather than reporting a single block's worth and
        // returning nothing from processData for several calls
        const int numToPrime = initialLatency + numRequiredForOneBlock - (int) numUnprocessedSamples();

        return juce::jlimit (0, maxFramesNeeded, std::max (numRequiredForOutput, numToPrime));
    }

    int getMaxFramesNeeded() const override
    {
        return maxFramesNeeded;
    }

    int processData (const float* const* inChannels, int numSamples, float* const* outChannels) override
    {
        CRASH_TRACER
        jassert (numSamples <= getFramesNeeded());
        writeInput (inChannels, numSamples);

        const int numAvailable = (int) soundtouch::SoundTouch::numSamples();
        jassert (numAvailable >= 0);

        const int numToRead = std::min (numAvailable, samplesPerOutputBuffer);

        if (numToRead > 0)
        {
            hasProducedOutput = true;
            return readOutput (outChannels, 0, numToRead);
        }

        return 0;
    }

    int flush (float* const* outChannels) override
    {
        CRASH_TRACER
        if (! hasDoneFinalBlock)
        {
            soundtouch::SoundTouch::flush();
            hasDoneFinalBlock = true;
        }

        const int numAvailable = (int) numSamples();
        const int numToRead = std::min (numAvailable, samplesPerOutputBuffer);

        return readOutput (outChannels, 0, numToRead);
    }

private:
    // Speed ratios outside this range still work but getFramesNeeded is clamped to
    // getMaxFramesNeeded so the first block may take more than one process call
    static constexpr float minSupportedSpeedRatio = 0.25f, maxSupportedSpeedRatio = 4.0f;

    int numChannels = 0, samplesPerOutputBuffer = 0;
    int maxFramesNeeded = 0, initialLatency = 0;
    bool hasDoneFinalBlock = false, hasProducedOutput = false;
    double inputOutputSampleRatio = 1.0;

    int readOutput (float* const* outChannels, int offset, int numNeeded)
    {
        float* interleaved = ptrBegin();
        auto num = std::min (numNeeded, (int) numSamples());

        for (int chan = 0; chan < numChannels; ++chan)
        {
            const float* src = interleaved + chan;
            float* dest = outChannels[chan] + offset;

            for (int i = 0; i < num; ++i)
            {
                dest[i] = *src;
                src += numChannels;
            }
        }

        receiveSamples (static_cast<unsigned int> (num));
        return num;
    }

    void writeInput (const float* const* inChannels, int numSamples)
    {
        if (numChannels > 1)
        {
            AudioScratchBuffer scratch (1, numSamples * numChannels);
            float* interleaved = scratch.buffer.getWritePointer(0);

            for (int chan = 0; chan < numChannels; ++chan)
            {
                float* dest = interleaved + chan;
                const float* src = inChannels[chan];

                for (int i = 0; i < numSamples; ++i)
                {
                    *dest = src[i];
                    dest += numChannels;
                }
            }

            putSamples (interleaved, static_cast<unsigned int> (numSamples));
        }
        else
        {
            putSamples (inChannels[0], static_cast<unsigned int> (numSamples));
        }
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoundTouchStretcher)
};
#endif

//==============================================================================
#if TRACKTION_ENABLE_TIMESTRETCH_RUBBERBAND

#ifdef __GNUC__
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wextra-semi"
 #pragma GCC diagnostic ignored "-Wshadow"
 #pragma GCC diagnostic ignored "-Wsign-compare"
 #pragma GCC diagnostic ignored "-Wcast-align"
 #if __clang__
  #pragma GCC diagnostic ignored "-Wdeprecated-copy-with-user-provided-dtor"
 #else
  #pragma GCC diagnostic ignored "-Wunused-but-set-variable"
 #endif
 #pragma GCC diagnostic ignored "-Wzero-as-null-pointer-constant"
 #pragma GCC diagnostic ignored "-Wunused-variable"
 #pragma GCC diagnostic ignored "-Wunused-parameter"
 #pragma GCC diagnostic ignored "-Wpedantic"
 #pragma GCC diagnostic ignored "-Wunknown-pragmas"
 #pragma GCC diagnostic ignored "-Wswitch-enum"
 #pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif

#if JUCE_WINDOWS
 #pragma warning (push)
 #pragma warning (disable: 4456)
#endif

#define WIN32_LEAN_AND_MEAN 1
#define Point CarbonDummyPointName
#define Component CarbonDummyCompName

} // namespace tracktion::inline engine
#if TRACKTION_BUILD_RUBBERBAND
 #if __has_include(<rubberband/single/RubberBandSingle.cpp>)
  #include <rubberband/single/RubberBandSingle.cpp>
 #elif __has_include("../3rd_party/rubberband/single/RubberBandSingle.cpp")
  #include "../3rd_party/rubberband/single/RubberBandSingle.cpp"
 #else
  #error "TRACKTION_BUILD_RUBBERBAND enabled but not found in the search path!"
 #endif
#else
 #if __has_include(<rubberband/rubberband/RubberBandStretcher.h>)
  #include <rubberband/rubberband/RubberBandStretcher.h>
 #elif __has_include("../3rd_party/rubberband/rubberband/RubberBandStretcher.h")
  #include "../3rd_party/rubberband/rubberband/RubberBandStretcher.h"
 #else
  #error "TRACKTION_ENABLE_TIMESTRETCH_RUBBERBAND enabled but not found in the search path!"
 #endif
#endif
namespace tracktion::inline engine {

#undef WIN32_LEAN_AND_MEAN
#undef Point
#undef Component

#if JUCE_WINDOWS
 #pragma warning (pop)
#endif

#ifdef __GNUC__
 #pragma GCC diagnostic pop
#endif

struct RubberBandStretcher  : public TimeStretcher::Stretcher
{
    static int getOptionFlags (bool percussive)
    {
        if (percussive)
            return RubberBand::RubberBandStretcher::OptionProcessRealTime
                | RubberBand::RubberBandStretcher::OptionPitchHighConsistency
                | RubberBand::RubberBandStretcher::PercussiveOptions;

        return RubberBand::RubberBandStretcher::OptionProcessRealTime
            | RubberBand::RubberBandStretcher::OptionPitchHighConsistency
            | RubberBand::RubberBandStretcher::OptionWindowShort;
    }

    RubberBandStretcher (double sourceSampleRate, int samplesPerBlock, int numChannels, bool percussive)
        : rubberBandStretcher ((size_t) sourceSampleRate, (size_t) numChannels,
                               getOptionFlags (percussive)),
          samplesPerOutputBuffer (samplesPerBlock)
    {
    }

    bool isOk() const override
    {
        return true;
    }

    void reset() override
    {
        rubberBandStretcher.reset();

        // Resetting the stretcher restores its start delay so the padding and
        // dropping needs to be set up again by the next setSpeedAndPitch call,
        // and a new stream will need its final block marking again when flushed
        numSamplesToDrop = -1;
        hasDoneFinalBlock = false;
    }

    bool setSpeedAndPitch (float speedRatio, float semitonesUp) override
    {
        const float pitch = juce::jlimit (0.25f, 4.0f, tracktion::engine::Pitch::semitonesToRatio (semitonesUp));

        rubberBandStretcher.setPitchScale (pitch);
        rubberBandStretcher.setTimeRatio (speedRatio);

        if (numSamplesToDrop == -1)
        {
            // This is the first speed and pitch change so set up the padding and dropping
            numSamplesToDrop = int (rubberBandStretcher.getStartDelay());
            int numSamplesToPad = static_cast<size_t> (rubberBandStretcher.getPreferredStartPad());

            if (numSamplesToPad > 0)
            {
                AudioScratchBuffer scratch (int (rubberBandStretcher.getChannelCount()), samplesPerOutputBuffer);
                scratch.buffer.clear();

                while (numSamplesToPad > 0)
                {
                    const int numThisTime = std::min (numSamplesToPad, samplesPerOutputBuffer);
                    rubberBandStretcher.process (scratch.buffer.getArrayOfReadPointers(), numThisTime, false);
                    numSamplesToPad -= numThisTime;
                }
            }

            jassert (numSamplesToPad == 0);
        }

        const bool r = rubberBandStretcher.getPitchScale() == pitch
                    && rubberBandStretcher.getTimeRatio() == speedRatio;
        jassert (r);
        juce::ignoreUnused (r);

        return r;
    }

    int getFramesNeeded() const override
    {
        // This number of frames required for the first block of output samples was found by
        // trial and error because getSamplesRequired() doesn't seem to return enough for the
        // first block.
        // The x6 was found to be ok to process at time ratios of 0.5 - 2.0
        const int numFramesRequired = static_cast<int> (rubberBandStretcher.getSamplesRequired());
        return numSamplesToDrop > 0 ? std::min (numFramesRequired * 6, getMaxFramesNeeded())
                                    : numFramesRequired;
    }

    int getMaxFramesNeeded() const override
    {
        return maxFramesNeeded;
    }

    int processData (const float* const* inChannels, int numSamples, float* const* outChannels) override
    {
        jassert (numSamples <= getFramesNeeded());
        rubberBandStretcher.process (inChannels, (size_t) numSamples, false);

        // Once there is output, read this in to the output buffer
        int numAvailable = rubberBandStretcher.available();
        jassert (numAvailable >= 0);

        if (numSamplesToDrop > 0)
        {
            auto numToDropThisTime = std::min (numSamplesToDrop, std::min (numAvailable, samplesPerOutputBuffer));
            rubberBandStretcher.retrieve (outChannels, (size_t) numToDropThisTime);
            numSamplesToDrop -= numToDropThisTime;
            jassert (numSamplesToDrop >= 0);

            numAvailable -= numToDropThisTime;
        }

        if (numAvailable > 0)
            return (int) rubberBandStretcher.retrieve (outChannels, (size_t) std::min (numAvailable, samplesPerOutputBuffer));

        return 0;
    }

    int flush (float* const* outChannels) override
    {
        // Empty the FIFO in to the stretcher and mark the last block as final
        if (! hasDoneFinalBlock)
        {
            float* inChannels[32] = { nullptr };
            rubberBandStretcher.process (inChannels, 0, true);
            hasDoneFinalBlock = true;
        }

        // Then get the rest of the data out of the stretcher
        const int numAvailable = rubberBandStretcher.available();
        const int numThisBlock = std::min (numAvailable, samplesPerOutputBuffer);

        if (numThisBlock > 0)
            return (int) rubberBandStretcher.retrieve (outChannels, (size_t) numThisBlock);

        return 0;
    }

private:
    RubberBand::RubberBandStretcher rubberBandStretcher;
    const int maxFramesNeeded = 8192;
    const int samplesPerOutputBuffer = 0;
    int numSamplesToDrop = -1;
    bool hasDoneFinalBlock = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RubberBandStretcher)
};

#endif // TRACKTION_ENABLE_TIMESTRETCH_RUBBERBAND

//==============================================================================
#if TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH

#ifdef __GNUC__
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wshadow"
 #pragma GCC diagnostic ignored "-Wzero-as-null-pointer-constant"
 #pragma GCC diagnostic ignored "-Wunused-parameter"
 #pragma GCC diagnostic ignored "-Wfloat-conversion"
 #if __clang__
  #pragma GCC diagnostic ignored "-Wimplicit-float-conversion"
  #pragma GCC diagnostic ignored "-Wimplicit-int-float-conversion"
  #pragma GCC diagnostic ignored "-Wshorten-64-to-32"
 #endif
#endif

#if JUCE_WINDOWS
 #pragma warning (push)
 #pragma warning (disable: 4127 4244 4267 4305 4456)
#endif

} // namespace tracktion::inline engine
#if __has_include(<signalsmith-stretch/signalsmith-stretch.h>)
 #include <signalsmith-stretch/signalsmith-stretch.h>
#elif __has_include("../3rd_party/signalsmith-stretch/signalsmith-stretch.h")
 #include "../3rd_party/signalsmith-stretch/signalsmith-stretch.h"
#else
 #error "TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH enabled but not found in the search path!"
#endif
namespace tracktion::inline engine {

#if JUCE_WINDOWS
 #pragma warning (pop)
#endif

#ifdef __GNUC__
 #pragma GCC diagnostic pop
#endif

struct SignalsmithStretcher  : public TimeStretcher::Stretcher
{
    SignalsmithStretcher (double sourceSampleRate, int samplesPerBlock, int numChannels_,
                          TimeStretcher::Mode mode, bool realtime)
        : numChannels (numChannels_),
          samplesPerOutputBuffer (samplesPerBlock)
    {
        CRASH_TRACER

        const bool splitComputation = realtime;

        if (mode == TimeStretcher::signalsmithCheaper)
            stretch.presetCheaper (numChannels, static_cast<float> (sourceSampleRate), splitComputation);
        else
            stretch.presetDefault (numChannels, static_cast<float> (sourceSampleRate), splitComputation);
    }

    bool isOk() const override      { return true; }

    void reset() override
    {
        stretch.reset();
        inputCarry = 0.0;
        hasDoneFinalBlock = false;
    }

    bool setSpeedAndPitch (float speedRatio_, float semitonesUp) override
    {
        speedRatio = speedRatio_;
        stretch.setTransposeSemitones (semitonesUp);
        return true;
    }

    int getFramesNeeded() const override
    {
        // Max Studio: the fraction rounded off each block is carried to the next one; rounding every block on
        // its own made the content run up to 0.2 % off its speed (x0.9: 230 of 230.4 frames per 256), so a long
        // warped segment drifted late or early by tens of ms (measured, maxdsp/tools/warp_prime_test.cpp)
        return juce::jmax (0, (int) std::floor (samplesPerOutputBuffer / speedRatio + inputCarry + 0.5));
    }

    int getMaxFramesNeeded() const override
    {
        return stretch.inputLatency() + stretch.outputLatency();
    }

    int processData (const float* const* inChannels, int numSamples, float* const* outChannels) override
    {
        CRASH_TRACER
        stretch.process (inChannels, numSamples, outChannels, samplesPerOutputBuffer);
        inputCarry = juce::jlimit (-1.0, 1.0, inputCarry + samplesPerOutputBuffer / (double) speedRatio - numSamples);
        return samplesPerOutputBuffer;
    }

    int flush (float* const* outChannels) override
    {
        if (hasDoneFinalBlock)
            return 0;

        hasDoneFinalBlock = true;
        stretch.flush (outChannels, samplesPerOutputBuffer);
        return samplesPerOutputBuffer;
    }

    int getLatencySamples() const override
    {
        return stretch.inputLatency() + stretch.outputLatency();
    }

    // Max Studio: the input latency is in source frames, so it plays out at the playback speed like the lead-in;
    // only the output latency is in output frames. Summing them 1:1 put warped audio up to 43 ms late at x0.8
    // and 36 ms early at x1.25 after every marker (measured: click train, centroid of each click; now 0 at
    // x0.8 / x1.0 / x1.25 - maxdsp/tools/warp_prime_test.cpp)
    int getPrimeDiscard (int leadIn) const override
    {
        return (int) std::llround ((leadIn + stretch.inputLatency()) * (double) speedRatio) + stretch.outputLatency();
    }

private:
    signalsmith::stretch::SignalsmithStretch<float> stretch;
    double inputCarry = 0.0;
    int numChannels = 0;
    const int samplesPerOutputBuffer;
    float speedRatio = 1.0f;
    bool hasDoneFinalBlock = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SignalsmithStretcher)
};


//==============================================================================
// Max Studio "Soloist" - for a single voice (vocal, sax, bass...), like the "monophonic / soloist" modes of
// the big DAWs. A phase vocoder (Signalsmith, RubberBand) smears a stretched voice ("phasy", metallic);
// this one cuts the audio in overlapping pieces and joins every piece where its waveform matches the one
// before it best (WSOLA: waveform-similarity overlap-add), so each pitch period stays intact and the voice
// keeps its body and consonants. All channels are cut at the same places (the stereo image stays).
// A pitch change goes through Signalsmith (it keeps the formants).
struct SoloistStretcher  : public TimeStretcher::Stretcher
{
    SoloistStretcher (double sourceSampleRate, int samplesPerBlock, int numChannels_, bool realtime)
        : numChannels (juce::jmax (1, numChannels_)), sampleRate (sourceSampleRate),
          samplesPerOutputBuffer (samplesPerBlock),
          pitchFallback (sourceSampleRate, samplesPerBlock, numChannels_, TimeStretcher::signalsmithDefault, realtime)
    {
        frameLen = juce::jmax (256, (int) std::round (sampleRate * 0.030)) & ~1;      // 30 ms pieces
        hop = frameLen / 2;
        tolerance = (int) std::round (sampleRate * 0.0125);                          // search +-12.5 ms (periods down to 80 Hz)
        maxHold = (int) std::round (sampleRate * 0.035);
        hissLimit = (float) (4.0 * std::pow (std::sin (juce::MathConstants<double>::twoPi * 0.5 * 2300.0 / sampleRate), 2.0));
        window.resize ((size_t) frameLen);
        for (int i = 0; i < frameLen; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) frameLen);
        in.resize ((size_t) numChannels);
        acc.resize ((size_t) numChannels);
        ready.resize ((size_t) numChannels);
        reset();
    }

    bool isOk() const override { return true; }

    int lookahead() const { return frameLen + maxHold + 4; }           // (what the pieces may reach; the reported latency is its own, below)

    void reset() override
    {
        for (auto& v : in) v.clear();
        mono.clear();
        for (auto& v : acc) v.assign ((size_t) frameLen, 0.0f);
        accWeight.assign ((size_t) frameLen, 0.0f);
        for (auto& v : ready) v.clear();
        inStart = 0; totalIn = 0;
        idealPos = 0.0; prevSel = -1; joinMatch = 1.0f;
        outProduced = 0; zerosLeft = -1;
        pitchFallback.reset();
        hasDoneFinalBlock = false;
    }

    bool setSpeedAndPitch (float speedRatio_, float semitonesUp) override
    {
        ratio = juce::jlimit (0.05f, 20.0f, speedRatio_);
        semitones = semitonesUp;
        pitchFallback.setSpeedAndPitch (speedRatio_, semitonesUp);
        if (zerosLeft < 0)
        {
            // the host feeds us from (position - latency) and throws away 2 x latency of output, assuming
            // 1:1; this lead-in makes the next output line up with its position at any speed.
            // (2026-11-13) measured on a 205 s vocal (envelope cross-correlation, maxdsp/tools/warp_prime_test.cpp):
            // the old "- (tolerance + 4)" put the voice 6-22 ms EARLY (x1.25 .. x0.8, 12.7 ms at x1); the pieces'
            // own placement needs 35.4 ms x (ratio - 1) more - now within 1.3 ms at x0.8 / 0.9 / 1 / 1.1 / 1.25
            const int lat = getLatencySamples();
            zerosLeft = juce::jmax (0, (int) std::round (lat * (2.0 - ratio) + std::round (sampleRate * 0.0354) * (ratio - 1.0)));
        }
        return true;
    }

    bool usingFallback() const { return std::abs (semitones) > 0.001f; }

    int getFramesNeeded() const override
    {
        if (usingFallback()) return pitchFallback.getFramesNeeded();
        // input for the next block of output, plus the look-ahead the matching needs
        const int outAfter = (int) ready[0].size() + juce::jmax (0, zerosLeft);
        const int stillToMake = juce::jmax (0, samplesPerOutputBuffer - outAfter);
        const double needUpTo = idealPos + (double) (stillToMake + hop) / ratio + lookahead();
        return juce::jlimit (0, getMaxFramesNeeded(), (int) std::ceil (needUpTo - (double) totalIn));
    }

    int getMaxFramesNeeded() const override
    {
        return juce::jmax (pitchFallback.getMaxFramesNeeded(), (int) std::ceil (samplesPerOutputBuffer * 20.0) + 2 * lookahead() + hop * 20);
    }

    int processData (const float* const* inChannels, int numSamples, float* const* outChannels) override
    {
        if (usingFallback()) return pitchFallback.processData (inChannels, numSamples, outChannels);

        // take the input
        for (int c = 0; c < numChannels; ++c)
            in[(size_t) c].insert (in[(size_t) c].end(), inChannels[juce::jmin (c, numChannels - 1)], inChannels[juce::jmin (c, numChannels - 1)] + numSamples);
        for (int i = 0; i < numSamples; ++i)
        {
            float m = 0;
            for (int c = 0; c < numChannels; ++c) m += inChannels[c][i];
            mono.push_back (m / (float) numChannels);
        }
        totalIn += numSamples;

        // make pieces while there is input for them
        while ((int) ready[0].size() < samplesPerOutputBuffer && idealPos + lookahead() <= (double) totalIn)
            makeFrame();

        // hand out one block: first the lead-in, then the joined pieces
        int o = 0;
        while (o < samplesPerOutputBuffer && zerosLeft > 0)
        {
            for (int c = 0; c < numChannels; ++c) outChannels[c][o] = 0.0f;
            ++o; --zerosLeft;
        }
        const int avail = juce::jmin ((int) ready[0].size(), samplesPerOutputBuffer - o);
        for (int c = 0; c < numChannels; ++c)
        {
            auto& r = ready[(size_t) c];
            std::copy (r.begin(), r.begin() + avail, outChannels[c] + o);
            r.erase (r.begin(), r.begin() + avail);
            std::fill (outChannels[c] + o + avail, outChannels[c] + samplesPerOutputBuffer, 0.0f);
        }
        trimInput();
        return samplesPerOutputBuffer;
    }

    int flush (float* const* outChannels) override
    {
        if (usingFallback()) return pitchFallback.flush (outChannels);
        if (hasDoneFinalBlock) return 0;
        hasDoneFinalBlock = true;
        // whatever is still in the overlap buffer
        for (int c = 0; c < numChannels; ++c)
            for (int i = 0; i < samplesPerOutputBuffer; ++i)
            {
                float v = 0;
                if (i < (int) ready[(size_t) c].size()) v = ready[(size_t) c][(size_t) i];
                else if (i - (int) ready[(size_t) c].size() < frameLen)
                {
                    auto k = (size_t) (i - (int) ready[(size_t) c].size());
                    v = accWeight[k] > 1.0e-3f ? acc[(size_t) c][k] / accWeight[k] : 0.0f;
                }
                outChannels[c][i] = v;
            }
        return samplesPerOutputBuffer;
    }

    int getLatencySamples() const override
    {
        return usingFallback() ? pitchFallback.getLatencySamples() : frameLen + tolerance + 4 + hop;
    }

    // (the lead-in zeros above already line the output up for the plain sum; the fallback has its own)
    // (2026-12-26, sound-4) ... for a lead-in of one whole latency. At the start of a file there is less: what is there plays out
    // at the playback speed, so a voice from the start of its file was 13 - 16 ms early at x0.8 and 5 ms late at x1.1
    int getPrimeDiscard (int leadIn) const override
    {
        return usingFallback() ? pitchFallback.getPrimeDiscard (leadIn)
                               : std::max (0, (int) std::llround (getLatencySamples() * (2.0 - (double) ratio) + leadIn * (double) ratio));
    }

private:
    const int numChannels;
    const double sampleRate;
    const int samplesPerOutputBuffer;
    int frameLen = 1440, hop = 720, tolerance = 600, maxHold = 1680;
    float hissLimit = 0.09f, joinMatch = 1.0f;
    static constexpr float driftPenalty = 0.1f;      // (308) tuned with maxdsp/tools/stretch_harness + warp_measure (x0.8 / 1.25 / 1.5: on-time like Live Complex Pro, quality kept)
    std::vector<float> window, mono, accWeight;
    std::vector<std::vector<float>> in, acc, ready;
    juce::int64 inStart = 0, totalIn = 0, outProduced = 0;
    double idealPos = 0.0;
    juce::int64 prevSel = -1;
    float ratio = 1.0f, semitones = 0.0f;
    int zerosLeft = -1;
    bool hasDoneFinalBlock = false;
    SignalsmithStretcher pitchFallback;

    float monoAt (juce::int64 pos) const
    {
        auto i = pos - inStart;
        return (i >= 0 && i < (juce::int64) mono.size()) ? mono[(size_t) i] : 0.0f;
    }

    // normalised similarity of the audio at a and b over len samples (step: coarse search)
    float similarity (juce::int64 a, juce::int64 b, int len, int step) const
    {
        double ab = 0, aa = 0, bb = 0;
        for (int i = 0; i < len; i += step)
        {
            auto x = (double) monoAt (a + i), y = (double) monoAt (b + i);
            ab += x * y; aa += x * x; bb += y * y;
        }
        return aa * bb > 1.0e-12 ? (float) (ab / std::sqrt (aa * bb)) : 0.0f;
    }

    // the sound's "brightness" (energy of its slope / energy: grows with frequency) over one hop; 0 for silence
    float brightness (juce::int64 a) const
    {
        double d = 0, e = 0;
        for (int i = 1; i < hop; ++i)
        {
            const auto x = (double) monoAt (a + i), y = x - (double) monoAt (a + i - 1);
            e += x * x; d += y * y;
        }
        return e / hop > 1.0e-6 ? (float) (d / e) : 0.0f;               // (under -60 dBFS: not looked at)
    }

    void makeFrame()
    {
        auto ideal = (juce::int64) std::llround (idealPos);
        juce::int64 sel = ideal;
        if (prevSel >= 0)
        {
            // the audio that would naturally follow the previous piece: find where the input looks most like it
            const auto natural = prevSel + hop;
            const int len = hop;
            // (2026-12-23, user: "the stretch breaks S and SH") a hiss has no period to match: joined every 15 ms it
            // got a dip in its level at each join and pieces heard twice. So S, SH, F, breaths and attacks are copied as they
            // are (the next piece is the one that follows), and the vowels after them take up the stretch
            const auto away = std::abs (natural - ideal);
            auto lo = juce::jmax (inStart, ideal - tolerance), hi = ideal + tolerance;
            if (away <= maxHold) { lo = juce::jmax (inStart, juce::jmin (lo, natural)); hi = juce::jmax (hi, natural); }
            // (308) the ideal place wins unless another one matches clearly better. Before, silence (every similarity
            // 0) picked the first place searched, ideal - 12.5 ms, so words after a pause landed up to 12.5 ms early and
            // even a 1:1 clip was not the original (measured: null -4 dB against the source, now bit-exact)
            constexpr float margin = 1.0e-3f;
            double naturalEnergy = 0;
            for (int i = 0; i < len; i += 4) { auto v = (double) monoAt (natural + i); naturalEnergy += v * v; }
            const bool quiet = naturalEnergy / (len / 4) < 1.0e-8;          // under -80 dBFS: nothing to match, keep time
            float best = quiet ? 2.0f : similarity (ideal, natural, len, 4);
            juce::int64 bestPos = ideal;
            // a place far from the ideal one pays a little (keeps words on time; the match still wins when clearly better)
            auto pull = [&] (juce::int64 p) { return driftPenalty * (float) std::abs (p - ideal) / (float) tolerance; };
            for (auto p = lo; p <= hi; p += 4)                     // coarse
            {
                auto s = similarity (p, natural, len, 4) - pull (p);
                if (s > best + margin) { best = s; bestPos = p; }
            }
            best = quiet ? 2.0f : similarity (bestPos, natural, len, 1) - pull (bestPos);
            const auto centre = bestPos;
            for (auto p = juce::jmax (lo, centre - 4); ! quiet && p <= juce::jmin (hi, centre + 4); ++p)   // fine
            {
                auto s = similarity (p, natural, len, 1) - pull (p);
                if (s > best + margin || (s >= best - margin && std::abs (p - ideal) < std::abs (bestPos - ideal) && s >= best))
                    { best = s; bestPos = p; }
            }
            sel = bestPos;

            if (! quiet && sel != natural)
            {
                const float match = similarity (sel, natural, len, 1);
                const bool hiss = juce::jmax (brightness (natural), brightness (ideal)) > hissLimit;

                if ((hiss && match < 0.85f && away <= maxHold) || (match < 0.5f && away <= tolerance / 2))
                    sel = natural;
            }

            // two sounds that are not alike lose up to 3 dB in the middle of a join: given back by how alike they are
            joinMatch = (quiet || sel == natural) ? 1.0f : juce::jlimit (0.0f, 1.0f, similarity (sel, natural, len, 1));
        }
        // overlap-add the windowed piece (weighted, so the level stays even whatever the overlap)
        for (int c = 0; c < numChannels; ++c)
        {
            auto& src = in[(size_t) c];
            auto& a = acc[(size_t) c];
            for (int i = 0; i < frameLen; ++i)
            {
                auto k = sel + i - inStart;
                auto x = (k >= 0 && k < (juce::int64) src.size()) ? src[(size_t) k] : 0.0f;
                a[(size_t) i] += x * window[(size_t) i];
            }
        }
        for (int i = 0; i < frameLen; ++i) accWeight[(size_t) i] += window[(size_t) i];
        // the first hop is finished: move it out
        const bool level = joinMatch < 0.999f;
        for (int c = 0; c < numChannels; ++c)
        {
            auto& a = acc[(size_t) c];
            for (int i = 0; i < hop; ++i)
            {
                float v = accWeight[(size_t) i] > 1.0e-3f ? a[(size_t) i] / accWeight[(size_t) i] : 0.0f;
                if (level)
                {
                    const float w = window[(size_t) i], u = 1.0f - w;
                    v /= std::sqrt (w * w + u * u + 2.0f * joinMatch * w * u);
                }
                ready[(size_t) c].push_back (v);
            }
            std::move (a.begin() + hop, a.end(), a.begin());
            std::fill (a.end() - hop, a.end(), 0.0f);
        }
        std::move (accWeight.begin() + hop, accWeight.end(), accWeight.begin());
        std::fill (accWeight.end() - hop, accWeight.end(), 0.0f);
        outProduced += hop;
        prevSel = sel;
        idealPos += (double) hop / ratio;
    }

    void trimInput()
    {
        auto keepFrom = juce::jmin (prevSel >= 0 ? prevSel : inStart, (juce::int64) std::floor (idealPos) - tolerance) - 8;
        auto drop = keepFrom - inStart;
        if (drop > 4096)
        {
            for (auto& v : in) v.erase (v.begin(), v.begin() + drop);
            mono.erase (mono.begin(), mono.begin() + drop);
            inStart += drop;
        }
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoloistStretcher)
};

// Registers Signalsmith Stretch's licence with the list the host app shows in
// its about box. MIT only asks that the notice ships with the binary.
} // namespace tracktion::inline engine
#include "../../3rd_party/choc/choc/text/choc_OpenSourceLicenseList.h"

CHOC_REGISTER_OPEN_SOURCE_LICENCE (SignalsmithStretch, R"LICENCE(
Signalsmith Stretch - https://signalsmith-audio.co.uk/code/stretch/

MIT License

Copyright (c) 2022 Geraint Luff / Signalsmith Audio Ltd.
Copyright (c) 2025 Signalsmith Audio (signalsmith-linear)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
)LICENCE")

namespace tracktion::inline engine {

#endif // TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH

//==============================================================================
TimeStretcher::TimeStretcher() {}
TimeStretcher::~TimeStretcher() {}

static juce::String getARADefault()                 { return "ARA"; }
static juce::String getElastiquePro()               { return "Elastique (" + TRANS("Pro") + ")"; }
static juce::String getElastiqueEfficeint()         { return "Elastique (" + TRANS("Efficient") + ")"; }
static juce::String getElastiqueMobile()            { return "Elastique (" + TRANS("Mobile") + ")"; }
static juce::String getElastiqueMono()              { return "Elastique (" + TRANS("Monophonic") + ")"; }
static juce::String getSoundTouchNormal()           { return "SoundTouch (" + TRANS("Normal") + ")"; }
static juce::String getSoundTouchBetter()           { return "SoundTouch (" + TRANS("Better") + ")"; }
static juce::String getRubberBandMelodic()          { return "RubberBand (" + TRANS("Melodic") + ")"; }
static juce::String getRubberBandPercussive()       { return "RubberBand (" + TRANS("Percussive") + ")"; }
static juce::String getElastiqueDirectPro()         { return "Elastique Direct (" + TRANS("Pro") + ")"; }
static juce::String getElastiqueDirectEfficeint()   { return "Elastique Direct (" + TRANS("Efficient") + ")"; }
static juce::String getElastiqueDirectMobile()      { return "Elastique Direct (" + TRANS("Mobile") + ")"; }
static juce::String getSignalsmithDefault()          { return "Signalsmith (" + TRANS("Default") + ")"; }
static juce::String getSignalsmithCheaper()          { return "Signalsmith (" + TRANS("Cheaper") + ")"; }
static juce::String getMaxSoloist()                  { return "Soloist (" + TRANS("Monophonic voice") + ")"; }

TimeStretcher::Mode TimeStretcher::checkModeIsAvailable (Mode m)
{
    switch (m)
    {
        case elastiqueTransient:
        case elastiqueTonal:
       #if ! TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH
        case soundtouchNormal:
        case soundtouchBetter:
       #endif
       #if ! TRACKTION_ENABLE_TIMESTRETCH_ELASTIQUE
        case elastiquePro:
        case elastiqueEfficient:
        case elastiqueMobile:
        case elastiqueMonophonic:
        case elastiqueDirectPro:
        case elastiqueDirectEfficient:
        case elastiqueDirectMobile:
       #endif
       #if ! TRACKTION_ENABLE_TIMESTRETCH_RUBBERBAND
        case rubberbandMelodic:
        case rubberbandPercussive:
       #endif
       #if ! TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH
        case signalsmithDefault:
        case signalsmithCheaper:
       #endif
            return defaultMode;
       #if TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH
        case signalsmithDefault:
        case signalsmithCheaper:
        case maxSoloist:
            return m;
       #endif
       #if TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH
        case soundtouchNormal:
        case soundtouchBetter:
            return m;
       #endif
       #if TRACKTION_ENABLE_TIMESTRETCH_ELASTIQUE
        case elastiquePro:
        case elastiqueEfficient:
        case elastiqueMobile:
        case elastiqueMonophonic:
        case elastiqueDirectPro:
        case elastiqueDirectEfficient:
        case elastiqueDirectMobile:
            return m;
       #endif
       #if TRACKTION_ENABLE_TIMESTRETCH_RUBBERBAND
        case rubberbandMelodic:
        case rubberbandPercussive:
            return m;
       #endif
        case disabled:
        case ara:
        default:
            return m;
    }
}

juce::StringArray TimeStretcher::getPossibleModes (Engine& e, bool excludeARA)
{
    juce::StringArray s;

   #if TRACKTION_ENABLE_TIMESTRETCH_ELASTIQUE
    s.add (getElastiquePro());
    s.add (getElastiqueEfficeint());
    s.add (getElastiqueMobile());
    s.add (getElastiqueMono());
    s.add (getElastiqueDirectPro());
    s.add (getElastiqueDirectEfficeint());
    s.add (getElastiqueDirectMobile());
   #endif

   #if TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH
    s.add (getSoundTouchNormal());
    s.add (getSoundTouchBetter());
   #endif

   #if TRACKTION_ENABLE_TIMESTRETCH_RUBBERBAND
    s.add (getRubberBandMelodic());
    s.add (getRubberBandPercussive());
   #endif

   #if TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH
    s.add (getSignalsmithDefault());
    s.add (getSignalsmithCheaper());
    s.add (getMaxSoloist());
   #endif

   #if TRACKTION_ENABLE_ARA
    if (! excludeARA)
    {
        // Add each ARA-compatible plugin by name
        for (const auto& desc : e.getPluginManager().getARACompatiblePlugDescriptions())
            s.add (desc.name);
    }
   #else
    juce::ignoreUnused (e, excludeARA);
   #endif

    return s;
}

TimeStretcher::Mode TimeStretcher::getModeFromName (Engine& e, const juce::String& name)
{
   #if TRACKTION_ENABLE_TIMESTRETCH_ELASTIQUE
    if (name == getElastiquePro())              return elastiquePro;
    if (name == getElastiqueEfficeint())        return elastiqueEfficient;
    if (name == getElastiqueMobile())           return elastiqueMobile;
    if (name == getElastiqueMono())             return elastiqueMonophonic;
    if (name == getElastiqueDirectPro())        return elastiqueDirectPro;
    if (name == getElastiqueDirectEfficeint())  return elastiqueDirectEfficient;
    if (name == getElastiqueDirectMobile())     return elastiqueDirectMobile;
   #endif

   #if TRACKTION_ENABLE_TIMESTRETCH_RUBBERBAND
     if (name == getRubberBandMelodic())    return rubberbandMelodic;
     if (name == getRubberBandPercussive()) return rubberbandPercussive;
   #endif

   #if TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH
    if (name == getSoundTouchNormal())      return soundtouchNormal;
    if (name == getSoundTouchBetter())      return soundtouchBetter;
   #endif

   #if TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH
    if (name == getSignalsmithDefault())    return signalsmithDefault;
    if (name == getSignalsmithCheaper())    return signalsmithCheaper;
    if (name == getMaxSoloist())            return maxSoloist;
   #endif

   #if TRACKTION_ENABLE_ARA
    // Check if the name matches any ARA-compatible plugin
    for (const auto& desc : e.getPluginManager().getARACompatiblePlugDescriptions())
        if (name == desc.name)
            return ara;
   #endif

    return getPossibleModes (e, false).contains (name) ? defaultMode
                                                       : disabled;
}

juce::String TimeStretcher::getNameOfMode (const Mode mode)
{
    switch (mode)
    {
        case elastiquePro:              return getElastiquePro();
        case elastiqueEfficient:        return getElastiqueEfficeint();
        case elastiqueMobile:           return getElastiqueMobile();
        case elastiqueMonophonic:       return getElastiqueMono();
        case elastiqueDirectPro:        return getElastiqueDirectPro();
        case elastiqueDirectEfficient:  return getElastiqueDirectEfficeint();
        case elastiqueDirectMobile:     return getElastiqueDirectMobile();
        case soundtouchNormal:          return getSoundTouchNormal();
        case soundtouchBetter:          return getSoundTouchBetter();
        case rubberbandMelodic:         return getRubberBandMelodic();
        case rubberbandPercussive:      return getRubberBandPercussive();
        case signalsmithDefault:        return getSignalsmithDefault();
        case signalsmithCheaper:        return getSignalsmithCheaper();
        case maxSoloist:                return getMaxSoloist();
        case ara:                       return getARADefault();
        case disabled:
        case elastiqueTransient:
        case elastiqueTonal:
        default:                        jassertfalse; break;
    }

    return {};
}

bool TimeStretcher::isARA (Mode mode)
{
   #if TRACKTION_ENABLE_ARA
    return mode == ara;
   #else
    juce::ignoreUnused (mode);
    return false;
   #endif
}

bool TimeStretcher::isInitialised() const
{
    return stretcher != nullptr;
}

void TimeStretcher::initialise (double sourceSampleRate, int samplesPerBlock,
                                int numChannels, Mode mode, ElastiqueProOptions options, bool realtime)
{
    juce::ignoreUnused (sourceSampleRate, numChannels, mode, options, realtime);
    jassert (! isARA (mode));

    samplesPerBlockRequested = samplesPerBlock;

    CRASH_TRACER
    jassert (stretcher == nullptr);

   #if TRACKTION_ENABLE_TIMESTRETCH_ELASTIQUE || TRACKTION_ENABLE_TIMESTRETCH_RUBBERBAND || TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH || TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH
    switch (mode)
    {
       #if TRACKTION_ENABLE_TIMESTRETCH_ELASTIQUE
        case elastiquePro:
        case elastiqueEfficient:
        case elastiqueMobile:
        case elastiqueMonophonic:
            stretcher = std::make_unique<ElastiqueStretcher> (sourceSampleRate, samplesPerBlock, numChannels,
                                                              mode, options, realtime ? 0.25f : 0.1f);
            break;
        case elastiqueDirectPro:
        case elastiqueDirectEfficient:
        case elastiqueDirectMobile:
            stretcher = std::make_unique<ElastiqueDirectStretcher> (sourceSampleRate, samplesPerBlock, numChannels,
                                                                    mode, options, realtime ? 0.25f : 0.1f);
            break;
       #else
        case elastiquePro:              [[fallthrough]];
        case elastiqueEfficient:        [[fallthrough]];
        case elastiqueMobile:           [[fallthrough]];
        case elastiqueMonophonic:       [[fallthrough]];
        case elastiqueDirectPro:        [[fallthrough]];
        case elastiqueDirectEfficient:  [[fallthrough]];
        case elastiqueDirectMobile:
            break;
       #endif

       #if TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH
        case soundtouchNormal:
        case soundtouchBetter:
            juce::ignoreUnused (options, realtime);
            stretcher = std::make_unique<SoundTouchStretcher> (sourceSampleRate, samplesPerBlock, numChannels,
                                                               mode == soundtouchBetter);
            break;
       #else
        case soundtouchNormal:      [[fallthrough]];
        case soundtouchBetter:
            break;
       #endif

       #if TRACKTION_ENABLE_TIMESTRETCH_RUBBERBAND
        case rubberbandMelodic:
        case rubberbandPercussive:
            juce::ignoreUnused (options, realtime);
            stretcher = std::make_unique<tracktion::engine::RubberBandStretcher> (sourceSampleRate, samplesPerBlock, numChannels,
                                                                                  mode == rubberbandPercussive);
            break;
       #else
        case rubberbandMelodic:     [[fallthrough]];
        case rubberbandPercussive:
            break;
       #endif

       #if TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH
        case signalsmithDefault:
        case signalsmithCheaper:
            juce::ignoreUnused (options);
            stretcher = std::make_unique<SignalsmithStretcher> (sourceSampleRate, samplesPerBlock, numChannels,
                                                                mode, realtime);
            break;
        case maxSoloist:
            stretcher = std::make_unique<SoloistStretcher> (sourceSampleRate, samplesPerBlock, numChannels, realtime);
            break;
       #else
        case signalsmithDefault:    [[fallthrough]];
        case signalsmithCheaper:
            break;
       #endif

        case disabled:              [[fallthrough]];
        case ara:                   [[fallthrough]];
        case elastiqueTransient:    [[fallthrough]];
        case elastiqueTonal:        [[fallthrough]];
        default:
            break;
    }
   #endif

    if (stretcher != nullptr)
        if (! stretcher->isOk())
            stretcher.reset();
}

bool TimeStretcher::canProcessFor (const Mode mode)
{
    return mode != TimeStretcher::disabled;
}

void TimeStretcher::reset()
{
    if (stretcher != nullptr)
        stretcher->reset();
}

bool TimeStretcher::setSpeedAndPitch (float speedRatio, float semitonesUp)
{
    if (stretcher != nullptr)
        return stretcher->setSpeedAndPitch (speedRatio, semitonesUp);

    return false;
}

int TimeStretcher::getFramesNeeded() const
{
    if (stretcher != nullptr)
        return stretcher->getFramesNeeded();

    return 0;
}

int TimeStretcher::getMaxFramesNeeded() const
{
    if (stretcher != nullptr)
        return stretcher->getMaxFramesNeeded();

    return 0;
}

int TimeStretcher::processData (const float* const* inChannels, int numSamples, float* const* outChannels)
{
    if (stretcher != nullptr)
        return stretcher->processData (inChannels, numSamples, outChannels);

    return 0;
}

int TimeStretcher::processData (AudioFifo& inFifo, int numSamples, AudioFifo& outFifo)
{
    if (stretcher == nullptr)
        return 0;

    jassert (numSamples == stretcher->getFramesNeeded());
    AudioScratchBuffer inBuffer (inFifo.getNumChannels(), numSamples);
    AudioScratchBuffer outBuffer (outFifo.getNumChannels(), samplesPerBlockRequested);

    auto inChannels = inBuffer.buffer.getArrayOfReadPointers();
    auto outChannels = outBuffer.buffer.getArrayOfWritePointers();

    [[maybe_unused]] bool rIn = inFifo.read (inBuffer.buffer, 0, numSamples);
    jassert (rIn);
    const int numOutputFrames = stretcher->processData (inChannels, numSamples, outChannels);
    [[maybe_unused]] bool rOut = outFifo.write (outBuffer.buffer, 0, numOutputFrames);
    jassert (rOut);

    return numOutputFrames;
}

int TimeStretcher::flush (float* const* outChannels)
{
    if (stretcher != nullptr)
        return stretcher->flush (outChannels);

    return 0;
}

int TimeStretcher::getLatencySamples() const
{
    return stretcher ? stretcher->getLatencySamples() : 0;
}

int TimeStretcher::getPrimeDiscard (int leadIn) const
{
    return stretcher ? stretcher->getPrimeDiscard (leadIn) : leadIn;
}

int TimeStretcher::getLatencySamplesForMode (Mode mode, double sampleRate, bool realtime)
{
    TimeStretcher temp;
    temp.initialise (sampleRate, 256, 1, mode, {}, realtime);
    return temp.getLatencySamples();
}

} // namespace tracktion::inline engine

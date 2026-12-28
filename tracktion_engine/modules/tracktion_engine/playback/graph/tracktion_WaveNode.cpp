/*
    ,--.                     ,--.     ,--.  ,--.
  ,-'  '-.,--.--.,--,--.,---.|  |,-.,-'  '-.`--' ,---. ,--,--,      Copyright 2024
  '-.  .-'|  .--' ,-.  | .--'|     /'-.  .-',--.| .-. ||      \   Tracktion Software
    |  |  |  |  \ '-'  \ `--.|  \  \  |  |  |  |' '-' '|  ||  |       Corporation
    `---' `--'   `--`--'`---'`--'`--' `---' `--' `---' `--''--'    www.tracktion.com

    Tracktion Engine uses a GPL/commercial licence - see LICENCE.md for details.
*/

#ifndef REPLACE_ELASTIQUE_WITH_DIRECT_MODE
 #define REPLACE_ELASTIQUE_WITH_DIRECT_MODE 1
#endif

namespace tracktion::inline engine {

//==============================================================================
//==============================================================================
namespace utils
{
    inline void zeroSamplesOutsideClipRange (choc::buffer::ChannelArrayView<float> buffer,
                                             BeatRange editBeatRange,
                                             BeatRange clipBeatRange)
    {
        if (editBeatRange.isEmpty())
            return;

        using choc::buffer::FrameCount;
        const auto beatsToClearAtStart  = clipBeatRange.getStart() - editBeatRange.getStart();
        const auto beatsToClearAtEnd    = editBeatRange.getEnd() - clipBeatRange.getEnd();

        const auto editBeatRangeLength = editBeatRange.getLength();
        const auto numFrames = buffer.getNumFrames();

        if (beatsToClearAtStart > 0_bd)
        {
            const auto numSamplesToClearAtStart = std::min (numFrames,
                                                            static_cast<FrameCount> (numFrames * (beatsToClearAtStart / editBeatRangeLength) + 0.5));

            if (numSamplesToClearAtStart > 0)
                buffer.getStart (numSamplesToClearAtStart).clear();
        }

        if (beatsToClearAtEnd > 0_bd)
        {
            const auto numSamplesToClearAtEnd = std::min (numFrames,
                                                          static_cast<FrameCount> (numFrames * (beatsToClearAtEnd / editBeatRangeLength) + 0.5));

          if (numSamplesToClearAtEnd)
              buffer.getEnd (numSamplesToClearAtEnd).clear();
        }
    }

    // Max Studio: how many frames of a block come before the place at this part of it (the same rounding as above)
    inline choc::buffer::FrameCount numFramesBefore (choc::buffer::FrameCount numFrames, double part)
    {
        return part > 0.0 ? std::min (numFrames, static_cast<choc::buffer::FrameCount> (numFrames * std::min (1.0, part) + 0.5)) : 0;
    }

    inline TimeStretcher::Mode replaceElastiqueWithDirectMode (TimeStretcher::Mode m)
    {
       #if REPLACE_ELASTIQUE_WITH_DIRECT_MODE
        if (m == TimeStretcher::elastiquePro)           return TimeStretcher::elastiqueDirectPro;
        if (m == TimeStretcher::elastiqueEfficient)     return TimeStretcher::elastiqueDirectEfficient;
        if (m == TimeStretcher::elastiqueMobile)        return TimeStretcher::elastiqueDirectMobile;
       #endif

        return m;
    }

    inline TimeStretcher::Mode replaceElastiqueWithDirectModeIfNotRendering (TimeStretcher::Mode m, bool isRendering)
    {
        return isRendering ? m: replaceElastiqueWithDirectMode (m);
    }
}

//==============================================================================
//==============================================================================
class AudioFileCacheReader final    : public AudioReader
{
public:
    AudioFileCacheReader (AudioFileCache::Reader::Ptr ptr, TimeDuration timeout,
                          const ChannelConfiguration& destChannels,
                          const ChannelConfiguration& sourceChannels)
        : reader (std::move (ptr)), timeoutMs ((int) std::lround (timeout.inSeconds() * 1000.0)),
          destChannelConfig (destChannels), sourceChannelConfig (sourceChannels)
    {
    }

    choc::buffer::ChannelCount getNumChannels() override
    {
        return numChannels;
    }

    SampleCount getPosition() override
    {
        return reader->getReadPosition();
    }

    void setPosition (SampleCount t) override
    {
        reader->setReadPosition (t);
    }

    void setPosition (TimePosition t) override
    {
        setPosition (toSamples (t, getSampleRate()));
    }

    void setLoopRange (TimeRange loopRange)
    {
        reader->setLoopRange (toSamples (loopRange, getSampleRate()));
    }

    void reset() override
    {}

    double getSampleRate() override
    {
        return reader->getSampleRate();
    }

    bool readSamples (choc::buffer::ChannelArrayView<float>& destBuffer) override
    {
        auto buffer = toAudioBuffer (destBuffer);
        return reader->readSamples ((int) destBuffer.getNumFrames(),
                                    buffer,
                                    destChannelConfig,
                                    0,
                                    sourceChannelConfig,
                                    timeoutMs);
    }

    AudioFileCache::Reader::Ptr reader;
    int timeoutMs;
    const ChannelConfiguration destChannelConfig;
    const ChannelConfiguration sourceChannelConfig;
    const choc::buffer::ChannelCount numChannels { static_cast<choc::buffer::ChannelCount> (destChannelConfig.size()) };
};

//==============================================================================
class SingleInputAudioReader : public AudioReader
{
public:
    SingleInputAudioReader (std::unique_ptr<AudioReader> input)
        : source (std::move (input))
    {
    }

    choc::buffer::ChannelCount getNumChannels() override    { return source->getNumChannels(); }
    SampleCount getPosition() override                      { return source->getPosition(); }
    void setPosition (SampleCount t) override               { source->setPosition (t); }
    void setPosition (TimePosition t) override              { source->setPosition (t); }
    void reset() override                                   { source->reset(); }
    double getSampleRate() override                         { return source->getSampleRate(); }

    bool readSamples (choc::buffer::ChannelArrayView<float>& destBuffer) override
    {
        return source->readSamples (destBuffer);
    }

    std::unique_ptr<AudioReader> source;
};

//==============================================================================
class LoopReader final  : public SingleInputAudioReader
{
public:
    LoopReader (std::unique_ptr<AudioReader> input, SampleRange loopRangeToUse)
        : SingleInputAudioReader (std::move (input)), loopRange (loopRangeToUse)
    {
    }

    LoopReader (std::unique_ptr<AudioReader> input, TimeRange loopRangeToUse)
        : SingleInputAudioReader (std::move (input)), loopRange (toSamples (loopRangeToUse, source->getSampleRate()))
    {
    }

    void setPosition (SampleCount t) override
    {
        const auto loopStart = loopRange.getStart();
        const auto loopLength = loopRange.getLength();

        if (loopLength > 0)
        {
            if (t >= 0)
                t = loopStart + (t % loopLength);
            else
                t = loopStart + juce::negativeAwareModulo (t, loopLength);
        }

        source->setPosition (t);
    }

    void setPosition (TimePosition t) override
    {
        setPosition (toSamples (t, getSampleRate()));
    }

    bool readSamples (choc::buffer::ChannelArrayView<float>& destBuffer) override
    {
        using choc::buffer::FrameCount;

        const auto loopStart = loopRange.getStart();
        const auto loopLength = loopRange.getLength();

        if (loopLength == 0)
            return source->readSamples (destBuffer);

        const auto numFrames = static_cast<SampleCount> (destBuffer.getNumFrames());

        auto readPos = source->getPosition();

        if (readPos >= loopStart + loopLength)
            readPos -= loopLength;

        int numSamplesToDo = (int) numFrames;
        SampleCount startOffsetInDestBuffer = 0;
        bool allOk = true;

        while (numSamplesToDo > 0)
        {
            jassert (juce::isPositiveAndBelow (readPos - loopStart, loopLength));

            const auto numToRead = std::min ((SampleCount) numSamplesToDo, loopStart + loopLength - readPos);

            source->setPosition (readPos);
            auto destSubsection = destBuffer.getFrameRange ({ (FrameCount) startOffsetInDestBuffer, (FrameCount) (startOffsetInDestBuffer + numToRead) });
            allOk = source->readSamples (destSubsection) && allOk;

            readPos += numToRead;

            if (readPos >= loopStart + loopLength)
                readPos -= loopLength;

            startOffsetInDestBuffer += numToRead;
            numSamplesToDo -= (int) numToRead;
        }

        return allOk;
    }

    const SampleRange loopRange;
};


//==============================================================================
class ResamplerReader : public SingleInputAudioReader
{
public:
    ResamplerReader (std::unique_ptr<AudioReader> input)
        : SingleInputAudioReader (std::move (input))
    {
    }

    /** Sets a ratio to increase or decrease playback speed. */
    virtual void setSpeedRatio (double newSpeedRatio) = 0;

    /** Sets a l/r gain to apply to channels. */
    virtual void setGains (float leftGain, float rightGain) = 0;
};


// Max Studio (2026-12-26, sound-5): written anew. It read a whole number of source samples for each block and stretched them over it, then
// put the source back where the clock said: at every ratio that does not come out even (44.1 kHz in 48, speed 1.1) a small break in
// each block (-28 dB). Now the interpolator runs on over the blocks and takes from the source exactly what it uses
class LagrangeResamplerReader final : public ResamplerReader
{
public:
    LagrangeResamplerReader (std::unique_ptr<AudioReader> input, double sampleRateToConvertTo)
        : ResamplerReader (std::move (input)), destSampleRate (sampleRateToConvertTo)
    {
        for (int i = (int) source->getNumChannels(); --i >= 0;)
        {
            resamplers.emplace_back();
            resamplers.back().reset();
        }
    }

    void reset() override
    {
    }

    SampleCount getPosition() override
    {
        return static_cast<SampleCount> (std::floor (readPosition + 0.5));
    }

    void setPosition (SampleCount t) override
    {
        if (! resetNeeded && std::abs (t - getPosition()) <= 1)
            return;

        // The position has jumped, so the interpolator doesn't blend in samples from the old one
        for (auto& r : resamplers)
            r.reset();

        subSamplePosition = 1.0;
        needsPriming = true;
        resetNeeded = false;
        readPosition = (double) t;
        source->setPosition (TimePosition::fromSamples (t, destSampleRate));
    }

    void setPosition (TimePosition t) override
    {
        setPosition (toSamples (t, destSampleRate));
    }

    /** Sets a ratio to increase or decrease playback speed. */
    void setSpeedRatio (double newSpeedRatio) override
    {
        assert (newSpeedRatio > 0);
        speedRatio = newSpeedRatio;
    }

    /** Sets a l/r gain to apply to channels. */
    void setGains (float leftGain, float rightGain) override
    {
        gains[0] = leftGain;
        gains[1] = rightGain;
    }

    double getSampleRate() override
    {
        return destSampleRate;
    }

    bool readSamples (choc::buffer::ChannelArrayView<float>& destBuffer) override
    {
        using namespace choc::buffer;
        const auto numChannels = destBuffer.getNumChannels();
        assert (numChannels <= (ChannelCount) resamplers.size());

        const auto ratio = sampleRatio * speedRatio;
        const auto numDestFrames = (int) destBuffer.getNumFrames();

        // The output lags the input by the interpolator's latency: after a jump that many samples go in first
        constexpr int latency = static_cast<int> (juce::LagrangeInterpolator::getBaseLatency());
        const int numToPrime = std::exchange (needsPriming, false) ? latency : 0;

        // (the same steps as in the interpolator, so it is exactly what it will take)
        int numSourceFrames = 0;
        auto position = subSamplePosition;

        for (int i = 0; i < numDestFrames; ++i)
        {
            while (position >= 1.0)
            {
                ++numSourceFrames;
                position -= 1.0;
            }

            position += ratio;
        }

        subSamplePosition = position;

        AudioScratchBuffer fileData ((int) numChannels, std::max (1, numToPrime + numSourceFrames));
        fileData.buffer.clear();
        auto fileDataView = toBufferView (fileData.buffer).getStart ((FrameCount) (numToPrime + numSourceFrames));

        const bool ok = numToPrime + numSourceFrames == 0 || source->readSamples (fileDataView);
        resetNeeded = ! ok;

        for (ChannelCount channel = 0; channel < numChannels; ++channel)
        {
            if (channel < (ChannelCount) resamplers.size())
            {
                const auto src = fileData.buffer.getReadPointer ((int) channel);
                const auto dest = destBuffer.getChannel (channel).data.data;
                auto& resampler = resamplers[(size_t) channel];

                if (numToPrime > 0)
                {
                    float discarded[latency];
                    resampler.process (1.0, src, discarded, numToPrime);
                }

                resampler.process (ratio, src + numToPrime, dest, numDestFrames);

                if (const auto gain = gains[channel & 1]; gain != 1.0f)
                    juce::FloatVectorOperations::multiply (dest, gain, numDestFrames);
            }
            else
            {
                destBuffer.getChannel (channel).clear();
            }
        }

        readPosition += numDestFrames * speedRatio;
        return ok;
    }

    const double destSampleRate;
    const double sourceSampleRate { source->getSampleRate() };
    const double sampleRatio { sourceSampleRate / destSampleRate  };
    double speedRatio = 1.0, readPosition = 0.0, subSamplePosition = 1.0;
    std::vector<juce::LagrangeInterpolator> resamplers;
    float gains[2] = { 1.0f, 1.0f };
    bool needsPriming = true, resetNeeded = false;
};


class HighQualityResamplerReader final  : public ResamplerReader
{
public:
    HighQualityResamplerReader (std::unique_ptr<AudioReader> input,
                                double sampleRateToConvertTo, ResamplingQuality resamplingQuality)
        : ResamplerReader (std::move (input)),
          numChannels ((int) source->getNumChannels()),
          destSampleRate (sampleRateToConvertTo)
    {
        const int converterType = [&]
            {
                switch (resamplingQuality)
                {
                    case ResamplingQuality::sincFast:   return src::SRC_SINC_FASTEST;
                    case ResamplingQuality::sincMedium: return src::SRC_SINC_MEDIUM_QUALITY;
                    case ResamplingQuality::sincBest:   return src::SRC_SINC_BEST_QUALITY;
                    case ResamplingQuality::lagrange:   [[ fallthrough ]];
                    default: assert (false); return src::SRC_SINC_FASTEST;
                }
            }();

        int error = 0;
        src_state = src::src_callback_new (srcReadCallback,
                                           converterType, numChannels, &error, this);
        assert (error == 0);
    }

    ~HighQualityResamplerReader() override
    {
        src_delete (src_state);
    }

    SampleCount getPosition() override
    {
        return getReadPosition();
    }

    void setPosition (SampleCount t) override
    {
        if (! resetNeeded && std::abs (t - getReadPosition()) <= 1)
            return;

        resetNeeded = false;
        readPosition = (double) t;

        source->setPosition (TimePosition::fromSamples (t, destSampleRate));

        src_reset (src_state);
    }

    void setPosition (TimePosition t) override
    {
        setPosition (toSamples (t, destSampleRate));
    }

    double getSampleRate() override
    {
        return destSampleRate;
    }

    /** Sets a ratio to increase or decrease playback speed. */
    void setSpeedRatio (double newSpeedRatio) override
    {
        assert (newSpeedRatio > 0);
        speedRatio = newSpeedRatio;
    }

    /** Sets a l/r gain to apply to channels. */
    void setGains (float leftGain, float rightGain) override
    {
        gains[0] = leftGain;
        gains[1] = rightGain;
    }

    void reset() override
    {
    }

    bool readSamples (choc::buffer::ChannelArrayView<float>& destBuffer) override
    {
        const auto numFramesToDo = destBuffer.getNumFrames();
        choc::buffer::FrameCount startFrame = 0;
        auto framesRemaining = numFramesToDo;

        for (;;)
        {
            const auto numFramesThisChunk = std::min (framesRemaining, chunkSize);

            if (! readChunk (destBuffer.getFrameRange ({ startFrame, startFrame + numFramesThisChunk })))
                return false;

            startFrame += numFramesThisChunk;
            framesRemaining -= numFramesThisChunk;

            if (startFrame == numFramesToDo)
                break;
        }

        if (gains[0] != 1.0f || gains[1] != 1.0f)
        {
            choc::buffer::applyGain (destBuffer.getChannel (0), gains[0]);

            if (destBuffer.getNumChannels() > 1)
                choc::buffer::applyGain (destBuffer.getChannel (1), gains[1]);
        }

        return true;
    }

    static constexpr choc::buffer::FrameCount chunkSize = 256;
    const int numChannels;
    const double destSampleRate;
    const double sourceSampleRate { source->getSampleRate() };
    const double sampleRatio { sourceSampleRate / destSampleRate  };

    src::SRC_STATE* src_state = nullptr;

    choc::buffer::ChannelArrayBuffer<float> scratchBuffer                   { choc::buffer::createChannelArrayBuffer (numChannels, chunkSize, [] { return 0.0f; }) };
    choc::buffer::InterleavedBuffer<float> interleavedInputScratchBuffer    { choc::buffer::createInterleavedBuffer (numChannels, chunkSize, [] { return 0.0f; }) };
    choc::buffer::InterleavedBuffer<float> interleavedOutputScratchBuffer   { interleavedInputScratchBuffer };

    double speedRatio = 1.0, readPosition = 0.0;
    float gains[2] = { 1.0f, 1.0f };
    bool failedToRead = false;
    bool resetNeeded = false;       // Max Studio (2026-12-26, sound-2): it took silence in for a read that failed: from the start again

    SampleCount getReadPosition() const
    {
        return static_cast<SampleCount> (readPosition + 0.5);
    }

    static long srcReadCallback (void* data, float** destInterleavedSampleData)
    {
        return static_cast<HighQualityResamplerReader*> (data)->srcReadCallback (destInterleavedSampleData);
    }

    long srcReadCallback (float** destInterleavedSampleData)
    {
        const auto numFramesToRead = interleavedInputScratchBuffer.getSize().numFrames;

        // Read data in to temp buffer
        auto scratchView = scratchBuffer.getView();

        // If the reader fails, we can't bail out or SRC will hang so just give it an empty buffer and pass the fail via a flag


        if (failedToRead = ! source->readSamples (scratchView); failedToRead)
            scratchView.clear();

        // Interleave
        choc::buffer::copy (interleavedInputScratchBuffer, scratchBuffer);
        *destInterleavedSampleData = interleavedInputScratchBuffer.getView().data.data;

        return static_cast<long> (numFramesToRead);
    }

    bool readChunk (const choc::buffer::ChannelArrayView<float>& destBuffer)
    {
        assert (destBuffer.getNumFrames() > 0);
        assert (destBuffer.getNumFrames() <= chunkSize);
        assert (numChannels == (int) destBuffer.getNumChannels());
        const auto numFramesToDo = destBuffer.getNumFrames();
        const auto ratio = sampleRatio * speedRatio;
        assert (ratio > 0.0);

        const auto numRead = src_callback_read (src_state, 1.0 / ratio,
                                                static_cast<long> (numFramesToDo),
                                                interleavedOutputScratchBuffer.getView().data.data);

        if (failedToRead
            || static_cast<decltype (numFramesToDo)> (numRead) != numFramesToDo)
        {
            destBuffer.clear();
            resetNeeded = true;
            return false;
        }

        choc::buffer::copy (destBuffer, interleavedOutputScratchBuffer.getStart (numFramesToDo));
        // Max Studio (2026-12-26, sound-5): the position is one of the source. Counted in output, every block of a clip with another speed
        // seemed to be a jump: the converter began again in each block
        readPosition += numFramesToDo * speedRatio;

        return true;
    }
};

class TimeStretchReaderBase : public SingleInputAudioReader

{
public:
    TimeStretchReaderBase (std::unique_ptr<AudioReader> input)
        : SingleInputAudioReader (std::move (input))
    {
    }

    virtual ~TimeStretchReaderBase() = default;
    virtual void setSpeed (double speedRatio) = 0;
    virtual void setPitch (double semitones) = 0;

    // Max Studio (2026-12-26, sound-13): the loop of this clip begins again there, in so many seconds
    virtual void loopComes (SampleCount, double /*speed*/, double /*secondsAhead*/) {}

    // Max Studio (2026-12-26, sound-3): how far a speed / pitch may be from the one a stretcher was filled with (0.06 ms at most)
    static bool isSameSpeed (double a, double b)     { return std::abs (a - b) <= 1.0e-3 * std::abs (b); }
    static bool isSamePitch (double a, double b)     { return std::abs (a - b) <= 1.0e-3; }
};

class TimeStretchReader final   : public TimeStretchReaderBase
{
public:
    TimeStretchReader (std::unique_ptr<AudioReader> input,
                       TimeStretcher::Mode mode,
                       TimeStretcher::ElastiqueProOptions elastiqueProOptions,
                       bool fillNow = true)          // Max Studio: false = beginPosition() comes before it is read
        : TimeStretchReaderBase (std::move (input)), numChannels ((int) source->getNumChannels())
    {
        timeStretcher.initialise (source->getSampleRate(), chunkSize, numChannels,
                                  mode, elastiqueProOptions, true);
        latencySamples = timeStretcher.getLatencySamples();
        inputFifo.setSize (numChannels, timeStretcher.getMaxFramesNeeded() + 1);
        outputFifo.setSize (numChannels, timeStretcher.getMaxFramesNeeded() + 1);

        source->setPosition (getReadPosition());
        timeStretcher.reset();
        setSpeedAndPitch (playbackSpeedRatio, semitonesShift);
        inputFifo.reset();
        outputFifo.reset();

        if (fillNow)
            primeStretcher();
    }

    SampleCount getPosition() override
    {
        return getReadPosition();
    }

    void setPosition (SampleCount t) override
    {
        // Max Studio (2026-12-26, sound-3): filled at one speed and played at another one from the same place: it has to be filled again
        if (! needsFilling() && std::abs (t - getReadPosition()) <= 10)
            return;

        beginPosition (t);
        stepPrime (std::numeric_limits<int>::max());
    }

    bool needsFilling() const
    {
        return primeFailed || (untouched && ! (std::abs (primedSpeed - playbackSpeedRatio) < 1.0e-7 && isSamePitch (primedPitch, semitonesShift)));
    }

    // Max Studio: the same as setPosition, with the filling left to stepPrime() - a piece in every block, so no single
    // block has to do all of it
    void beginPosition (SampleCount t)
    {
        readPosition = (double) t;

        source->setPosition (t);
        timeStretcher.reset();
        setSpeedAndPitch (playbackSpeedRatio, semitonesShift);
        inputFifo.reset();
        outputFifo.reset();
        beginPrime();
    }

    void setPosition (TimePosition t) override
    {
        setPosition (toSamples (t, getSampleRate()));
    }

    void reset() override
    {
    }

    void setSpeed (double speedRatio) override
    {
        if (playbackSpeedRatio == speedRatio)
            return;

        playbackSpeedRatio = speedRatio;
        setSpeedAndPitch (playbackSpeedRatio, semitonesShift);
    }

    void setPitch (double semitones) override
    {
        if (semitonesShift == semitones)
            return;

        semitonesShift = semitones;
        setSpeedAndPitch (playbackSpeedRatio, semitonesShift);
    }

    void setSpeedAndPitch (double speedRatio, double semitones)
    {
        playbackSpeedRatio = speedRatio;
        semitonesShift = semitones;

        [[ maybe_unused ]] const bool ok = timeStretcher.setSpeedAndPitch ((float) (1.0 / speedRatio), (float) semitonesShift);
        assert (ok);
    }

    bool readSamples (choc::buffer::ChannelArrayView<float>& destBuffer) override
    {
        assert (numChannels == (int) destBuffer.getNumChannels());
        const auto numFramesToDo = destBuffer.getNumFrames();

        // Max Studio (2026-12-26, sound-3): the pitch is set after the position
        if (untouched && ! isSamePitch (primedPitch, semitonesShift))
        {
            beginPosition (getReadPosition());
            stepPrime (std::numeric_limits<int>::max());
        }

        untouched = false;

        // Max Studio (2026-12-26): in pieces that fit into the fifo: more was asked for at the edge of a tape stop / start, and the render
        // never came to an end
        for (choc::buffer::FrameCount done = 0; done < numFramesToDo;)
        {
            const auto numThisTime = std::min (numFramesToDo - done, (choc::buffer::FrameCount) chunkSize);

            // If there are enough output samples in the fifo, read them out
            if (outputFifo.getNumReady() >= int (numThisTime))
            {
                auto destAudioBuffer = toAudioBuffer (destBuffer.getFrameRange ({ done, done + numThisTime }));
                outputFifo.read (destAudioBuffer, 0);
                done += numThisTime;
                continue;
            }

            if (! feedAndProcess())
                return false;
        }

        readPosition += numFramesToDo * playbackSpeedRatio;

        return true;
    }

    static constexpr int chunkSize = 256;
    const int numChannels;
    int latencySamples = 0;
    TimeStretcher timeStretcher;
    AudioFifo inputFifo { numChannels, chunkSize }, outputFifo { numChannels, chunkSize };
    double playbackSpeedRatio = 1.0, semitonesShift = 0.0, readPosition = 0.0;

    SampleCount getReadPosition() const
    {
        return static_cast<SampleCount> (readPosition + 0.5);
    }

    // Reads source audio, feeds it to the stretcher, and produces output into the FIFO
    bool feedAndProcess()
    {
        const auto numThisTime = timeStretcher.getFramesNeeded();

        if (numThisTime > 0)
        {
            AudioScratchBuffer scratchBuffer (numChannels, numThisTime);
            scratchBuffer.buffer.clear();
            auto scratchView = toBufferView (scratchBuffer.buffer);

            if (! source->readSamples (scratchView))
                return false;

            inputFifo.write (scratchBuffer.buffer);
        }

        // N.B. processData only ever writes up to chunkSize frames to the output FIFO
        // so that's all the space that needs to be free, not numThisTime
        assert (inputFifo.getNumReady() >= numThisTime);
        assert (outputFifo.getFreeSpace() >= chunkSize);
        timeStretcher.processData (inputFifo, numThisTime, outputFifo);

        return true;
    }

    // Pre-feeds real audio into the stretcher and discards the initial output
    // to handle the stretcher's startup latency locally
    void primeStretcher()
    {
        beginPrime();
        stepPrime (std::numeric_limits<int>::max());
    }

    int primeLeft = 0;       // Max Studio: output still to be thrown away
    bool primeFailed = false, untouched = false;            // (2026-12-26, sound-2 / 3) the file could not be read; nothing was played yet
    double primedSpeed = 1.0, primedPitch = 0.0;

    void beginPrime()
    {
        primeLeft = 0;
        primeFailed = false;
        untouched = true;
        primedSpeed = playbackSpeedRatio;
        primedPitch = semitonesShift;

        if (latencySamples <= 0)
            return;

        // Back up the source to provide real audio context for the warmup
        const auto position = static_cast<SampleCount> (readPosition);
        const auto backupPos = std::max (SampleCount (0), position - latencySamples);
        source->setPosition (backupPos);

        // The stretcher's output lags its input by latencySamples so to line the next
        // output frame up with readPosition, the frames between backupPos and
        // readPosition have to be discarded as well as the latency region itself
        primeLeft = timeStretcher.getPrimeDiscard (static_cast<int> (position - backupPos));   // (Max Studio: at the current speed)
    }

    void stepPrime (int maxRounds)
    {
        while (primeLeft > 0 && --maxRounds >= 0)
        {
            if (! feedAndProcess())
            {
                primeLeft = 0;
                primeFailed = true;
                break;
            }

            const int available = outputFifo.getNumReady();
            const int toDiscard = std::min (primeLeft, available);

            if (toDiscard > 0)
            {
                AudioScratchBuffer discardBuf (numChannels, toDiscard);
                outputFifo.read (discardBuf.buffer, 0, toDiscard);
                primeLeft -= toDiscard;
            }
        }
    }
};

//==============================================================================
/*  Max Studio (2026-12-24): the stretchers of a graph's clips are filled on three threads of their own. They were filled one after
    the other on the message thread while the graph was made: 287 clips that follow the tempo stopped the window for 1.4 - 2.4 s.
    A reader that is played before its turn is taken off the list and fills itself, as after any jump.
*/
/*  (2026-12-26, sound-13) The jobs stay on the list and are asked for again and again: the audio thread writes down what is wanted
    (PreparedStretchReader::ask) and sets the state to waiting - no lock, no memory. The threads look every 20 ms and do the most
    urgent job first. While the state is waiting or working the reader is theirs, otherwise it is the audio thread's.
*/
class StretchFiller
{
public:
    struct Job
    {
        enum State { idle, waiting, working };
        std::atomic<int> state { idle };
        std::atomic<double> neededAt { 0.0 };       // ms, Time::getMillisecondCounterHiRes
        std::atomic<double> notBefore { 0.0 };
        std::function<bool()> fill;                 // false = the file cannot be read yet: again in 50 ms
        int triesLeft = 0;

        bool isIdle() const     { return state.load (std::memory_order_acquire) == idle; }

        // taken back, if nobody works on it at this moment (never waits)
        bool tryTake()
        {
            int expected = waiting;
            return state.compare_exchange_strong (expected, idle) || expected == idle;
        }

        // the reader is used now (or goes)
        void take()
        {
            int expected = waiting;

            if (state.compare_exchange_strong (expected, idle))
                return;

            while (state.load (std::memory_order_acquire) != idle)      // (a few ms at most)
            {
                expected = waiting;

                if (state.compare_exchange_strong (expected, idle))
                    return;

                std::this_thread::yield();
            }
        }
    };

    StretchFiller()
    {
        for (int i = juce::jlimit (1, 3, juce::SystemStats::getNumCpus() / 3); --i >= 0;)
            threads.emplace_back ([this] { run(); });
    }

    ~StretchFiller()
    {
        {
            const std::scoped_lock sl (mutex);
            stopping = true;
        }

        condition.notify_all();

        for (auto& t : threads)
            t.join();
    }

    // (2026-12-26, left-1 / 2) how long filling one stretcher of this kind takes (the audio thread fills it itself only when that is short)
    std::atomic<float>& cost (TimeStretcher::Mode mode)     { return costs[(size_t) std::clamp ((int) mode, 0, (int) costs.size() - 1)]; }

    void wasFilled (TimeStretcher::Mode mode, double ms)
    {
        auto& c = cost (mode);
        c = c.load() <= 0.0f ? (float) ms : 0.7f * c.load() + 0.3f * (float) ms;
    }

    // may the audio thread spend this much in the block it is in? (a fifth of a block, for all clips together)
    bool fitsIntoBlock (double ms, double blockMs)
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();

        if (now - spentSince.load() > blockMs * 0.75)
        {
            spentSince = now;
            spent = 0.0f;
        }

        if (ms <= 0.0 || spent.load() + ms > blockMs * 0.2)
            return false;

        spent = spent.load() + (float) ms;
        return true;
    }


    void wake()     { condition.notify_one(); }      // (the audio thread: without the lock; a wake that comes too early is made up for by the 10 ms)


    std::shared_ptr<Job> add (std::function<bool()> fill)
    {
        auto job = std::make_shared<Job>();
        job->fill = std::move (fill);

        {
            const std::scoped_lock sl (mutex);
            jobs.push_back (job);
        }

        condition.notify_all();
        return job;
    }

    void remove (const std::shared_ptr<Job>& job)
    {
        job->take();

        const std::scoped_lock sl (mutex);
        std::erase (jobs, job);
    }

private:
    std::vector<std::thread> threads;
    std::mutex mutex;
    std::condition_variable condition;
    std::vector<std::shared_ptr<Job>> jobs;
    std::array<std::atomic<float>, 32> costs {};
    std::atomic<float> spent { 0.0f };
    std::atomic<double> spentSince { 0.0 };
    bool stopping = false;

    void run()
    {
        juce::FloatVectorOperations::disableDenormalisedNumberSupport();

        for (;;)
        {
            std::shared_ptr<Job> job;

            {
                std::unique_lock sl (mutex);

                if (stopping)
                    return;

                const auto now = juce::Time::getMillisecondCounterHiRes();

                for (auto& j : jobs)
                    if (j->state.load (std::memory_order_relaxed) == Job::waiting && j->notBefore.load (std::memory_order_relaxed) <= now)
                        if (job == nullptr || j->neededAt.load (std::memory_order_relaxed) < job->neededAt.load (std::memory_order_relaxed))
                            job = j;

                if (job == nullptr)
                {
                    if (jobs.empty())
                        condition.wait (sl);
                    else
                        condition.wait_for (sl, std::chrono::milliseconds (10));

                    continue;
                }
            }

            int expected = Job::waiting;

            if (job->state.compare_exchange_strong (expected, Job::working))
            {
                const bool again = ! job->fill() && --job->triesLeft > 0;

                if (again)
                    job->notBefore = juce::Time::getMillisecondCounterHiRes() + 50.0;

                job->state.store (again ? Job::waiting : Job::idle, std::memory_order_release);
            }
        }
    }
};

// Max Studio: one stretcher that is made and filled when it is asked for (fillAt), by the audio thread or by a StretchFiller thread
class ReadAheadTimeStretchReader final  : public TimeStretchReaderBase
{
public:
    ReadAheadTimeStretchReader (std::unique_ptr<AudioReader> input,
                                TimeStretcher::Mode mode,
                                TimeStretcher::ElastiqueProOptions elastiqueProOptions,
                                int blockSize)
        : TimeStretchReaderBase (std::move (input)), numChannels ((int) source->getNumChannels()),
          stretchMode (mode), stretchOptions (elastiqueProOptions),
          timeStretcher (std::max (6, 3 * blockSize / chunkSize))
    {
    }

    // (making one takes about a third of the whole time, so it is not done before it is needed)
    void makeStretcher()
    {
        if (made)
            return;

        made = true;
        timeStretcher.initialise (source->getSampleRate(), chunkSize, numChannels,
                                  stretchMode, stretchOptions, true);
        latencySamples = timeStretcher.getLatencySamples();
    }

    double getExactPosition() const     { return readPosition; }
    bool isPlaying() const              { return made && ! untouched; }

    // from here on the sound that starts at this place, at this speed and pitch, comes out
    void fillAt (SampleCount position, double speed, double pitch)
    {
        makeStretcher();

        readPosition = (double) position;
        source->setPosition (position);
        // (the speed first: reset() takes it over, and the Soloist's lead-in is worked out from it)
        setSpeedAndPitch (speed, pitch);
        timeStretcher.reset();
        primeStretcher();
    }

    // filled for this place and nothing of it played yet
    bool isReadyAt (SampleCount position, double speed, double pitch) const
    {
        return made && untouched && ! primeFailed && std::abs (position - getReadPosition()) <= 10
                && isSameSpeed (primedSpeed, speed) && isSamePitch (primedPitch, pitch);
    }

    // what plays now goes on at this place, or it was filled for it
    bool goesOnAt (SampleCount position, double speed) const
    {
        return made && ! primeFailed && std::abs (position - getReadPosition()) <= 10
                && (! untouched || isSameSpeed (primedSpeed, speed));
    }

    SampleCount getPosition() override
    {
        return getReadPosition();
    }

    void setPosition (SampleCount t) override
    {
        if (! goesOnAt (t, playbackSpeedRatio))
            fillAt (t, playbackSpeedRatio, semitonesShift);
    }

    void setPosition (TimePosition t) override
    {
        setPosition (toSamples (t, getSampleRate()));
    }

    void reset() override
    {
    }

    void setSpeed (double speedRatio) override
    {
        if (playbackSpeedRatio == speedRatio)
            return;

        playbackSpeedRatio = speedRatio;
        setSpeedAndPitch (playbackSpeedRatio, semitonesShift);
    }

    void setPitch (double semitones) override
    {
        if (semitonesShift == semitones)
            return;

        semitonesShift = semitones;
        setSpeedAndPitch (playbackSpeedRatio, semitonesShift);
    }

    void setSpeedAndPitch (double speedRatio, double semitones)
    {
        playbackSpeedRatio = speedRatio;
        semitonesShift = semitones;

        [[ maybe_unused ]] const bool ok = timeStretcher.setSpeedAndPitch ((float) (1.0 / speedRatio), (float) semitonesShift);
        assert (ok);
    }

    bool readSamples (choc::buffer::ChannelArrayView<float>& destBuffer) override
    {
        // (the pitch is set after the position)
        if (! made || (untouched && ! isSamePitch (primedPitch, semitonesShift)))
            fillAt (getReadPosition(), playbackSpeedRatio, semitonesShift);

        untouched = false;

        assert (numChannels == (int) destBuffer.getNumChannels());
        const auto numFramesToDo = static_cast<int> (destBuffer.getNumFrames());
        int startFrame = 0;

        // Always push one block to keep the input fifo stoked but don't do this for every chunk unless required
        if (const auto numToPush = timeStretcher.getFramesRecomended(); numToPush > 0)
            if (! readSourceAndPushFrames (numToPush))
                return false;

        for (auto numFramesLeft = numFramesToDo; numFramesLeft > 0;)
        {
            const auto maxNumFramesThisTime = std::min (chunkSize, numFramesLeft);

            // Read the number of samples we need
            {
                auto destAudioBuffer = toAudioBuffer (destBuffer.getFrameRange (createFrameRange (startFrame, startFrame + maxNumFramesThisTime)));
                const int numRead = timeStretcher.popData (destAudioBuffer.getArrayOfWritePointers(), maxNumFramesThisTime);

                if (numRead == 0)
                {
                    destBuffer.clear();
                    return false;
                }

                startFrame += numRead;
                numFramesLeft -= numRead;
            }

            if (numFramesLeft > 0 && timeStretcher.requiresMoreFrames())
                if (const auto numToPush = timeStretcher.getFramesRecomended(); numToPush > 0)
                    if (! readSourceAndPushFrames (numToPush))
                        return false;
        }

        readPosition += numFramesToDo * playbackSpeedRatio;

        return true;
    }

    // (2026-12-26: as in TimeStretchReader whatever the audio buffer is, so what is played is what is rendered, sample for sample)
    static constexpr int chunkSize = 256;
    const int numChannels;
    const TimeStretcher::Mode stretchMode;
    const TimeStretcher::ElastiqueProOptions stretchOptions;
    int latencySamples = 0;
    ReadAheadTimeStretcher timeStretcher;

    // (2026-12-26, sound-2 / 3) the file could not be read when it was filled; nothing of it was played yet, and what it was filled for
    bool made = false, primeFailed = false, untouched = false;
    double primedSpeed = 1.0, primedPitch = 0.0;

    double playbackSpeedRatio = 1.0, semitonesShift = 0.0, readPosition = 0.0;

    SampleCount getReadPosition() const
    {
        return static_cast<SampleCount> (readPosition + 0.5);
    }

    bool readSourceAndPushFrames (int numSourceFrames)
    {
        if (numSourceFrames <= 0)
            return true;

        // Read samples from source and push to stretcher if capacity
        AudioScratchBuffer scratchBuffer (numChannels, numSourceFrames);
        scratchBuffer.buffer.clear();
        auto scratchView = toBufferView (scratchBuffer.buffer);

        if (! source->readSamples (scratchView))
            return false;

        return timeStretcher.pushData (scratchBuffer.buffer.getArrayOfReadPointers(), numSourceFrames) == numSourceFrames;
    }

    // Pre-feeds real audio into the stretcher and discards initial output
    // to handle the stretcher's startup latency locally
    void primeStretcher()
    {
        primeFailed = false;
        untouched = true;
        primedSpeed = playbackSpeedRatio;
        primedPitch = semitonesShift;

        if (latencySamples <= 0)
            return;

        const auto position = static_cast<SampleCount> (readPosition);
        const auto backupPos = std::max (SampleCount (0), position - latencySamples);
        source->setPosition (backupPos);

        // The stretcher's output lags its input by latencySamples so to line the next
        // output frame up with readPosition, the frames between backupPos and
        // readPosition have to be discarded as well as the latency region itself
        const auto numToDiscard = timeStretcher.getPrimeDiscard (static_cast<int> (position - backupPos));   // (Max Studio: at the current speed)
        int outputDiscarded = 0;

        for (int emptyRounds = 0; outputDiscarded < numToDiscard;)
        {
            if (const auto numToPush = timeStretcher.getFramesRecomended(); numToPush > 0)
                if (! readSourceAndPushFrames (numToPush))
                    primeFailed = true;

            // Only ever discard up to the target so the stretcher isn't left ahead of readPosition
            const int numThisTime = std::min (chunkSize, numToDiscard - outputDiscarded);
            AudioScratchBuffer discardBuf (numChannels, numThisTime);
            const int numRead = timeStretcher.popData (discardBuf.buffer.getArrayOfWritePointers(), numThisTime);

            if (numRead > 0)
            {
                outputDiscarded += numRead;
                continue;
            }

            // (2026-12-26: it may take several pushes until the first output, and the thread that stretches ahead may hold it at this
            // moment. It gave up here, and what was left to throw away was heard: the clip came later by one or two pieces)
            if (primeFailed || ++emptyRounds > 1000)
            {
                primeFailed = true;
                break;
            }

            std::this_thread::yield();
        }
    }
};

//==============================================================================
using MakeStretchInput = std::function<std::unique_ptr<AudioReader>()>;

// one stretcher with its place on the filler's list
struct StretchVoice
{
    StretchVoice (StretchFiller& f, std::unique_ptr<ReadAheadTimeStretchReader> r, MakeStretchInput makeInput,
           TimeStretcher::Mode mode, TimeStretcher::ElastiqueProOptions options, int blockSize)
        : filler (f), reader (std::move (r))
    {
        job = filler.add ([this, makeInput = std::move (makeInput), mode, options, blockSize]
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();

            if (reader == nullptr)
            {
                auto in = makeInput ? makeInput() : std::unique_ptr<AudioReader>();

                if (in == nullptr)
                    return false;

                reader = std::make_unique<ReadAheadTimeStretchReader> (std::move (in), mode, options, blockSize);
            }

            reader->fillAt (position, speed, pitch);

            if (reader->primeFailed)
                return false;

            filler.wasFilled (mode, juce::Time::getMillisecondCounterHiRes() - start);
            runAfter (std::max (1, blockSize));
            return true;
        });
    }

    ~StretchVoice()    { filler.remove (job); }

    // The playhead goes on while it is filled: it is run after it, as fast as it goes. (Not filled for a place further on: all the clips
    // of one jump begin at the same place, so stems and doubles keep their phases to each other)
    void runAfter (int blockSize)
    {
        for (int i = 0; i < 5000 && isLate.load(); ++i)
        {
            if ((wantedNow.load() - reader->getExactPosition()) / speed < blockSize || ! skip (blockSize))
                break;
        }
    }

    bool skip (int numFrames)
    {
        AudioScratchBuffer scratch ((int) reader->getNumChannels(), numFrames);
        auto view = toBufferView (scratch.buffer);
        return reader->readSamples (view);
    }

    std::atomic<bool> isLate { false };             // the clip is waiting for it
    std::atomic<double> wantedNow { 0.0 };          // the place that would sound now

    StretchFiller& filler;
    std::unique_ptr<ReadAheadTimeStretchReader> reader;
    std::shared_ptr<StretchFiller::Job> job;
    SampleCount position = 0;       // what it was asked for last
    double speed = 1.0, pitch = 0.0;
    bool asked = false;
};

// The two stretchers of a clip. The clip's node in the next graph holds on to them too
struct StretchVoices
{
    juce::SharedResourcePointer<StretchFiller> filler;      // (goes last)
    std::unique_ptr<StretchVoice> voice[2];
    int active = 0;
    size_t soundHash = 0;                           // the same = the same samples go into the stretcher
    choc::buffer::ChannelCount numChannels = 0;
    std::atomic<double> lastRead { -1.0e9 };        // ms
    std::atomic<int> keptIn { 0 };                  // the last new graph it plays on in unchanged: nobody else may have it then
    std::atomic<const void*> claimedBy { nullptr }; // the one clip of the next graph that uses it (its StretchVoices)

    // What the clip may have played with before, until it sounds itself for the first time (played: the audio thread does not look at
    // these any more, and they are let go on the message thread). Several: of quick changes one after the other the last one may not
    // have come to sound yet; and a piece cut off looks like every clip with the same sound at the same place
    std::atomic<bool> played { false };
    std::vector<std::shared_ptr<StretchVoices>> before;
    int newGraph = 0;

    void setBefore (const std::vector<std::shared_ptr<StretchVoices>>& last, int graphNumber)
    {
        newGraph = graphNumber;
        const auto now = juce::Time::getMillisecondCounterHiRes();

        auto addIfSounding = [&] (const std::shared_ptr<StretchVoices>& v)
        {
            if (v->numChannels == numChannels && now - v->lastRead.load() < 1000.0 && before.size() < 16)
                before.push_back (v);
        };

        for (auto& v : last)
        {
            if (v->played.load (std::memory_order_acquire))
            {
                v->before.clear();
                addIfSounding (v);
            }
            else if (! v->before.empty() && v->numChannels == numChannels)
            {
                before.push_back (v);       // (it may come to sound until the new graph is there)

                for (auto& earlier : v->before)
                    addIfSounding (earlier);
            }
        }
    }
};

//==============================================================================
/*  Max Studio (2026-12-26, sound-13): the stretcher of a clip that plays live, filled for the next place it is needed at BEFORE the
    playhead comes there, on the StretchFiller threads. At every cut and every pass of the cycle it was filled inside the audio
    block (8 clips at one place: 26 - 84 ms of a 10 ms block). A clip that sounds up to the jump gets a second stretcher,
    and the two change places at the jump.

    (left-1, left-2) When the place was not known ahead (a click into the middle of a clip while it plays, a clip changed under the
    playhead) it is not filled in the block any more, unless that takes less than a fifth of it. The filler's threads fill it and run it
    after the playhead, and the clip comes in with a short fade. Until then:
    - a clip that goes on as it was (cut, trimmed, faded) takes over the stretcher that sounds in the old graph: nothing is filled
    - one that was changed otherwise lets the old stretcher sound until its own is ready
    - after a jump it is silent (some 10 - 50 ms)
*/
class PreparedStretchReader final  : public TimeStretchReaderBase
{
public:
    using MakeInput = MakeStretchInput;
    using Voice = StretchVoice;
    using Voices = StretchVoices;


    // The number of the graph that is made in the place of this one (that one is alive meanwhile, so two after each other never look the same)
    static int getNumberOfGraphAfter (const void* oldGraph)
    {
        static std::mutex mutex;
        static const void* last = nullptr;
        static int number = 0;

        const std::scoped_lock sl (mutex);

        if (std::exchange (last, oldGraph) != oldGraph)
            ++number;

        return number;
    }

    PreparedStretchReader (std::unique_ptr<AudioReader> input, MakeInput makeSecondInput, size_t soundHash,
                           TimeStretcher::Mode mode_, TimeStretcher::ElastiqueProOptions options, int blockSize_, double pitchToStartWith,
                           const std::vector<std::shared_ptr<Voices>>& voicesBefore, int newGraphNumber)
        : TimeStretchReaderBase (std::make_unique<Empty> (input->getNumChannels(), input->getSampleRate())),
          voices (std::make_shared<Voices>()), canMakeSecond (makeSecondInput != nullptr),
          mode (mode_), blockSize (std::max (1, blockSize_)), pitch (pitchToStartWith)
    {
        voices->soundHash = soundHash;
        voices->numChannels = input->getNumChannels();

        auto first = std::make_unique<ReadAheadTimeStretchReader> (std::move (input), mode, options, blockSize_);
        voices->voice[0] = std::make_unique<Voice> (*voices->filler, std::move (first), nullptr, mode, options, blockSize_);
        voices->voice[1] = std::make_unique<Voice> (*voices->filler, nullptr, std::move (makeSecondInput), mode, options, blockSize_);

        voices->setBefore (voicesBefore, newGraphNumber);
    }

    ~PreparedStretchReader() override
    {
        stopWaiting();
    }

    const std::shared_ptr<Voices>& getVoices() const    { return voices; }

    // This is needed there, in so many seconds. sounding = it plays until then: the other stretcher is taken
    void prepare (SampleCount position, double newSpeed, double secondsAhead, bool sounding)
    {
        if (sounding && loop.secondsAhead < secondsAhead)
        {
            position = loop.position;
            newSpeed = loop.speed;
            secondsAhead = loop.secondsAhead;
        }

        loop.secondsAhead = never;

        if (secondsAhead > furthest || (sounding && ! canMakeSecond && other().reader == nullptr))
            return;

        ask (sounding ? other() : own(), position, newSpeed, secondsAhead);
    }

    // the same on the message thread, before anything is played
    void fillNow (SampleCount position, double newSpeed)
    {
        auto& s = own();
        speed = newSpeed;
        s.job->take();
        s.reader->fillAt (position, newSpeed, pitch);

        if (s.reader->primeFailed)
            ask (s, position, newSpeed, 0.0);
    }

    void fillLater (SampleCount position, double newSpeed, double secondsAhead)
    {
        speed = newSpeed;
        ask (own(), position, newSpeed, secondsAhead);
    }

    void loopComes (SampleCount position, double newSpeed, double secondsAhead) override
    {
        loop = { position, newSpeed, secondsAhead };
    }

    SampleCount getPosition() override
    {
        return waiting ? (SampleCount) (wanted + 0.5) : take (own()).getPosition();
    }

    void setPosition (SampleCount t) override
    {
        if (waiting)
        {
            if (std::abs ((double) t - wanted) <= 10.0)
                return;

            stopWaiting();
        }

        // (it is not filled in the block, but a loop shorter than the filling takes would never come to sound)
        const bool canWait = ! WarpReaderWatch::fillAtOnce && restarts <= 3;

        if (! canWait)
            own().job->take();

        if (own().job->tryTake() && own().reader->goesOnAt (t, speed))
        {
            own().reader->setSpeed (speed);
            return;
        }

        // the other one was filled for this place (or is being filled for it at this moment)
        auto& second = other();
        const bool isForHere = second.asked && std::abs (second.position - t) <= 10;

        if (isForHere && ! canWait)
            second.job->take();

        const bool isFree = second.job->tryTake();

        if (isFree ? (second.reader != nullptr && second.reader->isReadyAt (t, speed, pitch)) : isForHere)
        {
            voices->active = 1 - voices->active;

            if (isFree)
                second.reader->setSpeed (speed);
            else
                startWaiting (t);

            return;
        }

        if (takeOverAt (t))
            return;

        if (! canWait || (own().job->isIdle() && own().reader->made
                           && voices->filler->fitsIntoBlock (voices->filler->cost (mode).load(), getBlockMs())))
            take (own()).fillAt (t, speed, pitch);
        else
            startWaiting (t);
    }

    void setPosition (TimePosition t) override
    {
        setPosition (toSamples (t, getSampleRate()));
    }

    void reset() override {}

    void setSpeed (double newSpeed) override
    {
        speed = newSpeed;       // (setPosition, which comes next, gives it on)
    }

    void setPitch (double newPitch) override
    {
        pitch = newPitch;

        if (! waiting)
            take (own()).setPitch (newPitch);
    }

    bool readSamples (choc::buffer::ChannelArrayView<float>& destBuffer) override
    {
        if (waiting)
        {
            readWhileWaiting (destBuffer);
            return true;
        }

        const auto now = juce::Time::getMillisecondCounterHiRes();
        voices->lastRead.store (now, std::memory_order_relaxed);
        voices->played.store (true, std::memory_order_release);
        restarts = 0;
        return take (own()).readSamples (destBuffer);
    }

private:
    // (the channels and the rate are asked of the source; the real ones belong to the two stretchers)
    struct Empty final  : public AudioReader
    {
        Empty (choc::buffer::ChannelCount c, double sr) : channels (c), sampleRate (sr) {}
        choc::buffer::ChannelCount getNumChannels() override    { return channels; }
        SampleCount getPosition() override                      { return 0; }
        void setPosition (SampleCount) override                 {}
        void setPosition (TimePosition) override                {}
        void reset() override                                   {}
        double getSampleRate() override                         { return sampleRate; }
        bool readSamples (choc::buffer::ChannelArrayView<float>&) override { return false; }

        const choc::buffer::ChannelCount channels;
        const double sampleRate;
    };

    static constexpr double never = 1.0e6, furthest = 4.0;      // seconds
    struct Loop { SampleCount position = 0; double speed = 1.0, secondsAhead = never; };

    const std::shared_ptr<Voices> voices;
    const bool canMakeSecond;
    const TimeStretcher::Mode mode;
    const int blockSize;
    double speed = 1.0, pitch = 0.0;
    Loop loop;

    bool waiting = false;               // own() is filled for a place further on
    double wanted = 0.0;                // the place that would sound now
    int restarts = 0;

    Voice& own()        { return *voices->voice[voices->active]; }
    Voice& other()      { return *voices->voice[1 - voices->active]; }

    // taken back from the filler
    static ReadAheadTimeStretchReader& take (Voice& v)
    {
        if (! v.job->isIdle())
            v.job->take();

        return *v.reader;
    }

    double getBlockMs()     { return blockSize * 1000.0 / getSampleRate(); }


    // What the clip played with in the graph before, if that sounded until now and nobody else uses it
    Voices* getVoicesBefore()
    {
        if (voices->played.load (std::memory_order_relaxed))
            return nullptr;

        const auto oldest = juce::Time::getMillisecondCounterHiRes() - (100.0 + 2.0 * getBlockMs());

        for (auto& b : voices->before)
        {
            if (! b->played.load (std::memory_order_relaxed) || b->keptIn.load() >= voices->newGraph || b->lastRead.load (std::memory_order_relaxed) < oldest)
                continue;

            const void* owner = b->claimedBy.load();

            if (owner != voices.get())
            {
                // (one that never came to sound may have had it)
                const bool isFree = owner == nullptr || std::any_of (voices->before.begin(), voices->before.end(), [owner] (auto& x) { return x.get() == owner; });

                if (! isFree || ! b->claimedBy.compare_exchange_strong (owner, voices.get()))
                    continue;
            }

            if (auto& v = *b->voice[b->active]; v.job->isIdle() && v.reader != nullptr && v.reader->isPlaying())
                return b.get();
        }

        return nullptr;
    }

    bool takeOverAt (SampleCount t)
    {
        auto* b = getVoicesBefore();

        if (b == nullptr || b->soundHash != voices->soundHash)
            return false;

        if (auto& r = *b->voice[b->active]->reader; ! isSamePitch (r.semitonesShift, pitch) || ! r.goesOnAt (t, speed))
            return false;

        std::swap (voices->voice[voices->active], b->voice[b->active]);     // (no memory is given back here)
        b->lastRead = -1.0e9;
        own().reader->setSpeed (speed);
        return true;
    }

    void startWaiting (SampleCount t)
    {
        waiting = true;
        wanted = (double) t;
        ++restarts;

        if (own().job->isIdle() || std::abs (own().position - t) > 10)      // (else it is being filled for this place)
            askForNow();

        own().wantedNow = wanted;
        own().isLate = true;
    }

    void stopWaiting()
    {
        if (std::exchange (waiting, false))
            own().isLate = false;
    }

    void askForNow()
    {
        own().wantedNow = wanted;
        ask (own(), (SampleCount) (wanted + 0.5), speed, 0.0);
        voices->filler->wake();
    }

    void readWhileWaiting (choc::buffer::ChannelArrayView<float>& dest)
    {
        const auto numFrames = (int) dest.getNumFrames();
        auto& v = own();
        v.wantedNow = wanted;
        int startFrame = -1;        // where in this block it comes in

        if (v.job->isIdle())
        {
            auto& r = *v.reader;
            const auto framesBehind = (wanted - r.getExactPosition()) / speed;

            if (! r.made || r.primeFailed || ! isSamePitch (v.pitch, pitch) || std::abs (v.speed / speed - 1.0) > 0.02
                 || framesBehind > 2.0 * getSampleRate() || framesBehind < -0.25 * getSampleRate())
            {
                askForNow();
            }
            else if (const auto behind = (int) std::lround (framesBehind); behind <= 0)
            {
                if (-behind < numFrames)
                    startFrame = -behind;
            }
            else
            {
                // the last piece of the way, one block in this block, more when there is time for it
                for (int left = behind;;)
                {
                    const auto start = juce::Time::getMillisecondCounterHiRes();
                    const int num = std::min (left, numFrames);

                    if (! v.skip (num))
                        break;

                    left -= num;

                    if (left == 0)
                    {
                        startFrame = 0;
                        break;
                    }

                    if (! voices->filler->fitsIntoBlock (juce::Time::getMillisecondCounterHiRes() - start, getBlockMs()))
                        break;
                }
            }
        }

        // until then what sounded before
        auto* old = getVoicesBefore();

        if (old == nullptr || ! old->voice[old->active]->reader->readSamples (dest))
            dest.clear();
        else
            old->lastRead = juce::Time::getMillisecondCounterHiRes();

        if (startFrame >= 0)
        {
            const int num = numFrames - startFrame, fade = std::min (num, 256);
            AudioScratchBuffer scratch ((int) dest.getNumChannels(), num);
            auto view = toBufferView (scratch.buffer);

            v.reader->setSpeed (speed);

            if (! v.reader->readSamples (view))
                scratch.buffer.clear();

            for (choc::buffer::ChannelCount c = 0; c < dest.getNumChannels(); ++c)
            {
                auto* d = dest.getIterator (c).sample + startFrame;
                const auto* s = scratch.buffer.getReadPointer ((int) c);

                for (int i = 0; i < num; ++i)
                {
                    const auto a = i < fade ? (float) (i + 1) / (float) fade : 1.0f;
                    d[i] = d[i] * (1.0f - a) + s[i] * a;
                }
            }

            stopWaiting();
            restarts = 0;
            voices->lastRead = juce::Time::getMillisecondCounterHiRes();
            voices->played.store (true, std::memory_order_release);
        }

        wanted += numFrames * speed;
    }

    void ask (Voice& s, SampleCount position, double newSpeed, double secondsAhead)
    {
        const auto isTheSame = s.asked && std::abs (s.position - position) <= 1 && isSameSpeed (s.speed, newSpeed) && isSamePitch (s.pitch, pitch);

        if (! s.job->isIdle() && (isTheSame || ! s.job->tryTake()))
            return;

        if (s.reader != nullptr && s.reader->isReadyAt (position, newSpeed, pitch))
            return;

        s.position = position;
        s.speed = newSpeed;
        s.pitch = pitch;
        s.asked = true;
        s.job->triesLeft = 60;
        s.job->notBefore = 0.0;
        s.job->neededAt = juce::Time::getMillisecondCounterHiRes() + secondsAhead * 1000.0;
        s.job->state.store (StretchFiller::Job::waiting, std::memory_order_release);
    }
};

struct WarpedTime
{
    TimePosition position;
    double stretchRatio = 1.0;
};

inline WarpedTime warpTime (const WarpMap& map, TimePosition time)
{
    if (map.empty())
        return { time, 1.0 };

    assert (map.size() > (size_t) 1);
    WarpPoint startMarker, endMarker;

    auto first = map.front();
    auto last  = map.back();

    if (time <= first.warpTime) //below or on the 1st marker
    {
        const auto durationBefore = time - first.warpTime;
        return { toPosition (-durationBefore), 1.0 };
    }
    else if (time > last.warpTime) // after the last marker
    {
        const auto durationBeyondEnd = time - last.warpTime;
        return { last.sourceTime + durationBeyondEnd, 1.0 };
    }
    else
    {
        size_t index = 0;
        auto numMarkers = map.size();

        while (index < numMarkers && map[index].warpTime < time)
            index++;

        if (index > 0)
            startMarker = map[index - 1];

        endMarker = map[index];
    }

    const auto sourceDuration = endMarker.sourceTime - startMarker.sourceTime;
    const auto warpedDuration = endMarker.warpTime - startMarker.warpTime;

    TimePosition sourcePosition;

    if (warpedDuration == 0.0s)
        return { 0s, 1.0 };

    const double warpProportion = (time - startMarker.warpTime) / warpedDuration;
    sourcePosition = startMarker.sourceTime + (sourceDuration * warpProportion);
    const double ratio = sourceDuration / warpedDuration;

    return { sourcePosition, ratio };
}

//==============================================================================
class WarpReader final  : public SingleInputAudioReader
{
public:
    WarpReader (std::unique_ptr<AudioReader> input,
                WarpMap warpMap,
                TimeStretcher::Mode mode,
                TimeStretcher::ElastiqueProOptions options,
                std::unique_ptr<AudioReader> secondInput = {})
        : SingleInputAudioReader (std::make_unique<TimeStretchReader> (std::move (input), mode, options)),
          reader (static_cast<TimeStretchReader*> (source.get())), map (std::move (warpMap))
    {
        // Max Studio (2026-12-24): a second stretcher is filled for the next marker little by little while this one plays,
        // and they change places at the join: filling one took the whole time of a block, at every marker
        if (secondInput != nullptr)
        {
            second = std::make_unique<TimeStretchReader> (std::move (secondInput), mode, options, false);
            standby = second.get();
        }

        joinLength = juce::jmax (16, juce::roundToInt (getSampleRate() * 0.006));
        joined.setSize ((int) source->getNumChannels(), joinLength);
        incoming.setSize ((int) source->getNumChannels(), joinLength);
    }

    SampleCount getPosition() override
    {
        return readPosition;
    }

    void setPosition (TimePosition t) override
    {
        setPosition (toSamples (t, getSampleRate()));
    }

    void setPosition (SampleCount t) override
    {
        if (t == readPosition)
            return;

        readPosition = t;
        joinedLeft = 0;
        joinedInto = -1;
        standbyFor = -1;
        // (2026-12-26, sound-3) the speed first: the stretcher is filled at the speed of the segment it starts in
        reader->setSpeed (warpTime (map, TimePosition::fromSamples (t + 1, getSampleRate())).stretchRatio);
        setSourcePosition (t);
    }

    // Max Studio: the tests measure the longest piece of work of one block here
    struct Watch
    {
        const double start = WarpReaderWatch::on ? juce::Time::getMillisecondCounterHiRes() : 0.0;
        ~Watch() { if (WarpReaderWatch::on) WarpReaderWatch::longestMs = std::max (WarpReaderWatch::longestMs.load(), juce::Time::getMillisecondCounterHiRes() - start); }
    };

    bool readSamples (choc::buffer::ChannelArrayView<float>& destBuffer) override
    {
        const Watch watch;
        // (2026-12-23) ... and the sound before a marker goes over into it in the last 6 ms before the marker: it was cut
        // hard there, a click at almost every marker (measured: 85-90 % of them on three vocals, now 0-2 %)
        // Max Studio: at every stretch marker the stretcher starts again exactly at the marker's source position
        // (primed with the audio before it), so the sound on a marker - a word's attack - lands exactly on the
        // marker and stays crisp; between markers the speed is constant
        const auto total = (SampleCount) destBuffer.getNumFrames();
        const auto sampleRate = getSampleRate();
        SampleCount done = 0;
        prepareStandby (total);

        while (done < total)
        {
            auto n = total - done;
            const auto now = readPosition;

            // the rest of a join made in the last round / block
            if (joinedLeft > 0)
            {
                n = std::min (n, (SampleCount) joinedLeft);

                for (choc::buffer::ChannelCount c = 0; c < destBuffer.getNumChannels(); ++c)
                    std::copy_n (joined.getReadPointer ((int) c, joinLength - joinedLeft), (size_t) n,
                                 destBuffer.getChannel (c).data.data + done);

                joinedLeft -= (int) n;
                done += n;
                readPosition += n;
                continue;
            }

            // the next marker inside this block: stop just before it (or before the join that leads into it)
            bool makeJoin = false;

            for (size_t i = 0; i < map.size(); ++i)
            {
                const auto ms = toSamples (map[i].warpTime, sampleRate);

                if (ms <= now)
                    continue;

                const auto joinStart = ms - joinLength;
                const bool hasRoom = i > 0 && ms - toSamples (map[i - 1].warpTime, sampleRate) > 2 * joinLength;

                if (hasRoom && joinStart == now)
                    makeJoin = readJoin (i);

                if (makeJoin)
                    break;

                const auto stop = hasRoom && joinStart > now ? joinStart : ms;

                if (stop < now + n)
                    n = stop - now;

                break;
            }

            if (makeJoin)
                continue;

            const auto w = warpTime (map, TimePosition::fromSamples (now + 1, sampleRate));     // (the segment that starts here)
            reader->setSpeed (w.stretchRatio);

            // (2026-12-26, sound-3: the marker at 0 counts too: it was left out, and the sound up to the next marker was out of time)
            for (auto& m : map)
                if (toSamples (m.warpTime, sampleRate) == now && now != joinedInto)
                    reader->setPosition (toSamples (m.sourceTime, sampleRate));      // a marker right here: re-align

            if (reader->primeFailed)                                                 // (sound-2: the file could not be read when it was filled)
                reader->setPosition (toSamples (warpTime (map, TimePosition::fromSamples (now, sampleRate)).position, sampleRate));

            auto part = destBuffer.getFrameRange ({ (choc::buffer::FrameCount) done, (choc::buffer::FrameCount) (done + n) });

            if (! reader->readSamples (part))
                return false;

            done += n;
            readPosition += n;
        }

        return true;
    }

private:
    TimeStretchReader* reader = nullptr;
    std::unique_ptr<TimeStretchReader> second;
    TimeStretchReader* standby = nullptr;      // the one that does not play now
    int standbyFor = -1;                       // the marker it is filled for
    WarpMap map;
    SampleCount readPosition = 0, joinedInto = -1;

    // where the segment after marker i starts in its source, joinLength before the marker
    SampleCount joinSourceStart (size_t i, double nextRatio)
    {
        return toSamples (map[i].sourceTime, getSampleRate()) - (SampleCount) std::llround (joinLength * nextRatio);
    }

    // the next join within half a second: the waiting stretcher starts there and is filled a part in every block
    void prepareStandby (SampleCount blockSize)
    {
        if (standby == nullptr || blockSize <= 0)
            return;

        const auto sampleRate = getSampleRate();

        for (size_t i = 1; i < map.size(); ++i)
        {
            const auto ms = toSamples (map[i].warpTime, sampleRate);
            const auto left = ms - joinLength - readPosition;

            if (left < 0)
                continue;

            if (left > (SampleCount) (sampleRate * 0.5) || ms - toSamples (map[i - 1].warpTime, sampleRate) <= 2 * joinLength)
                return;

            if (standbyFor != (int) i)
            {
                const auto ratio = warpTime (map, TimePosition::fromSamples (ms + 1, sampleRate)).stretchRatio;
                const auto start = joinSourceStart (i, ratio);

                if (start < 0)
                    return;

                standby->setSpeed (ratio);
                standby->beginPosition (start);
                standbyFor = (int) i;
            }

            const auto blocksLeft = std::max ((SampleCount) 1, left / blockSize);
            standby->stepPrime ((int) std::max ((SampleCount) 1, (SampleCount) (2 * (standby->primeLeft / TimeStretchReader::chunkSize + 1)) / blocksLeft + 1));
            return;
        }
    }
    juce::AudioBuffer<float> joined, incoming;
    int joinLength = 0, joinedLeft = 0;

    // the last joinLength samples before marker i: what plays now goes on and fades out, the next segment (started that
    // much earlier in its source) fades in, so at the marker itself only the new segment sounds
    bool readJoin (size_t i)
    {
        const auto sampleRate = getSampleRate();
        const auto numFrames = (choc::buffer::FrameCount) joinLength;
        auto outView = toBufferView (joined).getStart (numFrames);
        auto inView  = toBufferView (incoming).getStart (numFrames);
        const auto ms = toSamples (map[i].warpTime, sampleRate);
        const auto next = warpTime (map, TimePosition::fromSamples (ms + 1, sampleRate));
        const auto start = joinSourceStart (i, next.stretchRatio);

        if (start < 0)
            return false;

        reader->setSpeed (warpTime (map, TimePosition::fromSamples (ms - joinLength + 1, sampleRate)).stretchRatio);

        if (! reader->readSamples (outView))
            joined.clear();

        if (standby != nullptr && standbyFor == (int) i && std::abs (start - reader->getPosition()) > 10)
        {
            standby->stepPrime (std::numeric_limits<int>::max());      // (whatever is left: nothing, as a rule)
            std::swap (reader, standby);
            standbyFor = -1;

            if (reader->primeFailed)
                reader->setPosition (start);
        }
        else
        {
            reader->setSpeed (next.stretchRatio);
            reader->setPosition (start);
        }

        if (! reader->readSamples (inView))
            incoming.clear();

        double ab = 0, aa = 0, bb = 0;

        for (int c = 0; c < joined.getNumChannels(); ++c)
        {
            auto* a = joined.getReadPointer (c);
            auto* b = incoming.getReadPointer (c);

            for (int k = 0; k < joinLength; ++k)
            {
                ab += (double) a[k] * b[k];
                aa += (double) a[k] * a[k];
                bb += (double) b[k] * b[k];
            }
        }

        // (level: two sounds that are not alike would dip in the middle of the fade)
        const auto alike = aa * bb > 1.0e-18 ? juce::jlimit (0.0, 1.0, ab / std::sqrt (aa * bb)) : 1.0;

        for (int k = 0; k < joinLength; ++k)
        {
            const auto in = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * (k + 0.5) / joinLength), out = 1.0 - in;
            const auto level = 1.0 / std::sqrt (in * in + out * out + 2.0 * alike * in * out);

            for (int c = 0; c < joined.getNumChannels(); ++c)
                joined.setSample (c, k, (float) (level * (joined.getSample (c, k) * out + incoming.getSample (c, k) * in)));
        }

        joinedLeft = joinLength;
        joinedInto = ms;
        return true;
    }

    void setSourcePosition (SampleCount pos)
    {
        const auto sampleRate = getSampleRate();
        const auto sourceTime = TimePosition::fromSamples (pos, sampleRate);
        const auto warpedTime = warpTime (map, sourceTime).position;
        const auto warpedSamplePos = toSamples (warpedTime, sampleRate);
        reader->setPosition (warpedSamplePos);
    }
};


//==============================================================================
class PitchAdjustReader final   : public SingleInputAudioReader
{
public:
    PitchAdjustReader (std::unique_ptr<AudioReader> input,
                       TimeStretchReaderBase* timeStretcher,
                       const tempo::Sequence& fileTempoSequence)
        : SingleInputAudioReader (std::move (input)),
          timeStretchSource (timeStretcher),
          rootPitch (fileTempoSequence.getKeyAt (0s).pitch),
          syncToKey (true)
    {
        assert (timeStretchSource != nullptr);
    }

    PitchAdjustReader (std::unique_ptr<AudioReader> input,
                       TimeStretchReaderBase* timeStretcher,
                       float numSemitones)
        : SingleInputAudioReader (std::move (input)),
          timeStretchSource (timeStretcher),
          numSemitonesShift (numSemitones)
    {
        assert (timeStretchSource != nullptr);
    }

    void setKey (tempo::Key newKey)
    {
        key = newKey;
    }

    bool readSamples (choc::buffer::ChannelArrayView<float>& destBuffer) override
    {
        if (syncToKey)
        {
            int pitch = key.pitch;
            int transposeBase = pitch - rootPitch;

            while (transposeBase > 6)  transposeBase -= 12;
            while (transposeBase < -6) transposeBase += 12;

            timeStretchSource->setPitch (static_cast<double> (transposeBase));
        }
        else
        {
            timeStretchSource->setPitch (static_cast<double> (numSemitonesShift));
        }

        return SingleInputAudioReader::readSamples (destBuffer);
    }

    TimeStretchReaderBase* timeStretchSource;
    const int rootPitch = 60;
    tempo::Key key;

    bool syncToKey = false;
    float numSemitonesShift = 0.0f;
};


//==============================================================================
class TimeRangeReader final : public SingleInputAudioReader
{
public:
    TimeRangeReader (std::unique_ptr<ResamplerReader> input)
        : SingleInputAudioReader (std::move (input)),
          resamplerReader (static_cast<ResamplerReader*> (source.get()))
    {
    }

    TimeRangeReader (std::unique_ptr<TimeStretchReaderBase> input)
        : SingleInputAudioReader (std::move (input)),
          timeStretchSource (static_cast<TimeStretchReaderBase*> (source.get()))
    {
    }

    TimeRangeReader (std::unique_ptr<AudioReader> input,
                     TimeStretchReaderBase* timeStretcher)
        : SingleInputAudioReader (std::move (input)),
          timeStretchSource (timeStretcher)
    {
        assert (timeStretcher != nullptr);
    }

    bool read (TimeRange tr,
               choc::buffer::ChannelArrayView<float>& destBuffer,
               TimeDuration editDuration,
               bool isContiguous,
               double playbackSpeedRatio)
    {
        const auto numSourceSamples = toSamples (tr.getLength(), getSampleRate());

        if (numSourceSamples == 0)
        {
            destBuffer.clear();
            return true;
        }

        const auto blockSpeedRatio = (tr.getLength() / editDuration) * playbackSpeedRatio;

        if (timeStretchSource)
            timeStretchSource->setSpeed (blockSpeedRatio);
        else
            resamplerReader->setSpeedRatio (blockSpeedRatio);

        setPosition (tr.getStart());

        if (! isContiguous)
            reset();

        return readSamples (destBuffer);
    }

    // Max Studio (2026-12-26, sound-13)
    bool hasStretcher() const { return timeStretchSource != nullptr; }

    void loopComes (TimePosition start, double speed, double secondsAhead)
    {
        if (timeStretchSource != nullptr)
            timeStretchSource->loopComes (toSamples (start, getSampleRate()), speed, secondsAhead);
    }

    ResamplerReader* resamplerReader = nullptr;
    TimeStretchReaderBase* timeStretchSource = nullptr;
};


//==============================================================================
class EditToClipTimeReader final    : public AudioReader
{
public:
    EditToClipTimeReader (std::unique_ptr<TimeRangeReader> input,
                          TimeRange sourceTimeRange, TimeDuration offsetTime,
                          double speedRatioToUse)
        : source (std::move (input)),
          clipPosition (sourceTimeRange), offset (offsetTime),
          speedRatio (speedRatioToUse)
    {
    }

    bool read (TimeRange editTimeRange,
               choc::buffer::ChannelArrayView<float>& destBuffer,
               TimeDuration editDuration,
               bool isContiguous,
               double playbackSpeedRatio)
    {
        const auto clipStartOffset = toDuration (clipPosition.getStart());
        TimeRange tr ((editTimeRange.getStart() - clipStartOffset) * speedRatio,
                      (editTimeRange.getEnd() - clipStartOffset) * speedRatio);
        tr = tr + (offset * speedRatio);

        // Max Studio (2026-12-26, sound-13): a stretched clip that begins inside this block is read from its beginning on, not from the
        // beginning of the block (what comes before it is not heard): so it is known ahead what its stretcher has to be filled for
        if (source->hasStretcher() && ! tr.isEmpty())
        {
            using choc::buffer::FrameCount;
            const auto numFrames = destBuffer.getNumFrames();
            const auto numBefore = utils::numFramesBefore (numFrames, (clipPosition.getStart() - editTimeRange.getStart()) / editTimeRange.getLength());

            if (numBefore >= numFrames)
            {
                destBuffer.clear();
                return true;
            }

            if (numBefore > 0)
            {
                destBuffer.getStart (numBefore).clear();
                auto rest = destBuffer.getFrameRange ({ numBefore, numFrames });
                const auto part = (double) numBefore / numFrames;
                const auto readOk = source->read ({ tr.getStart() + tr.getLength() * part, tr.getEnd() }, rest, editDuration * (1.0 - part), isContiguous, playbackSpeedRatio);

                if (const auto numAfter = utils::numFramesBefore (numFrames, (editTimeRange.getEnd() - clipPosition.getEnd()) / editTimeRange.getLength()); numAfter > 0)
                    destBuffer.getEnd (numAfter).clear();

                return readOk;
            }
        }

        const auto readOk = source->read (tr, destBuffer, editDuration, isContiguous, playbackSpeedRatio);

        // Clear samples outside of clip position
        // N.B. this shouldn't happen when using a clip combiner as the times should be clipped correctly
        if (! tr.isEmpty())
        {
            using choc::buffer::FrameCount;
            const auto timeToClearAtStart  = editTimeRange.contains (clipPosition.getStart()) ? clipPosition.getStart() - editTimeRange.getStart() : 0_td;
            const auto timeToClearAtEnd    = editTimeRange.contains (clipPosition.getEnd())   ? editTimeRange.getEnd() - clipPosition.getEnd()     : 0_td;

            const auto editTimeRangeLength = editTimeRange.getLength();
            const auto numFrames = destBuffer.getNumFrames();

            if (timeToClearAtStart > 0_td)
            {
                const auto numSamplesToClearAtStart = static_cast<FrameCount> (numFrames * (timeToClearAtStart / editTimeRangeLength) + 0.5);
                destBuffer.getStart (numSamplesToClearAtStart).clear();
            }

            if (timeToClearAtEnd > 0_td)
            {
                const auto numSamplesToClearAtEnd = static_cast<FrameCount> (numFrames * (timeToClearAtEnd / editTimeRangeLength) + 0.5);
                destBuffer.getEnd (numSamplesToClearAtEnd).clear();
            }
        }

        return readOk;
    }

    choc::buffer::ChannelCount getNumChannels() override    { return source->getNumChannels(); }
    SampleCount getPosition() override                      { return source->getPosition(); }
    void setPosition (SampleCount t) override               { source->setPosition (t); }
    void setPosition (TimePosition t) override              { source->setPosition (t); }
    void reset() override                                   { source->reset(); }
    double getSampleRate() override                         { return source->getSampleRate(); }

    bool readSamples (choc::buffer::ChannelArrayView<float>& destBuffer) override
    {
        assert (false && "Use the other read method that takes a time range");
        return source->readSamples (destBuffer);
    }

    // Max Studio (2026-12-26, sound-13): where in the source the clip is read, and how fast, when the playhead comes to this time
    std::pair<SampleCount, double> getEntry (TimePosition editTime, double playbackSpeedRatio)
    {
        return { toSamples (toPosition (((editTime - clipPosition.getStart()) + offset) * speedRatio), getSampleRate()), speedRatio * playbackSpeedRatio };
    }

    std::unique_ptr<TimeRangeReader> source;
    const TimeRange clipPosition;
    const TimeDuration offset;
    const double speedRatio;
};


//==============================================================================
/** N.B. This has to assume a constant Edit tempo per block.
    The top level Edit player should chunk at tempo changes.
*/
class BeatRangeReader final : public AudioReader
{
public:
    BeatRangeReader (std::unique_ptr<TimeRangeReader> input,
                     BeatRange loopRange_,
                     BeatDuration offset_,
                     std::shared_ptr<BeatDuration> dynamicOffset_,
                     tempo::Sequence::Position sourceSequencePosition_)
        : source (std::move (input)),
          loopRange (loopRange_), offset (offset_),
          dynamicOffset (std::move (dynamicOffset_)),
          sourceSequencePosition (sourceSequencePosition_)
    {
        assert (dynamicOffset);
    }

    bool read (BeatRange br,
               choc::buffer::ChannelArrayView<float>& destBuffer,
               TimeDuration editDuration,
               bool isContiguous,
               double playbackSpeedRatio)
    {
        // Apply offset first
        const auto beatRangeToRead = br + offset - *dynamicOffset;

        return readLoopedBeatRange (beatRangeToRead, destBuffer, editDuration, isContiguous, playbackSpeedRatio);
    }

    choc::buffer::ChannelCount getNumChannels() override    { return source->getNumChannels(); }
    SampleCount getPosition() override                      { return source->getPosition(); }
    void setPosition (SampleCount t) override               { source->setPosition (t); }
    void setPosition (TimePosition t) override              { source->setPosition (t); }
    void reset() override                                   { source->reset(); }
    double getSampleRate() override                         { return source->getSampleRate(); }

    bool readSamples (choc::buffer::ChannelArrayView<float>& destBuffer) override
    {
        return source->readSamples (destBuffer);
    }

    // Max Studio (2026-12-26, sound-13): as in EditToClipTimeReader; clipBeats = from the clip's start, a short piece
    bool hasStretcher() const { return source->hasStretcher(); }

    std::pair<SampleCount, double> getEntry (BeatRange clipBeats, TimeDuration editDuration, double playbackSpeedRatio)
    {
        const auto br = clipBeats + offset - *dynamicOffset;
        const auto start = loopRange.isEmpty() ? br.getStart() : linearPositionToLoopPosition (br.getStart(), loopRange);
        sourceSequencePosition.set (start);
        const auto startTime = sourceSequencePosition.getTime();
        sourceSequencePosition.set (start + br.getLength());

        return { toSamples (startTime, getSampleRate()), ((sourceSequencePosition.getTime() - startTime) / editDuration) * playbackSpeedRatio };
    }

private:
    std::unique_ptr<TimeRangeReader> source;
    const BeatRange loopRange;
    const BeatDuration offset;
    std::shared_ptr<BeatDuration> dynamicOffset;
    tempo::Sequence::Position sourceSequencePosition;

    bool readLoopedBeatRange (BeatRange br,
                              choc::buffer::ChannelArrayView<float>& destBuffer,
                              TimeDuration editDuration,
                              bool isContiguous,
                              double playbackSpeedRatio)
    {
        using choc::buffer::FrameCount;

        if (loopRange.isEmpty())
            return readBeatRange (br, destBuffer, editDuration, isContiguous, playbackSpeedRatio);

        const auto s = linearPositionToLoopPosition (br.getStart(), loopRange);
        const auto e = linearPositionToLoopPosition (br.getEnd(), loopRange);

        if (s > e)
        {
            if (s >= loopRange.getEnd())
                return readBeatRange ({ loopRange.getStart(), e }, destBuffer, editDuration, isContiguous, playbackSpeedRatio);

            if (e <= loopRange.getStart())
                return readBeatRange ({ s, loopRange.getEnd() }, destBuffer, editDuration, isContiguous, playbackSpeedRatio);

            // Otherwise range is split
            const BeatRange br1 (s, loopRange.getEnd());
            const BeatRange br2 (loopRange.getStart(), e);
            const auto prop1 = br1.getLength() / br.getLength();
            const auto prop2 = 1.0 - prop1;

            const auto numFrames = destBuffer.getNumFrames();
            const auto numFrames1 = static_cast<FrameCount> (std::llround (numFrames * prop1));

            auto buffer1 = destBuffer.getStart (numFrames1);
            auto buffer2 = destBuffer.getFrameRange ({ numFrames1, numFrames });

            return readBeatRange (br1, buffer1, editDuration * prop1, isContiguous, playbackSpeedRatio)
                && readBeatRange (br2, buffer2, editDuration * prop2, false, playbackSpeedRatio);
        }

        const auto readOk = readBeatRange ({ s, e }, destBuffer, editDuration, isContiguous, playbackSpeedRatio);

        // Max Studio (2026-12-26, sound-13): the loop begins again soon
        if (const auto secondsAhead = editDuration.inSeconds() * ((loopRange.getEnd() - e) / br.getLength()); source->hasStretcher() && secondsAhead < 4.0)
        {
            sourceSequencePosition.set (loopRange.getStart());
            const auto startTime = sourceSequencePosition.getTime();
            sourceSequencePosition.set (loopRange.getStart() + br.getLength());
            source->loopComes (startTime, ((sourceSequencePosition.getTime() - startTime) / editDuration) * playbackSpeedRatio, secondsAhead);
        }

        return readOk;
    }

    bool readBeatRange (BeatRange br,
                        choc::buffer::ChannelArrayView<float>& destBuffer,
                        TimeDuration editDuration,
                        bool isContiguous,
                        double playbackSpeedRatio)
    {
        // Convert source beat range to source time range
        sourceSequencePosition.set (br.getStart());
        const auto startTime = (sourceSequencePosition.getTime());
        sourceSequencePosition.set (br.getEnd());
        const auto endTime = (sourceSequencePosition.getTime());

        return source->read ({ startTime, endTime }, destBuffer, editDuration, isContiguous, playbackSpeedRatio);
    }

    static inline BeatPosition linearPositionToLoopPosition (BeatPosition position, BeatRange loopRange)
    {
        return loopRange.getStart() + BeatDuration::fromBeats (std::fmod (position.inBeats(), loopRange.getLength().inBeats()));
    }
};

//==============================================================================
class EditToClipBeatReader final    : public AudioReader
{
public:
    EditToClipBeatReader (std::unique_ptr<BeatRangeReader> input, BeatRange clipPosition_,
                          std::shared_ptr<BeatDuration> dynamicOffset_)
        : source (std::move (input)), clipPosition (clipPosition_),
          dynamicOffset (std::move (dynamicOffset_))
    {
        assert (dynamicOffset);
    }

    bool read (BeatRange editBeatRange,
               choc::buffer::ChannelArrayView<float>& destBuffer,
               TimeDuration editDuration,
               bool isContiguous,
               double playbackSpeedRatio)
    {
        const auto clipBeatRange = editBeatRange - toDuration (clipPosition.getStart());

        // Max Studio (2026-12-26, sound-13): from the clip's beginning on, as in EditToClipTimeReader
        if (source->hasStretcher() && ! editBeatRange.isEmpty())
        {
            const auto numFrames = destBuffer.getNumFrames();
            const auto clipStart = clipPosition.getStart() + *dynamicOffset;
            const auto numBefore = utils::numFramesBefore (numFrames, (clipStart - editBeatRange.getStart()) / editBeatRange.getLength());

            if (numBefore >= numFrames)
            {
                destBuffer.clear();
                return true;
            }

            if (numBefore > 0)
            {
                auto rest = destBuffer.getFrameRange ({ numBefore, numFrames });
                const auto part = (double) numBefore / numFrames;
                const auto readOk = source->read ({ clipBeatRange.getStart() + clipBeatRange.getLength() * part, clipBeatRange.getEnd() },
                                                  rest, editDuration * (1.0 - part), isContiguous, playbackSpeedRatio);

                utils::zeroSamplesOutsideClipRange (destBuffer, editBeatRange, clipPosition + *dynamicOffset);
                return readOk;
            }
        }

        const auto readOk = source->read (clipBeatRange, destBuffer, editDuration, isContiguous, playbackSpeedRatio);

        utils::zeroSamplesOutsideClipRange (destBuffer, editBeatRange, clipPosition + *dynamicOffset);

        return readOk;
    }

    choc::buffer::ChannelCount getNumChannels() override    { return source->getNumChannels(); }
    SampleCount getPosition() override                      { return source->getPosition(); }
    void setPosition (SampleCount t) override               { source->setPosition (t); }
    void setPosition (TimePosition t) override              { source->setPosition (t); }
    void reset() override                                   { source->reset(); }
    double getSampleRate() override                         { return source->getSampleRate(); }

    bool readSamples (choc::buffer::ChannelArrayView<float>& destBuffer) override
    {
        jassertfalse;
        return source->readSamples (destBuffer);
    }

    // Max Studio (2026-12-26, sound-13)
    std::pair<SampleCount, double> getEntry (BeatRange editBeats, TimeDuration editDuration, double playbackSpeedRatio)
    {
        return source->getEntry (editBeats - toDuration (clipPosition.getStart()), editDuration, playbackSpeedRatio);
    }

private:
    std::unique_ptr<BeatRangeReader> source;
    const BeatRange clipPosition;
    std::shared_ptr<BeatDuration> dynamicOffset;
};


//==============================================================================
class EditReader
{
public:
    EditReader (std::unique_ptr<EditToClipBeatReader> beatReader,
                std::unique_ptr<EditToClipTimeReader> timeReader)
        : editToClipBeatReader (std::move (beatReader)),
          editToClipTimeReader (std::move (timeReader))
    {
        assert ((editToClipBeatReader || editToClipTimeReader) && "Must supply one valid reader");
    }

    bool isBeatBased() const            { return editToClipBeatReader != nullptr; }
    bool isTimeBased() const            { return editToClipTimeReader != nullptr; }

    choc::buffer::ChannelCount getNumChannels() const
    {
        return editToClipBeatReader ? editToClipBeatReader->getNumChannels()
                                    : editToClipTimeReader->getNumChannels();
    }

    bool read (BeatRange editBeatRange,
               TimeRange editTimeRange,
               choc::buffer::ChannelArrayView<float>& destBuffer,
               bool isContiguous,
               double playbackSpeedRatio)
    {
        const auto editDuration = editTimeRange.getLength();

        if (editToClipBeatReader)
            return editToClipBeatReader->read (editBeatRange, destBuffer, editDuration, isContiguous, playbackSpeedRatio);

        if (editToClipTimeReader)
            return editToClipTimeReader->read (editTimeRange, destBuffer, editDuration, isContiguous, playbackSpeedRatio);

        return false;
    }

    // Max Studio (2026-12-26, sound-13): the place in the source and the speed at which the clip is read at this time
    std::pair<SampleCount, double> getEntry (TimePosition editTime, const tempo::Sequence* tempo, double playbackSpeedRatio)
    {
        if (editToClipTimeReader)
            return editToClipTimeReader->getEntry (editTime, playbackSpeedRatio);

        if (tempo == nullptr)
            return { 0, 1.0 };

        const auto piece = TimeDuration::fromSeconds (0.01);
        return editToClipBeatReader->getEntry ({ tempo->toBeats (editTime), tempo->toBeats (editTime + piece) }, piece, playbackSpeedRatio);
    }

private:
    std::unique_ptr<EditToClipBeatReader> editToClipBeatReader;
    std::unique_ptr<EditToClipTimeReader> editToClipTimeReader;
};

//==============================================================================
class SpeedFadeEditReader
{
public:
    SpeedFadeEditReader (std::unique_ptr<EditReader> editReader,
                         SpeedFadeDescription speedFadeDesc,
                         std::optional<tempo::Sequence::Position> editTempoPosition)
        : reader (std::move (editReader)),
          fadeDesc (speedFadeDesc),
          tempoPosition (std::move (editTempoPosition))
    {
        for (int i = (int) getNumChannels(); --i >= 0;)
        {
            resamplers.emplace_back (juce::LagrangeInterpolator());
            resamplers.back().reset();
        }
    }

    bool isBeatBased() const            { return reader->isBeatBased(); }
    bool isTimeBased() const            { return reader->isTimeBased(); }

    std::pair<SampleCount, double> getEntry (TimePosition editTime, const tempo::Sequence* tempo, double playbackSpeedRatio)     // Max Studio
    {
        return reader->getEntry (editTime, tempo, playbackSpeedRatio);
    }

    choc::buffer::ChannelCount getNumChannels() const
    {
        return reader->getNumChannels();
    }

    bool read (BeatRange editBeatRange,
               TimeRange editTimeRange,
               choc::buffer::ChannelArrayView<float>& destBuffer,
               bool isContiguous,
               double playbackSpeedRatio)
    {
        if (! shouldWarp() || editTimeRange.isEmpty())
            return reader->read (editBeatRange, editTimeRange, destBuffer, isContiguous, playbackSpeedRatio);

        // Max Studio (2026-12-26): a block over the clip's edge: only the part inside it is read. The ramp begins (ends) half its length away
        // from the edge, so that half was squeezed into this one block: a chirp at the end of a tape stop, at the start of a tape start
        if (const auto numFramesInBlock = destBuffer.getNumFrames(); numFramesInBlock > 0)
        {
            const auto partAt = [&] (TimePosition t) { return (t - editTimeRange.getStart()) / editTimeRange.getLength(); };
            const auto from = fadeDesc.inTimeRange.isEmpty() ? 0 : utils::numFramesBefore (numFramesInBlock, partAt (fadeDesc.inTimeRange.getStart()));
            const auto to = fadeDesc.outTimeRange.isEmpty() ? numFramesInBlock : utils::numFramesBefore (numFramesInBlock, partAt (fadeDesc.outTimeRange.getEnd()));

            if (from >= to)
            {
                destBuffer.clear();
                return true;
            }

            if (from > 0 || to < numFramesInBlock)
            {
                const auto start = fadeDesc.inTimeRange.isEmpty() ? editTimeRange.getStart() : std::max (editTimeRange.getStart(), fadeDesc.inTimeRange.getStart());
                const auto end = fadeDesc.outTimeRange.isEmpty() ? editTimeRange.getEnd() : std::min (editTimeRange.getEnd(), fadeDesc.outTimeRange.getEnd());
                destBuffer.clear();
                auto inside = destBuffer.getFrameRange ({ from, to });
                return end <= start || readWarped (editBeatRange, { start, end }, inside, isContiguous, playbackSpeedRatio);
            }
        }

        return readWarped (editBeatRange, editTimeRange, destBuffer, isContiguous, playbackSpeedRatio);
    }

private:
    bool readWarped (BeatRange editBeatRange,
                     TimeRange editTimeRange,
                     choc::buffer::ChannelArrayView<float>& destBuffer,
                     bool isContiguous,
                     double playbackSpeedRatio)
    {
        const auto originalDuration = editTimeRange.getLength();
        std::tie (editBeatRange, editTimeRange) = warpTimeRanges (editBeatRange, editTimeRange);

        const auto editDuration = editTimeRange.getLength();
        const auto ratio = editDuration / originalDuration;

        const auto numChannels = destBuffer.getNumChannels();
        assert (numChannels <= (choc::buffer::ChannelCount) resamplers.size());
        assert (destBuffer.getNumChannels() == numChannels);

        const auto numFrames = destBuffer.getNumFrames();
        const int numSourceFramesToRead = static_cast<int> ((numFrames * ratio) + 0.5);
        AudioScratchBuffer sourceData ((int) numChannels, numSourceFramesToRead);
        auto sourceDataView = toBufferView (sourceData.buffer);
        sourceDataView.clear();
        const bool ok = reader->read (editBeatRange, editTimeRange, sourceDataView, isContiguous, playbackSpeedRatio);

        const auto resamplerRatio = static_cast<double> (numSourceFramesToRead) / numFrames;

        for (choc::buffer::ChannelCount channel = 0; channel < numChannels; ++channel)
        {
            if (channel < (choc::buffer::ChannelCount) resamplers.size())
            {
                const auto src = sourceData.buffer.getReadPointer ((int) channel);
                const auto dest = destBuffer.getIterator (channel).sample;

                auto& resampler = resamplers[(size_t) channel];
                resampler.process (resamplerRatio, src, dest, (int) numFrames);
            }
            else
            {
                destBuffer.getChannel (channel).clear();
            }
        }

        return ok;
    }

    std::unique_ptr<EditReader> reader;

    SpeedFadeDescription fadeDesc;
    std::optional<tempo::Sequence::Position> tempoPosition;
    std::vector<juce::LagrangeInterpolator> resamplers;

    bool shouldWarp() const
    {
        return tempoPosition && ! fadeDesc.isEmpty();
    }

    std::pair<BeatRange, TimeRange> warpTimeRanges (BeatRange br, TimeRange tr)
    {
        assert (shouldWarp());
        tr = { warpTimePosition (tr.getStart()),
               warpTimePosition (tr.getEnd()) };

        tempoPosition->set (tr.getStart());
        const auto startBeat = tempoPosition->getBeats();
        tempoPosition->set (tr.getEnd());
        const auto endBeat = tempoPosition->getBeats();
        br = { startBeat, endBeat };

        return { br, tr };
    }

    TimePosition warpTimePosition (TimePosition tp)
    {
        if (! fadeDesc.inTimeRange.isEmpty()
            && fadeDesc.inTimeRange.containsInclusive (tp))
        {
            const auto prop = (tp - fadeDesc.inTimeRange.getStart()) / fadeDesc.inTimeRange.getLength();
            const auto newProp = rescale (fadeDesc.fadeInType, prop, true);
            return fadeDesc.inTimeRange.getStart() + (fadeDesc.inTimeRange.getLength() * newProp);
        }
        else if (! fadeDesc.outTimeRange.isEmpty()
                 && fadeDesc.outTimeRange.containsInclusive (tp))
        {
            const auto prop = (tp - fadeDesc.outTimeRange.getStart()) / fadeDesc.outTimeRange.getLength();
            const auto newProp = rescale (fadeDesc.fadeOutType, prop, false);
            return fadeDesc.outTimeRange.getStart() + (fadeDesc.outTimeRange.getLength() * newProp);
        }

        return tp;
    }

    static double rescale (AudioFadeCurve::Type t, double proportion, bool rampUp)
    {
        switch (t)
        {
            case AudioFadeCurve::convex:
                return rampUp ? (-2.0 * std::cos ((juce::MathConstants<double>::pi * proportion) / 2.0)) / juce::MathConstants<double>::pi + 1.0
                              : 1.0 - ((-2.0 * std::cos ((juce::MathConstants<double>::pi * (proportion - 1.0)) / 2.0)) / juce::MathConstants<double>::pi + 1.0);

            case AudioFadeCurve::concave:
                return rampUp ? proportion - (2.0 * std::sin ((juce::MathConstants<double>::pi * proportion) / 2.0)) / juce::MathConstants<double>::pi + (2.0 / juce::MathConstants<double>::pi)
                              : ((2.0 * std::sin ((juce::MathConstants<double>::pi * (proportion + 1.0)) / 2.0)) / juce::MathConstants<double>::pi) + proportion - (2.0 / juce::MathConstants<double>::pi);

            case AudioFadeCurve::sCurve:
                return rampUp ? (proportion / 2.0) - (std::sin (juce::MathConstants<double>::pi * proportion) / (2.0 * juce::MathConstants<double>::pi)) + 0.5
                              : std::sin (juce::MathConstants<double>::pi * proportion) / (2.0 * juce::MathConstants<double>::pi) + (proportion / 2.0);

            case AudioFadeCurve::linear:
            default:
                return rampUp ? (juce::square (proportion) * 0.5) + 0.5
                              : ((-juce::square (proportion - 1.0)) * 0.5) + 0.5;
        }
    }
};


//==============================================================================
//==============================================================================
// Max Studio (2026-12-26): the reader of a clip's file. A compressed file is read through the shared buffered file
static AudioFileCache::Reader::Ptr createClipFileReader (const AudioFile& audioFile)
{
    auto& manager = audioFile.engine->getAudioFileManager();

    if (audioFile.getInfo().needsCachedProxy)
        if (auto bufferedFileReader = audioFile.engine->getBufferedAudioFileManager().get (audioFile.getFile()))
            if (auto r = manager.cache.createAudioFormatReaderWithTimeout ([&bufferedFileReader] (juce::TimeSliceThread&, int) -> std::unique_ptr<AudioFormatReaderWithTimeout>
                                                                           {
                                                                               return std::make_unique<BufferedFileReaderWrapper> (std::move (bufferedFileReader));
                                                                           }))
                return r;

    return manager.cache.createReader (audioFile);
}

//==============================================================================
struct WaveNode::PerChannelState
{
    PerChannelState()    { resampler.reset(); }

    float lastGain = 0;
    bool hasLastGain = false;       // Max Studio: a gain moved while it plays goes over in one block, without a step

    juce::LagrangeInterpolator resampler;
    float lastSample = 0;
    bool resamplerNeedsPriming = true;
};


//==============================================================================
WaveNode::WaveNode (const AudioFile& af,
                    TimeRange editTime,
                    TimeDuration off,
                    TimeRange loop,
                    LiveClipLevel level,
                    double speed,
                    const ChannelConfiguration& channelSetToUse,
                    const ChannelConfiguration& destChannelsToFill,
                    ProcessState& ps,
                    EditItemID itemIDToUse,
                    bool isRendering,
                    std::shared_ptr<AudioClipPlayhead> playheadToUse)
   : TracktionEngineNode (ps),
     editPosition (editTime),
     loopSection (TimePosition::fromSeconds (loop.getStart().inSeconds() * speed),
                  TimePosition::fromSeconds (loop.getEnd().inSeconds() * speed)),
     offset (off),
     originalSpeedRatio (speed),
     editItemID (itemIDToUse),
     isOfflineRender (isRendering),
     audioFile (af),
     clipLevel (level),
     playhead (std::move (playheadToUse)),
     sourceChannels (channelSetToUse),
     destChannels (destChannelsToFill)
{
}

tracktion::graph::NodeProperties WaveNode::getNodeProperties()
{
    tracktion::graph::NodeProperties props;
    props.hasAudio = true;
    props.hasMidi = false;
    props.numberOfChannels = destChannels.getNumChannels();
    props.nodeID = (size_t) editItemID.getRawID();

    return props;
}

void WaveNode::prepareToPlay (const tracktion::graph::PlaybackInitialisationInfo& info)
{
    reader = createClipFileReader (audioFile);
    outputSampleRate = info.sampleRate;
    editPositionInSamples = tracktion::toSamples ({ editPosition.getStart(), editPosition.getEnd() }, outputSampleRate);
    updateFileSampleRate();

    const int numChannelsToUse = std::max (sourceChannels.getNumChannels(), reader != nullptr ? reader->getNumChannels() : 0);
    replaceChannelStateIfPossible (info.nodeGraphToReplace, numChannelsToUse);

    if (! channelState)
    {
        channelState = std::make_shared<juce::OwnedArray<PerChannelState>>();

        if (reader != nullptr)
            for (int i = numChannelsToUse; --i >= 0;)
                channelState->add (new PerChannelState());
    }
}

bool WaveNode::isReadyToProcess()
{
    // Only check this whilst rendering or it will block whilst the proxies are being created
    if (! isOfflineRender)
        return true;

    // If the hash is 0 it means an empty file path which means a missing file so
    // this will never return a valid reader and we should just bail
    if (audioFile.isNull())
        return true;

    if (reader == nullptr)
    {
        reader = createClipFileReader (audioFile);

        if (reader == nullptr)
            return false;
    }

    if (audioFileSampleRate == 0.0 && ! updateFileSampleRate())
        return false;

    return true;
}

void WaveNode::process (ProcessContext& pc)
{
    SCOPED_REALTIME_CHECK
    assert (outputSampleRate == getSampleRate());

    //TODO: Might get a performance boost by pre-setting the file position in prepareForNextBlock
    processSection (pc, getTimelineSampleRange());
}

//==============================================================================
int64_t WaveNode::editPositionToFileSample (int64_t timelinePosition) const noexcept
{
    // Convert timelinePosition in samples to edit time
    return editTimeToFileSample (TimePosition::fromSamples (timelinePosition, outputSampleRate));
}

int64_t WaveNode::editTimeToFileSample (TimePosition editTime) const noexcept
{
    // N.B. floor rather than truncate so times before the clip start (which happen when a
    // block straddles it) round to the nearest sample like all the others
    // Max Studio (2026-12-26, sound-1): 0.501, not 0.5: a clip that starts exactly on half a sample (128 BPM, 1/32) went to and fro by one sample
    return (int64_t) std::floor ((editTime - toDuration (editPosition.getStart() - offset)).inSeconds()
                                  * originalSpeedRatio * audioFileSampleRate + 0.501);
}

bool WaveNode::updateFileSampleRate()
{
    using namespace tracktion::graph;

    if (reader == nullptr)
        return false;

    audioFileSampleRate = reader->getSampleRate();

    if (audioFileSampleRate <= 0)
        return false;

    if (! loopSection.isEmpty())
        reader->setLoopRange ({ tracktion::toSamples (loopSection.getStart(), audioFileSampleRate),
                                tracktion::toSamples (loopSection.getEnd(), audioFileSampleRate) });

    return true;
}

void WaveNode::replaceChannelStateIfPossible (NodeGraph* nodeGraphToReplace, int numChannelsToUse)
{
    const auto nodeID = (size_t) editItemID.getRawID();
    assert (getNodeProperties().nodeID == nodeID);
    auto oldWaveNode = findNodeWithIDIfNonZero<WaveNode> (nodeGraphToReplace, nodeID);

    if (oldWaveNode != nullptr)
        replaceChannelStateIfPossible (*oldWaveNode, numChannelsToUse);

    if (isOfflineRender || nodeGraphToReplace == nullptr)
        return;

    if (oldWaveNode != nullptr && continues (*oldWaveNode))     // (left-1: an unchanged clip does not look through all the others)
        return;

    // Max Studio (2026-12-26): a clip that comes under the playhead while it plays (dropped there, moved, its speed set back to 1)
    // fades in over a few samples; one that goes on with the same samples (cut, trimmed, anything else edited) goes on as it is
    for (auto& n : nodeGraphToReplace->sortedNodes)
        if (auto other = dynamic_cast<WaveNode*> (n.node))
            if (other != this && continues (*other))
                return;

    fadeFirstBlock = true;

    if (channelState == nullptr)
    {
        if (auto stretched = findNodeWithIDIfNonZero<WaveNodeRealTime> (nodeGraphToReplace, nodeID))
        {
            const auto last = stretched->getLastSamples();
            channelState = std::make_shared<juce::OwnedArray<PerChannelState>>();

            for (int i = 0; i < numChannelsToUse; ++i)
                channelState->add (new PerChannelState())->lastSample = (size_t) i < last.size() ? last[(size_t) i] : 0.0f;
        }
    }
}

bool WaveNode::continues (const WaveNode& o) const
{
    return o.audioFile.getHash() == audioFile.getHash()
            && o.loopSection == loopSection
            && std::abs (o.originalSpeedRatio - originalSpeedRatio) < 1.0e-9
            && std::abs (((o.editPosition.getStart() - o.offset) - (editPosition.getStart() - offset)).inSeconds()) < 1.0e-6
            && o.editPosition.getStart() <= editPosition.getStart() && editPosition.getStart() < o.editPosition.getEnd();
}

std::vector<float> WaveNode::getLastSamples() const
{
    std::vector<float> last;

    if (channelState != nullptr)
        for (auto s : *channelState)
            last.push_back (s->lastSample);

    return last;
}

void WaveNode::replaceChannelStateIfPossible (WaveNode& other, int numChannelsToUse)
{
    if (other.editItemID != editItemID)
        return;

    if (! other.channelState)
        return;

    if (other.channelState->size() == numChannelsToUse)
        channelState = other.channelState;
}

void WaveNode::processSection (ProcessContext& pc, juce::Range<int64_t> timelineRange)
{
    const auto sectionEditTime = tracktion::timeRangeFromSamples (timelineRange, outputSampleRate);

    if (reader == nullptr
         || sectionEditTime.getEnd() <= editPosition.getStart()
         || sectionEditTime.getStart() >= editPosition.getEnd())
        return;

    SCOPED_REALTIME_CHECK

    if (audioFileSampleRate == 0.0 && ! updateFileSampleRate())
        return;

    const auto fileStart       = editTimeToFileSample (sectionEditTime.getStart());
    const auto fileEnd         = editTimeToFileSample (sectionEditTime.getEnd());
    const auto numFileSamples  = (int) (fileEnd - fileStart);

    if (playhead != nullptr)
    {
        auto fileTime = TimePosition::fromSamples (fileStart, audioFileSampleRate);

        if (! loopSection.isEmpty() && fileTime >= loopSection.getStart())
        {
            const auto loopLen = loopSection.getLength().inSeconds();
            const auto pastStart = (fileTime - loopSection.getStart()).inSeconds();
            fileTime = loopSection.getStart() + TimeDuration::fromSeconds (std::fmod (pastStart, loopLen));
        }

        playhead->setPosition (fileTime);
    }

    reader->setReadPosition (fileStart);

    auto destBuffer = pc.buffers.audio;
    auto numFrames = destBuffer.getNumFrames();
    auto numChannels = (choc::buffer::ChannelCount) destChannels.size();
    assert (pc.buffers.audio.getNumChannels() == numChannels);

    // The resampler's output lags its input by its base latency, so read that many extra
    // frames and feed the resampler from that far in. After a reset, the skipped frames
    // prime its history so the first output frame lines up with fileStart
    constexpr int resamplerLatency = static_cast<int> (juce::LagrangeInterpolator::getBaseLatency());
    const auto numFileSamplesToRead = numFileSamples + resamplerLatency + 2;

    AudioScratchBuffer fileData ((int) numChannels, numFileSamplesToRead);

    // Max Studio (2026-12-26, sound-1): the same rules as in WaveNodeRealTime: a clip that begins in this block begins as it is (a kick
    // at the place where Play was pressed kept no attack), and the file is never waited for on the audio thread (3 ms for each clip)
    const bool sectionContainsStartOfClip = sectionEditTime.contains (editPosition.getStart());
    const bool isContiguous = getPlayHeadState().isContiguousWithPreviousBlock();
    uint32_t lastSampleFadeLength = std::exchange (fadeFirstBlock, false) && ! sectionContainsStartOfClip ? std::min (numFrames, 10u) : 0;

    if (numFileSamples > 0)
    {
        SCOPED_REALTIME_CHECK

        if (reader->readSamples (numFileSamplesToRead, fileData.buffer, destChannels, 0,
                                 sourceChannels,
                                 isOfflineRender ? 5000 : 0))
        {
            if (! isContiguous && ! getPlayHeadState().isFirstBlockOfLoop() && ! sectionContainsStartOfClip)
                lastSampleFadeLength = std::min (numFrames, 40u);
        }
        else
        {
            lastSampleFadeLength = std::min (numFrames, 40u);
            fileData.buffer.clear();
            fadeFirstBlock = ! isOfflineRender;
        }
    }
    else
    {
        lastSampleFadeLength = std::min (numFrames, 40u);

        for (choc::buffer::ChannelCount channel = 0; channel < numChannels; ++channel)
        {
            if (channel >= (choc::buffer::ChannelCount) channelState->size())
                continue;

            auto& state = *channelState->getUnchecked ((int) channel);

            if (state.lastSample == 0.0)
                continue;

            const auto dest = destBuffer.getIterator (channel).sample;

            for (uint32_t i = 0; i < lastSampleFadeLength; ++i)
            {
                auto alpha = static_cast<float> (i) / static_cast<float> (lastSampleFadeLength);
                dest[i] = state.lastSample * (1.0f - alpha);
            }
        }

        for (auto state : *channelState)
        {
            state->resampler.reset();
            state->resamplerNeedsPriming = true;
            state->lastSample = 0.0;
        }

        return;
    }

    auto ratio = numFileSamples / (double) numFrames;

    if (ratio <= 0.0)
        return;

    float gains[2];

    // For stereo, use the pan, otherwise ignore it
    if (numChannels == 2)
        clipLevel.getLeftAndRightGains (gains[0], gains[1]);
    else
        gains[0] = gains[1] = clipLevel.getGainIncludingMute();

    if (getPlayHead().isUserDragging())
    {
        gains[0] *= 0.4f;
        gains[1] *= 0.4f;
    }

    for (choc::buffer::ChannelCount channel = 0; channel < numChannels; ++channel)
    {
        if (channel < (choc::buffer::ChannelCount) channelState->size())
        {
            const auto src = fileData.buffer.getReadPointer ((int) channel);
            const auto dest = destBuffer.getIterator (channel).sample;

            auto& state = *channelState->getUnchecked ((int) channel);

            if (std::exchange (state.resamplerNeedsPriming, false))
            {
                float discarded[resamplerLatency];
                state.resampler.process (1.0, src, discarded, resamplerLatency);
            }

            const auto gain = gains[channel & 1];

            if (state.hasLastGain && isContiguous && ! sectionContainsStartOfClip && state.lastGain != gain)      // Max Studio (2026-12-26, c9-3): not from the gain of its last pass
            {
                state.resampler.processAdding (ratio, src + resamplerLatency, dest, (int) numFrames, 1.0f);
                const auto step = (gain - state.lastGain) / (float) numFrames;

                for (choc::buffer::FrameCount i = 0; i < numFrames; ++i)
                    dest[i] *= state.lastGain + step * (float) (i + 1);
            }
            else
            {
                state.resampler.processAdding (ratio, src + resamplerLatency, dest, (int) numFrames, gain);
            }

            state.lastGain = gain;
            state.hasLastGain = true;

            if (lastSampleFadeLength > 0)
            {
                for (uint32_t i = 0; i < lastSampleFadeLength; ++i)
                {
                    auto alpha = static_cast<float> (i) / static_cast<float> (lastSampleFadeLength);
                    dest[i] = alpha * dest[i] + state.lastSample * (1.0f - alpha);
                }
            }

            state.lastSample = dest[numFrames - 1];
        }
        else
        {
            // This path gets taken if more dest channels are requested than source channels provided
            destBuffer.getChannel (channel).clear();
        }
    }

    // Silence any samples before or after our edit time range
    // N.B. this shouldn't happen when using a clip combiner as the times should be clipped correctly
    {
        auto numSamplesToClearAtStart = std::min (editPositionInSamples.getStart() - timelineRange.getStart(), (SampleCount) destBuffer.getNumFrames());
        auto numSamplesToClearAtEnd = std::min (timelineRange.getEnd() - editPositionInSamples.getEnd(), (SampleCount) destBuffer.getNumFrames());

        if (numSamplesToClearAtStart > 0)
            destBuffer.getStart ((choc::buffer::FrameCount) numSamplesToClearAtStart).clear();

        if (numSamplesToClearAtEnd > 0)
            destBuffer.getEnd ((choc::buffer::FrameCount) numSamplesToClearAtEnd).clear();
    }
}


//==============================================================================
//==============================================================================
WaveNodeRealTime::WaveNodeRealTime (const AudioFile& af,
                                    TimeRange editTime,
                                    TimeDuration off,
                                    TimeRange loop,
                                    LiveClipLevel level,
                                    double speed,
                                    const ChannelConfiguration& channelSetToUse,
                                    const ChannelConfiguration& destChannelsToFill,
                                    ProcessState& ps,
                                    EditItemID itemIDToUse,
                                    bool isRendering,
                                    ResamplingQuality resamplingQualityToUse,
                                    SpeedFadeDescription speedDesc,
                                    std::optional<tempo::Sequence::Position> editTempoSeq,
                                    TimeStretcher::Mode mode,
                                    TimeStretcher::ElastiqueProOptions options,
                                    float pitchChange,
                                    ReadAhead readAhead_,
                                    std::shared_ptr<AudioClipPlayhead> playheadToUse,
                                    std::optional<WarpMap> warp)
    : TracktionEngineNode (ps),
      editPositionTime (editTime),
      loopSectionTime (loop.rescaled (loop.getStart(), speed)),
      offsetTime (off),
      speedRatio (speed),
      editItemID (itemIDToUse),
      isOfflineRender (isRendering),
      resamplingQuality (resamplingQualityToUse),
      audioFile (af),
      speedFadeDescription (std::move (speedDesc)),
      editTempoSequence (std::move (editTempoSeq)),
      timeStretcherMode (utils::replaceElastiqueWithDirectModeIfNotRendering (mode, isRendering)),
      elastiqueProOptions (options),
      clipLevel (level),
      playhead (std::move (playheadToUse)),
      channelsToUse (channelSetToUse),
      destChannels (destChannelsToFill),
      pitchChangeSemitones (pitchChange),
      readAhead (readAhead_)
{
    // This won't work with invalid or non-existent files!
    jassert (! audioFile.isNull());

    auto removeRoundingError = [] (auto d) { return static_cast<float> (d.inSeconds()); };
    hash_combine (stateHash, removeRoundingError (editPositionTime.getStart()));
    hash_combine (stateHash, removeRoundingError (editPositionTime.getEnd()));
    hash_combine (stateHash, removeRoundingError (loopSectionTime.getStart()));
    hash_combine (stateHash, removeRoundingError (loopSectionTime.getEnd()));
    hash_combine (stateHash, removeRoundingError (offsetTime));
    hash_combine (stateHash, speedRatio);
    hash_combine (stateHash, editItemID.getRawID());
    hash_combine (stateHash, channelsToUse.getNumChannels());
    hash_combine (stateHash, destChannels.getNumChannels());
    hash_combine (stateHash, audioFile.getHash());
    hash_combine (stateHash, resamplingQualityToUse);
    hash_combine (stateHash, speedFadeDescription);
    hash_combine (stateHash, static_cast<int> (timeStretcherMode));
    hash_combine (stateHash, elastiqueProOptions.toString().hashCode());
    hash_combine (stateHash, pitchChangeSemitones);

    // Max Studio: stretch markers on an ordinary (time-based) clip, without proxy files
    if (warp && warp->size() > 1)
    {
        warpMap = std::move (warp);
        hash_combine (stateHash, *warpMap);
    }
}

WaveNodeRealTime::WaveNodeRealTime (BeatConfig c)
    : TracktionEngineNode (c.processState),
      editPositionBeats (c.editTime),
      loopSectionBeats (c.loopSection),
      offsetBeats (c.offset),
      editItemID (c.itemID),
      isOfflineRender (c.isOfflineRender),
      resamplingQuality (c.resamplingQuality),
      audioFile (c.audioFile),
      speedFadeDescription (std::move (c.speedFadeDescription)),
      editTempoSequence (std::move (c.editTempoSequence)),
      warpMap (std::move (c.warpMap)),
      timeStretcherMode (utils::replaceElastiqueWithDirectModeIfNotRendering (c.timeStretchMode, isOfflineRender)),
      elastiqueProOptions (c.elastiqueProOptions),
      clipLevel (c.liveClipLevel),
      playhead (std::move (c.playhead)),
      channelsToUse (c.sourceChannelsToUse),
      destChannels (c.destChannelsToFill),
      pitchChangeSemitones (c.pitchChangeSemitones),
      readAhead (c.readAhead),
      syncTempo (c.syncTempo),
      syncPitch (c.syncPitch)
{
    fileTempoSequence = std::make_shared<tempo::Sequence> (std::move (c.sourceFileTempoMap));
    fileTempoPosition = std::make_shared<tempo::Sequence::Position> (*fileTempoSequence);

    if (c.chordPitchSequence)
    {
        chordPitchSequence = std::make_shared<tempo::Sequence> (*c.chordPitchSequence);
        chordPitchPosition = std::make_shared<tempo::Sequence::Position> (*c.chordPitchSequence);
    }

    // This won't work with invalid or non-existent files!
    jassert (! audioFile.isNull());

    auto removeRoundingError = [] (auto d) { return static_cast<float> (d.inBeats()); };
    hash_combine (stateHash, removeRoundingError (editPositionBeats.getStart()));
    hash_combine (stateHash, removeRoundingError (editPositionBeats.getEnd()));
    hash_combine (stateHash, removeRoundingError (loopSectionBeats.getStart()));
    hash_combine (stateHash, removeRoundingError (loopSectionBeats.getEnd()));
    hash_combine (stateHash, removeRoundingError (offsetBeats));
    hash_combine (stateHash, editItemID.getRawID());
    hash_combine (stateHash, channelsToUse.getNumChannels());
    hash_combine (stateHash, destChannels.getNumChannels());
    hash_combine (stateHash, audioFile.getHash());
    hash_combine (stateHash, resamplingQuality);
    hash_combine (stateHash, speedFadeDescription);

    if (warpMap)
        hash_combine (stateHash, *warpMap);

    hash_combine (stateHash, static_cast<int> (timeStretcherMode));
    hash_combine (stateHash, elastiqueProOptions.toString().hashCode());

    hash_combine (stateHash, fileTempoSequence->hash());
    hash_combine (stateHash, syncTempo);
    hash_combine (stateHash, syncPitch);

    if (chordPitchSequence)
        hash_combine (stateHash, chordPitchSequence->hash());

    hash_combine (stateHash, pitchChangeSemitones);
}

WaveNodeRealTime::WaveNodeRealTime (const AudioFile& af,
                                    TimeStretcher::Mode mode,
                                    TimeStretcher::ElastiqueProOptions options,
                                    BeatRange editTime,
                                    BeatDuration off,
                                    BeatRange loop,
                                    LiveClipLevel level,
                                    const ChannelConfiguration& channelSetToUse,
                                    const ChannelConfiguration& destChannelsToFill,
                                    ProcessState& ps,
                                    EditItemID itemIDToUse,
                                    bool isRendering,
                                    ResamplingQuality resamplingQualityToUse,
                                    SpeedFadeDescription speedDesc,
                                    std::optional<tempo::Sequence::Position> editTempoSeq,
                                    std::optional<WarpMap> warp,
                                    tempo::Sequence sourceFileTempoMap,
                                    SyncTempo syncTempo_,
                                    SyncPitch syncPitch_,
                                    std::optional<tempo::Sequence> chordPitchSequence_,
                                    float pitchChange,
                                    ReadAhead readAhead_,
                                    std::shared_ptr<AudioClipPlayhead> playheadToUse)
    : TracktionEngineNode (ps),
      editPositionBeats (editTime),
      loopSectionBeats (loop),
      offsetBeats (off),
      editItemID (itemIDToUse),
      isOfflineRender (isRendering),
      resamplingQuality (resamplingQualityToUse),
      audioFile (af),
      speedFadeDescription (std::move (speedDesc)),
      editTempoSequence (std::move (editTempoSeq)),
      warpMap (std::move (warp)),
      timeStretcherMode (utils::replaceElastiqueWithDirectModeIfNotRendering (mode, isRendering)),
      elastiqueProOptions (options),
      clipLevel (level),
      playhead (std::move (playheadToUse)),
      channelsToUse (channelSetToUse),
      destChannels (destChannelsToFill),
      pitchChangeSemitones (pitchChange),
      readAhead (readAhead_)
{
    syncTempo = syncTempo_;
    syncPitch = syncPitch_;

    fileTempoSequence = std::make_shared<tempo::Sequence> (std::move (sourceFileTempoMap));
    fileTempoPosition = std::make_shared<tempo::Sequence::Position> (*fileTempoSequence);

    if (chordPitchSequence_)
    {
        chordPitchSequence = std::make_shared<tempo::Sequence> (*chordPitchSequence_);
        chordPitchPosition = std::make_shared<tempo::Sequence::Position> (*chordPitchSequence);
    }

    // This won't work with invalid or non-existent files!
    jassert (! audioFile.isNull());

    auto removeRoundingError = [] (auto d) { return static_cast<float> (d.inBeats()); };
    hash_combine (stateHash, removeRoundingError (editPositionBeats.getStart()));
    hash_combine (stateHash, removeRoundingError (editPositionBeats.getEnd()));
    hash_combine (stateHash, removeRoundingError (loopSectionBeats.getStart()));
    hash_combine (stateHash, removeRoundingError (loopSectionBeats.getEnd()));
    hash_combine (stateHash, removeRoundingError (offsetBeats));
    hash_combine (stateHash, editItemID.getRawID());
    hash_combine (stateHash, channelsToUse.getNumChannels());
    hash_combine (stateHash, destChannels.getNumChannels());
    hash_combine (stateHash, audioFile.getHash());
    hash_combine (stateHash, resamplingQualityToUse);
    hash_combine (stateHash, speedFadeDescription);

    if (warpMap)
        hash_combine (stateHash, *warpMap);

    hash_combine (stateHash, static_cast<int> (timeStretcherMode));
    hash_combine (stateHash, elastiqueProOptions.toString().hashCode());

    hash_combine (stateHash, fileTempoSequence->hash());
    hash_combine (stateHash, syncTempo);
    hash_combine (stateHash, syncPitch);

    if (chordPitchSequence)
        hash_combine (stateHash, chordPitchSequence->hash());

    hash_combine (stateHash, pitchChangeSemitones);
}

//==============================================================================
void WaveNodeRealTime::setDynamicOffsetBeats (BeatDuration newOffset)
{
    if (juce::approximatelyEqual (dynamicOffsetBeats->inBeats(), newOffset.inBeats()))
        return;

    (*dynamicOffsetBeats) = newOffset;
    isFirstBlock = true;
}

//==============================================================================
tracktion::graph::NodeProperties WaveNodeRealTime::getNodeProperties()
{
    tracktion::graph::NodeProperties props;
    props.hasAudio = true;
    props.hasMidi = false;
    props.numberOfChannels = destChannels.getNumChannels();
    props.nodeID = (size_t) editItemID.getRawID();
    return props;
}

void WaveNodeRealTime::prepareToPlay (const tracktion::graph::PlaybackInitialisationInfo& info)
{
    outputSampleRate = info.sampleRate;
    outputBlockSize = info.blockSize;

    replaceStateIfPossible (info.nodeGraphToReplace);
    buildAudioReaderGraph();
    voicesBefore = {};
}

bool WaveNodeRealTime::isReadyToProcess()
{
    // Only check this whilst rendering or it will block whilst the proxies are being created
    if (! isOfflineRender)
        return true;

    // If the hash is 0 it means an empty file path which means a missing file so
    // this will never return a valid reader and we should just bail
    if (audioFile.isNull())
        return true;

    return buildAudioReaderGraph();
}

void WaveNodeRealTime::process (ProcessContext& pc)
{
    SCOPED_REALTIME_CHECK
    assert (outputSampleRate == getSampleRate());

    //TODO: Might get a performance boost by pre-setting the file position in prepareForNextBlock
    processSection (pc);
}

//==============================================================================
// Max Studio: where the clip is on the timeline, in seconds
TimeRange WaveNodeRealTime::getClipTime (const tempo::Sequence* tempo) const
{
    if (syncTempo != SyncTempo::yes && syncPitch != SyncPitch::yes)
        return editPositionTime;

    return tempo != nullptr ? TimeRange (tempo->toTime (editPositionBeats.getStart() + *dynamicOffsetBeats),
                                         tempo->toTime (editPositionBeats.getEnd() + *dynamicOffsetBeats))
                            : TimeRange();
}

// Max Studio (2026-12-26, sound-13): which place of the clip is needed next, and when. Called in every block by the node that holds the
// clips, also for the ones that do not sound; stopped: Play begins at the playhead
void WaveNodeRealTime::prepareNext (const LookAhead& a)
{
    if (preparedStretch == nullptr || editReader == nullptr || ! speedFadeDescription.isEmpty())
        return;

    const auto clip = getClipTime (a.tempo);

    if (clip.isEmpty())
        return;

    const bool cycle = a.looping && a.now < a.loopEnd;
    const bool sounding = a.playing && clip.getStart() <= a.now && a.now < clip.getEnd();
    std::optional<TimePosition> entry;
    double secondsAhead = lookAheadSeconds;

    if (! sounding && a.now < clip.getEnd() && (! cycle || clip.getStart() < a.loopEnd))
    {
        entry = std::max (a.now, clip.getStart());
        secondsAhead = (*entry - a.now).inSeconds();
    }

    // the next pass of the cycle (a clip that ends well before the end of the cycle is filled for it after its end)
    if (cycle && a.playing && clip.getEnd() > a.loopStart && clip.getStart() < a.loopEnd
        && ! (sounding && (a.loopEnd - clip.getEnd()).inSeconds() > 0.75))
    {
        const auto again = std::max (a.loopStart, clip.getStart());

        if (const auto ahead = ((a.loopEnd - a.now) + (again - a.loopStart)).inSeconds(); ahead < secondsAhead)
        {
            entry = again;
            secondsAhead = ahead;
        }
    }

    if (entry && secondsAhead < lookAheadSeconds)
    {
        const auto [position, speed] = editReader->getEntry (*entry, a.tempo, getPlaybackSpeedRatio());
        preparedStretch->prepare (position, speed, secondsAhead, sounding);
    }
    else if (sounding)
    {
        preparedStretch->prepare (0, 1.0, 1.0e9, true);        // (a loop inside the clip)
    }
}

bool WaveNodeRealTime::buildAudioReaderGraph()
{
    if (editReader)
        return true;

    // Try creating a MemoryMappedFileReader first for compressed formats
    auto fileCacheReader = createClipFileReader (audioFile);

    if (fileCacheReader == nullptr || fileCacheReader->getSampleRate() == 0.0)
        return false;

    // Max Studio (2026-12-26, sound-13): live, the stretcher is filled ahead; the second one (made only when a jump is coming) reads by itself
    const bool prepareAhead = timeStretcherMode != TimeStretcher::Mode::disabled && readAhead == ReadAhead::yes && ! isOfflineRender;
    PreparedStretchReader::MakeInput makeSecondInput;

    if (prepareAhead && ! audioFile.getInfo().needsCachedProxy && ! warpMap)
        makeSecondInput = [file = audioFile, dest = destChannels, source = channelsToUse, loop = loopSectionTime,
                           rate = outputSampleRate, quality = resamplingQuality]() -> std::unique_ptr<AudioReader>
        {
            auto secondFile = file.engine->getAudioFileManager().cache.createReader (file);

            if (secondFile == nullptr || secondFile->getSampleRate() == 0.0)
                return {};

            auto r = std::make_unique<AudioFileCacheReader> (std::move (secondFile), 0ms, dest, source);
            r->setLoopRange (loop);

            if (quality == ResamplingQuality::lagrange)
                return std::make_unique<LagrangeResamplerReader> (std::move (r), rate);

            return std::make_unique<HighQualityResamplerReader> (std::move (r), rate, quality);
        };

    // (left-1) two clips with the same number get the same samples into their stretchers from the same place on
    size_t soundHash = 0;

    if (prepareAhead)
    {
        hash_combine (soundHash, audioFile.getHash());
        hash_combine (soundHash, loopSectionTime.getStart().inSeconds());
        hash_combine (soundHash, loopSectionTime.getEnd().inSeconds());
        hash_combine (soundHash, outputSampleRate);
        hash_combine (soundHash, outputBlockSize);
        hash_combine (soundHash, resamplingQuality);
        hash_combine (soundHash, static_cast<int> (timeStretcherMode));
        hash_combine (soundHash, elastiqueProOptions.toString().hashCode());

        for (auto* channels : { &channelsToUse, &destChannels })
        {
            hash_combine (soundHash, (int) channels->size());

            for (const auto& c : *channels)
                hash_combine (soundHash, c.indexInDevice);
        }

        if (warpMap)
            hash_combine (soundHash, *warpMap);
    }

    auto audioFileCacheReader = std::make_unique<AudioFileCacheReader> (std::move (fileCacheReader), isOfflineRender ? 5s : 0ms,
                                                                        destChannels, channelsToUse);
    std::unique_ptr<AudioReader> loopReader;

    if (warpMap)
    {
        // If we're using a warp map, the looping as to be applied above the warp so the loop times don't get warped
        // This can have performance hits though
        std::unique_ptr<AudioReader> secondInput;      // Max Studio: for the stretcher that is filled ahead of the next marker

        if (! audioFile.getInfo().needsCachedProxy && warpMap->size() > 2 && ! WarpReaderWatch::oneStretcher)
            if (auto secondFile = audioFile.engine->getAudioFileManager().cache.createReader (audioFile); secondFile != nullptr && secondFile->getSampleRate() > 0.0)
                secondInput = std::make_unique<AudioFileCacheReader> (std::move (secondFile), isOfflineRender ? 5s : 0ms, destChannels, channelsToUse);

        loopReader = std::make_unique<WarpReader> (std::move (audioFileCacheReader), std::move (*warpMap), timeStretcherMode, elastiqueProOptions, std::move (secondInput));

        if (! loopSectionTime.isEmpty())
            loopReader = std::make_unique<LoopReader> (std::move (loopReader), loopSectionTime);
    }
    else
    {
        audioFileCacheReader->setLoopRange (loopSectionTime);
        loopReader = std::move (audioFileCacheReader);
    }

    const bool timestretchDisabled = timeStretcherMode == TimeStretcher::Mode::disabled;
    std::unique_ptr<ResamplerReader> resamplerAudioReader;

    if (resamplingQuality == ResamplingQuality::lagrange)
        resamplerAudioReader    = std::make_unique<LagrangeResamplerReader> (std::move (loopReader), outputSampleRate);
    else
        resamplerAudioReader    = std::make_unique<HighQualityResamplerReader> (std::move (loopReader), outputSampleRate, resamplingQuality);

    std::unique_ptr<TimeStretchReaderBase> timeStretchReader;

    // Max Studio (2026-12-26): with a stretcher the clip's gain comes after it: before it, the sound it was filled with kept the gain of
    // the time it was filled at (and the clip's beginning came out at 0 dB, live and in the render)
    if (timestretchDisabled)
        resamplerReader = resamplerAudioReader.get();
    else
        lastGains = std::make_shared<std::array<float, 2>> (std::array<float, 2> { -1.0f, -1.0f });

    if (! timestretchDisabled)
    {
        if (prepareAhead)
        {
            auto prepared = std::make_unique<PreparedStretchReader> (std::move (resamplerAudioReader), std::move (makeSecondInput), soundHash,
                                                                     timeStretcherMode, elastiqueProOptions, outputBlockSize,
                                                                     syncPitch == SyncPitch::yes ? 0.0 : (double) pitchChangeSemitones,
                                                                     voicesBefore, newGraphNumber);
            preparedStretch = prepared.get();
            timeStretchReader = std::move (prepared);
        }
        else if (readAhead == ReadAhead::no)
        {
            timeStretchReader = std::make_unique<TimeStretchReader> (std::move (resamplerAudioReader), timeStretcherMode, elastiqueProOptions);
        }
        else
        {
            timeStretchReader = std::make_unique<ReadAheadTimeStretchReader> (std::move (resamplerAudioReader), timeStretcherMode, elastiqueProOptions, outputBlockSize);
        }
    }

    auto timeStretcher = timeStretchReader.get();
    std::unique_ptr<TimeRangeReader> timeRangeReader;
    std::unique_ptr<EditReader> basicEditReader;

    if (syncPitch == SyncPitch::yes)
    {
        assert (fileTempoSequence);
        auto pitchAdjuster = std::make_unique<PitchAdjustReader> (std::move (timeStretchReader), timeStretchReader.get(), *fileTempoSequence);
        pitchAdjustReader  = pitchAdjuster.get();
        timeRangeReader    = std::make_unique<TimeRangeReader> (std::move (pitchAdjuster), timeStretcher);
    }
    else
    {
        if (timestretchDisabled)
        {
            timeRangeReader    = std::make_unique<TimeRangeReader> (std::move (resamplerAudioReader));
        }
        else
        {
            if (pitchChangeSemitones != 0.0f)
            {
                auto pitchAdjuster = std::make_unique<PitchAdjustReader> (std::move (timeStretchReader), timeStretchReader.get(), pitchChangeSemitones);
                pitchAdjustReader  = pitchAdjuster.get();
                timeRangeReader    = std::make_unique<TimeRangeReader> (std::move (pitchAdjuster), timeStretcher);
            }
            else
            {
                timeRangeReader    = std::make_unique<TimeRangeReader> (std::move (timeStretchReader), timeStretcher);
            }
        }
    }

    if (syncTempo == SyncTempo::yes || syncPitch == SyncPitch::yes)
    {
        assert (fileTempoSequence);
        auto beatRangeReader    = std::make_unique<BeatRangeReader> (std::move (timeRangeReader),
                                                                     loopSectionBeats, offsetBeats, dynamicOffsetBeats, *fileTempoPosition);
        auto editToClipBeatReader    = std::make_unique<EditToClipBeatReader> (std::move (beatRangeReader), editPositionBeats, dynamicOffsetBeats);
        basicEditReader = std::make_unique<EditReader> (std::move (editToClipBeatReader), nullptr);
    }
    else
    {
        auto editToClipTimeReader = std::make_unique<EditToClipTimeReader> (std::move (timeRangeReader), editPositionTime, offsetTime, speedRatio);
        basicEditReader = std::make_unique<EditReader> (nullptr, std::move (editToClipTimeReader));
    }

    editReader = std::make_shared<SpeedFadeEditReader> (std::move (basicEditReader), speedFadeDescription, editTempoSequence);

    // Max Studio (2026-12-24, 2026-12-26 sound-13): a clip that sounds at the playhead or in the two seconds after it is filled here and now (its
    // stretcher has to be ready when Play comes), the others on the filler's threads - for the place where the playhead will meet them
    if (preparedStretch != nullptr)
    {
        const auto now = TimePosition::fromSamples (getPlayHead().getPosition(), outputSampleRate);
        const auto* tempo = getProcessState().getTempoSequence();
        const auto clip = getClipTime (tempo);
        const bool isAhead = now < clip.getEnd();
        const auto [position, speed] = editReader->getEntry (isAhead ? std::max (now, clip.getStart()) : clip.getStart(), tempo, 1.0);

        // (left-1) while it plays nothing is filled here: the playhead is somewhere else by the time the new graph takes over
        if (WarpReaderWatch::fillAtOnce || (isAhead && clip.getStart() < now + 2s && ! getPlayHead().isPlaying()))
            preparedStretch->fillNow (position, speed);
        else if (isAhead && clip.getStart() <= now)
            {}      // (it sounds: PreparedStretchReader::setPosition)
        else
            preparedStretch->fillLater (position, speed, isAhead ? (clip.getStart() - now).inSeconds() : 1.0e6);
    }

    if (! channelState)
    {
        channelState = std::make_shared<std::vector<float>>();
        const int numChannelsToUse = std::max (channelsToUse.getNumChannels(), (int) (editReader->getNumChannels()));

        for (int i = numChannelsToUse; --i >= 0;)
            channelState->emplace_back (0.0f);
    }

    // If we've just created a new reader, this will be the first
    // block with it in so we need to fade the block in (unless we're rendering)
    isFirstBlock = ! isOfflineRender;

    return true;
}

void WaveNodeRealTime::replaceStateIfPossible (NodeGraph* nodeGraphToReplace)
{
    if (nodeGraphToReplace == nullptr)
        return;

    if (stateHash == 0)
        return;

    assert (getNodeProperties().nodeID == (size_t) editItemID.getRawID());

    if (! isOfflineRender)
        newGraphNumber = PreparedStretchReader::getNumberOfGraphAfter (nodeGraphToReplace);

    if (auto oldWaveNode = findNodeWithID<WaveNodeRealTime> (*nodeGraphToReplace, (size_t) editItemID.getRawID()))
    {
        replaceStateIfPossible (*oldWaveNode);

        // Max Studio (2026-12-26, app10-1): changed, and what sounds there may be another clip of the old graph (Undo of a cut, a trim over it)
        if (oldWaveNode->stateHash != stateHash && ! isOfflineRender)
            for (auto& n : nodeGraphToReplace->sortedNodes)
                if (auto other = dynamic_cast<WaveNodeRealTime*> (n.node))
                    if (other != this && other != oldWaveNode && other->preparedStretch != nullptr && other->audioFile.getHash() == audioFile.getHash()
                         && std::abs (other->speedRatio - speedRatio) < 1.0e-9
                         && (std::abs (((other->editPositionTime.getStart() - other->offsetTime) - (editPositionTime.getStart() - offsetTime)).inSeconds()) < 1.0e-4
                              && std::abs (((other->editPositionBeats.getStart() - other->offsetBeats) - (editPositionBeats.getStart() - offsetBeats)).inBeats()) < 1.0e-6))
                        voicesBefore.push_back (other->preparedStretch->getVoices());

        return;
    }

    // Max Studio (2026-12-26): it was a plain clip until now: the first block goes on from its last sample
    if (auto plainNode = findNodeWithID<WaveNode> (*nodeGraphToReplace, (size_t) editItemID.getRawID()))
    {
        if (auto last = plainNode->getLastSamples(); ! last.empty())
        {
            last.resize ((size_t) std::max ({ (int) last.size(), channelsToUse.getNumChannels(), destChannels.getNumChannels() }));
            channelState = std::make_shared<std::vector<float>> (std::move (last));
        }

        return;
    }

    // Max Studio: a clip that is new to the graph but plays what an old clip was playing there (the right half of a
    // clip cut while it plays: the same file, mapped to the same times, and the old clip covered this clip's start).
    // Its first block fades in from the old clip's last output sample instead of from zero - from zero was a click /
    // tiny drop at every cut during play.
    if (! isOfflineRender)
    {
        auto sameMapping = [this] (const WaveNodeRealTime& o)
        {
            if (std::abs (o.speedRatio - speedRatio) > 1.0e-9) return false;
            const bool byTime = o.editPositionTime.getStart() <= editPositionTime.getStart() && editPositionTime.getStart() < o.editPositionTime.getEnd()
                                 && std::abs (((o.editPositionTime.getStart() - o.offsetTime) - (editPositionTime.getStart() - offsetTime)).inSeconds()) < 1.0e-4;
            const bool byBeats = o.editPositionBeats.getStart() <= editPositionBeats.getStart() && editPositionBeats.getStart() < o.editPositionBeats.getEnd()
                                 && std::abs (((o.editPositionBeats.getStart() - o.offsetBeats) - (editPositionBeats.getStart() - offsetBeats)).inBeats()) < 1.0e-6;
            return byTime || byBeats;
        };
        for (auto& n : nodeGraphToReplace->sortedNodes)
            if (auto other = dynamic_cast<WaveNodeRealTime*> (n.node))
                if (other != this && other->channelState != nullptr && other->audioFile.getHash() == audioFile.getHash() && sameMapping (*other))
                {
                    if (channelState == nullptr)
                        channelState = std::make_shared<std::vector<float>> (*other->channelState);   // a copy: both nodes keep their own

                    if (other->preparedStretch != nullptr)      // (left-1)
                        voicesBefore.push_back (other->preparedStretch->getVoices());
                }
    }
}

void WaveNodeRealTime::replaceStateIfPossible (WaveNodeRealTime& other)
{
    if (other.editItemID != editItemID)
        return;

    // This will be used to fade out the last block if the state hash is different
    channelState = other.channelState;

    if (other.stateHash != stateHash)
    {
        if (other.preparedStretch != nullptr && ! isOfflineRender)      // (left-1)
            voicesBefore = { other.preparedStretch->getVoices() };

        return;
    }

    if (other.preparedStretch != nullptr)
        other.preparedStretch->getVoices()->keptIn = newGraphNumber;

    fileTempoSequence = other.fileTempoSequence;
    fileTempoPosition = other.fileTempoPosition;
    resamplerReader = other.resamplerReader;
    editReader = other.editReader;
    pitchAdjustReader = other.pitchAdjustReader;
    preparedStretch = other.preparedStretch;
    lastGains = other.lastGains;
    dynamicOffsetBeats = other.dynamicOffsetBeats;
}

void WaveNodeRealTime::processSection (ProcessContext& pc)
{
    const auto sectionEditBeats = getEditBeatRange();
    const auto sectionEditTime = getEditTimeRange();

    // Check that the number of channels requested matches the destination buffer num channels
    assert (destChannels.getNumChannels() == (int) pc.buffers.audio.getNumChannels());

    if (editReader == nullptr)
        return;

    if (editReader->isTimeBased()
        && (sectionEditTime.getEnd() <= editPositionTime.getStart()
            || sectionEditTime.getStart() >= editPositionTime.getEnd()))
        return;

    if (editReader->isBeatBased()
        && (sectionEditBeats.getEnd() <= (editPositionBeats.getStart() + *dynamicOffsetBeats)
            || sectionEditBeats.getStart() >= (editPositionBeats.getEnd() + *dynamicOffsetBeats)))
      return;

    const bool sectionContainsStartOfClip = [&]
    {
        if (editReader->isTimeBased()
            && sectionEditTime.contains (editPositionTime.getStart()))
           return true;

        if (editReader->isBeatBased()
            && (sectionEditBeats.contains (editPositionBeats.getStart() + *dynamicOffsetBeats)))
           return true;

        return false;
    }();

    if (playhead != nullptr)
    {
        if (editReader->isTimeBased())
        {
            auto fileTime = (sectionEditTime.getStart() - toDuration (editPositionTime.getStart()) + offsetTime) * speedRatio;

            if (! loopSectionTime.isEmpty() && fileTime >= loopSectionTime.getStart())
            {
                const auto loopLen = loopSectionTime.getLength().inSeconds();
                const auto pastStart = (fileTime - loopSectionTime.getStart()).inSeconds();
                fileTime = loopSectionTime.getStart() + TimeDuration::fromSeconds (std::fmod (pastStart, loopLen));
            }

            playhead->setPosition (fileTime);
        }
        else if (fileTempoSequence != nullptr)
        {
            const auto offsetIntoClip = sectionEditBeats.getStart() - editPositionBeats.getStart() - *dynamicOffsetBeats;
            auto sourceBeats = BeatPosition::fromBeats (offsetIntoClip.inBeats() + offsetBeats.inBeats());

            if (! loopSectionBeats.isEmpty() && sourceBeats >= loopSectionBeats.getStart())
            {
                const auto loopLen = loopSectionBeats.getLength().inBeats();
                const auto pastStart = (sourceBeats - loopSectionBeats.getStart()).inBeats();
                sourceBeats = loopSectionBeats.getStart() + BeatDuration::fromBeats (std::fmod (pastStart, loopLen));
            }

            playhead->setPosition (fileTempoSequence->toTime (sourceBeats));
        }
    }

    auto destBuffer = pc.buffers.audio;
    const auto numFrames = destBuffer.getNumFrames();
    const auto numChannels = destBuffer.getNumChannels();

    // Calculate gains
    float gains[2];

    // For stereo, use the pan, otherwise ignore it
    if (numChannels == 2)
        clipLevel.getLeftAndRightGains (gains[0], gains[1]);
    else
        gains[0] = gains[1] = clipLevel.getGainIncludingMute();

    if (getPlayHead().isUserDragging())
    {
        gains[0] *= 0.4f;
        gains[1] *= 0.4f;
    }

    if (resamplerReader != nullptr)
        resamplerReader->setGains (gains[0], gains[1]);

    if (pitchAdjustReader != nullptr)
        pitchAdjustReader->setKey (getKeyToSyncTo (sectionEditTime.getStart()));

    // Read through the audio stack
    const auto isContiguous = getPlayHeadState().isContiguousWithPreviousBlock();
    uint32_t lastSampleFadeLength = (isFirstBlock && ! sectionContainsStartOfClip) ? std::min (numFrames, 10u) : 0;
    isFirstBlock = false;

    const bool readOk = editReader->read (sectionEditBeats, sectionEditTime, pc.buffers.audio, isContiguous, getPlaybackSpeedRatio());

    // Max Studio (2026-12-26): the gain after the stretcher; one that is moved goes over in this block
    if (resamplerReader == nullptr && lastGains != nullptr)
    {
        for (choc::buffer::ChannelCount channel = 0; channel < numChannels; ++channel)
        {
            const auto dest = pc.buffers.audio.getIterator (channel).sample;
            const auto gain = gains[channel & 1];
            const auto from = isContiguous && ! sectionContainsStartOfClip && (*lastGains)[channel & 1] >= 0.0f ? (*lastGains)[channel & 1] : gain;

            if (from != gain)
            {
                const auto step = (gain - from) / (float) numFrames;

                for (choc::buffer::FrameCount i = 0; i < numFrames; ++i)
                    dest[i] *= from + step * (float) (i + 1);
            }
            else if (gain != 1.0f)
            {
                juce::FloatVectorOperations::multiply (dest, gain, (int) numFrames);
            }
        }

        *lastGains = { gains[0], gains[1] };
    }

    if (readOk)
    {
        if (! isContiguous && (! getPlayHeadState().isFirstBlockOfLoop()) && (! sectionContainsStartOfClip))
            lastSampleFadeLength = std::min (numFrames, 40u);
    }
    else
    {
        lastSampleFadeLength = std::min (numFrames, 40u);
        isFirstBlock = true; // Fade in the next block to avoid clicks
    }

    // Crossfade if a fade needs to be applied
    jassert (numChannels <= (choc::buffer::ChannelCount) channelState->size()); // this should always have been made big enough

    for (choc::buffer::ChannelCount channel = 0; channel < numChannels; ++channel)
    {
        if (channel < (choc::buffer::ChannelCount) channelState->size())
        {
            const auto dest = pc.buffers.audio.getIterator (channel).sample;

            auto& lastSample = (*channelState)[(size_t) channel];

            if (lastSampleFadeLength > 0)
            {
                for (uint32_t i = 0; i < lastSampleFadeLength; ++i)
                {
                    auto alpha = static_cast<float> (i) / static_cast<float> (lastSampleFadeLength);
                    dest[i] = alpha * dest[i] + lastSample * (1.0f - alpha);
                }
            }

            lastSample = dest[numFrames - 1];
        }
        else
        {
            destBuffer.getChannel (channel).clear();
        }
    }
}

tempo::Key WaveNodeRealTime::getKeyToSyncTo (TimePosition editPosition) const
{
    if (chordPitchPosition)
    {
        chordPitchPosition->set (editPosition);
        return chordPitchPosition->getKey();
    }

    return getKey();
}

} // namespace tracktion::inline engine

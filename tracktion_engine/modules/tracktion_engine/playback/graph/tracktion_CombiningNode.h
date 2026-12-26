/*
    ,--.                     ,--.     ,--.  ,--.
  ,-'  '-.,--.--.,--,--.,---.|  |,-.,-'  '-.`--' ,---. ,--,--,      Copyright 2024
  '-.  .-'|  .--' ,-.  | .--'|     /'-.  .-',--.| .-. ||      \   Tracktion Software
    |  |  |  |  \ '-'  \ `--.|  \  \  |  |  |  |' '-' '|  ||  |       Corporation
    `---' `--'   `--`--'`---'`--'`--' `---' `--' `---' `--''--'    www.tracktion.com

    Tracktion Engine uses a GPL/commercial licence - see LICENCE.md for details.
*/

namespace tracktion::inline engine {

/** [Max Studio] (2026-12-26, app-1-1) The pan law of a mono clip on a track that is played as stereo because it also has stereo (or MIDI)
    clips: its fader is a balance, so the mono clip gets the difference to the law here and sounds as it does on a mono track.
*/
struct MonoClipLaw
{
    /** Is this a clip that the fader takes for mono (as VolumeAndPanPlugin::refreshSourceChannels does)? */
    static bool isMono (Clip&);

    /** The law for the mono clips among these, nullptr if none is needed. */
    static std::unique_ptr<MonoClipLaw> create (AudioTrack&);

    /** Called once per block, before add(). */
    void nextBlock();

    /** Adds a clip's block to the output: one channel goes to all the output's channels. */
    static void add (choc::buffer::ChannelArrayView<float> dest, choc::buffer::ChannelArrayView<float> source, const MonoClipLaw*);

private:
    std::vector<juce::ReferenceCountedObjectPtr<VolumeAndPanPlugin>> faders;
    float from[2] { 1.0f, 1.0f }, to[2] { 1.0f, 1.0f };
    bool started = false;
};

/** [Max Studio] (app-1-1) Gives a mono node two channels (with the law, if there is one). */
class MonoToStereoNode final : public tracktion::graph::Node
{
public:
    MonoToStereoNode (std::unique_ptr<Node> inputNode, std::unique_ptr<MonoClipLaw> lawToUse)
        : input (std::move (inputNode)), law (std::move (lawToUse))
    {
        setOptimisations ({ tracktion::graph::ClearBuffers::yes, tracktion::graph::AllocateAudioBuffer::yes });
    }

    tracktion::graph::NodeProperties getNodeProperties() override
    {
        auto props = input->getNodeProperties();
        props.numberOfChannels = std::max (2, props.numberOfChannels);

        if (props.nodeID != 0)
            hash_combine (props.nodeID, size_t (0x6d6f6e6f32));

        return props;
    }

    std::vector<Node*> getDirectInputNodes() override                       { return { input.get() }; }
    bool isReadyToProcess() override                                        { return input->hasProcessed(); }
    void prepareToPlay (const tracktion::graph::PlaybackInitialisationInfo&) override {}

    void process (ProcessContext& pc) override
    {
        auto source = input->getProcessedOutput();
        pc.buffers.midi.copyFrom (source.midi);

        if (law != nullptr)
            law->nextBlock();

        MonoClipLaw::add (pc.buffers.audio, source.audio, law.get());
    }

private:
    std::unique_ptr<Node> input;
    std::unique_ptr<MonoClipLaw> law;
};

//==============================================================================
/** An Node that mixes a sequence of clips of other nodes.

    This node takes a set of input Nodes with associated start + end times,
    and mixes together their output.

    It initialises and releases its inputs as required according to its current
    play position.
*/
class CombiningNode final : public tracktion::graph::Node,
                            public TracktionEngineNode
{
public:
    CombiningNode (EditItemID, ProcessState&);
    ~CombiningNode() override;

    //==============================================================================
    /** Adds an input node to be played at a given time range.

        The offset is relative to the combining node's zero-time, so the input node's
        time of 0 is equal to its (start + offset) relative to the combiner node's start.

        Any nodes passed-in will be deleted by this node when required.
    */
    void addInput (std::unique_ptr<Node>, TimeRange);

    /** Adds an input node to be played at a given beat range.

        The offset is relative to the combining node's zero-time, so the input node's
        time of 0 is equal to its (start + offset) relative to the combiner node's start.

        Any nodes passed-in will be deleted by this node when required.
    */
    void addInput (std::unique_ptr<Node>, BeatRange);

    /** [Max Studio] (app-1-1) Adds a clip that the track's fader would take for mono: it gets the law that was set. */
    void addMonoInput (std::unique_ptr<Node>, TimeRange);
    void setMonoClipLaw (std::unique_ptr<MonoClipLaw>);

    /** Returns the number of inputs added. */
    int getNumInputs() const;

    /** Returns the inputs that have been added.
        N.B. This is a bit of a temporary hack to ensure WaveNodes can access previous
        Nodes that have been added via a CombinngNode. This will be cleaned up in the future.
    */
    std::vector<Node*> getInternalNodes() override;

    //==============================================================================
    std::vector<Node*> getDirectInputNodes() override;
    tracktion::graph::NodeProperties getNodeProperties() override;
    void prepareToPlay (const tracktion::graph::PlaybackInitialisationInfo&) override;
    bool isReadyToProcess() override;
    void prefetchBlock (juce::Range<int64_t> /*referenceSampleRange*/) override;
    void process (ProcessContext&) override;

    size_t getAllocatedBytes() const override;

private:
    const EditItemID itemID;

    struct TimedNode;
    juce::OwnedArray<TimedNode> inputs;
    juce::OwnedArray<juce::Array<TimedNode*>> groups;
    std::atomic<bool> isReadyToProcessBlock { false };
    choc::buffer::ChannelArrayBuffer<float> tempAudioBuffer;
    MidiMessageArray noteOffEventsToSend;

    tracktion::graph::NodeProperties nodeProperties;

    void prefetchGroup (juce::Range<int64_t>, TimeRange, BeatRange);
    void queueNoteOffsForClipsNoLongerPresent (const CombiningNode&);

    // [Max Studio] (2026-12-26, app-1-1)
    std::unique_ptr<MonoClipLaw> monoClipLaw;
    TimedNode* lastAdded = nullptr;     // (only while the graph is built)

    // [Max Studio] (sound-13)
    bool anyStretchedClips = false;
    int stoppedBlocks = 0;
    int64_t stoppedPosition = -1;
    void prepareNextClips();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CombiningNode)
};

} // namespace tracktion::inline engine

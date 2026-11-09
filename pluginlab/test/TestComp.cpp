// A small test effect for Max Plugin Lab's end-to-end test: a feed-forward compressor with a mode switch
// (Clean / Warm: tanh drive), a mix control and three presets. Not shipped.
#include <JuceHeader.h>

class TestComp : public juce::AudioProcessor
{
public:
    TestComp() : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo()))
    {
        addParameter (thresh = new juce::AudioParameterFloat ({ "thresh", 1 }, "Threshold", -40.0f, 0.0f, 0.0f));
        addParameter (ratio = new juce::AudioParameterFloat ({ "ratio", 1 }, "Ratio", 1.0f, 10.0f, 4.0f));
        addParameter (attack = new juce::AudioParameterFloat ({ "attack", 1 }, "Attack", 0.1f, 50.0f, 5.0f));
        addParameter (release = new juce::AudioParameterFloat ({ "release", 1 }, "Release", 10.0f, 500.0f, 100.0f));
        addParameter (mode = new juce::AudioParameterChoice ({ "mode", 1 }, "Mode", { "Clean", "Warm", "Hot" }, 0));
        addParameter (mix = new juce::AudioParameterFloat ({ "mix", 1 }, "Mix", 0.0f, 100.0f, 50.0f));
    }
    const juce::String getName() const override { return "Max Lab Test Comp"; }
    void prepareToPlay (double sr, int) override { rate = sr; env = 0; }
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        const float a = std::exp (-1.0f / (0.001f * attack->get() * (float) rate)), r = std::exp (-1.0f / (0.001f * release->get() * (float) rate));
        const float wet = mix->get() / 100.0f, drive = 1.0f + 2.0f * (float) mode->getIndex();
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            float lvl = 0;
            for (int c = 0; c < b.getNumChannels(); ++c) lvl = juce::jmax (lvl, std::abs (b.getSample (c, i)));
            env = lvl > env ? a * env + (1 - a) * lvl : r * env + (1 - r) * lvl;
            const float db = juce::Decibels::gainToDecibels (env, -120.0f), over = db - thresh->get();
            const float gain = over > 0 ? juce::Decibels::decibelsToGain (-over * (1.0f - 1.0f / ratio->get())) : 1.0f;
            for (int c = 0; c < b.getNumChannels(); ++c)
            {
                const float x = b.getSample (c, i), y = mode->getIndex() == 0 ? x * gain : std::tanh (drive * x * gain) / drive;
                b.setSample (c, i, x * (1 - wet) + y * wet);
            }
        }
    }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new juce::GenericAudioProcessorEditor (*this); }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 3; }
    int getCurrentProgram() override { return program; }
    void setCurrentProgram (int p) override
    {
        program = p;
        const float v[3][6] = { { -10, 2, 10, 200, 0, 100 }, { -20, 4, 3, 80, 1, 100 }, { -30, 10, 0.5f, 50, 2, 60 } };
        if (! juce::isPositiveAndBelow (p, 3)) return;
        *thresh = v[p][0]; *ratio = v[p][1]; *attack = v[p][2]; *release = v[p][3]; *mode = (int) v[p][4]; *mix = v[p][5];
    }
    const juce::String getProgramName (int p) override { return juce::StringArray { "Gentle Bus", "Vocal Glue", "Smash" }[p]; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& m) override
    {
        juce::MemoryOutputStream o (m, false);
        for (auto* p : getParameters()) o.writeFloat (p->getValue());
    }
    void setStateInformation (const void* d, int n) override
    {
        juce::MemoryInputStream in (d, (size_t) n, false);
        for (auto* p : getParameters()) if (! in.isExhausted()) p->setValueNotifyingHost (in.readFloat());
    }
private:
    juce::AudioParameterFloat *thresh, *ratio, *attack, *release, *mix;
    juce::AudioParameterChoice* mode;
    double rate = 48000; float env = 0; int program = 0;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TestComp(); }

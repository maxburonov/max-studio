#pragma once
#include "Common.h"

// An audio device that only counts time, for the checks on the server (no sound card there: without a device the playhead does not
// move and nothing plays). Never made on the Mac.
#if JUCE_LINUX
struct TestDevice : public AudioIODevice, private Thread
{
    TestDevice() : AudioIODevice ("Test clock", "Test clock"), Thread ("test clock") {}
    ~TestDevice() override { close(); }
    StringArray getOutputChannelNames() override { return { "L", "R" }; }
    StringArray getInputChannelNames() override { return {}; }
    Array<double> getAvailableSampleRates() override { return { 44100.0 }; }
    Array<int> getAvailableBufferSizes() override { return { 512 }; }
    int getDefaultBufferSize() override { return 512; }
    String open (const BigInteger&, const BigInteger&, double, int) override { opened = true; return {}; }
    void close() override { stop(); opened = false; }
    bool isOpen() override { return opened; }
    void start (AudioIODeviceCallback* c) override { stop(); if (c == nullptr) return; c->audioDeviceAboutToStart (this); callback = c; startThread(); }
    void stop() override { stopThread (2000); if (auto* c = std::exchange (callback, nullptr)) c->audioDeviceStopped(); }
    bool isPlaying() override { return callback != nullptr; }
    String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return 512; }
    double getCurrentSampleRate() override { return 44100.0; }
    int getCurrentBitDepth() override { return 24; }
    BigInteger getActiveOutputChannels() const override { return BigInteger (3); }
    BigInteger getActiveInputChannels() const override { return {}; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }

private:
    bool opened = false;
    AudioIODeviceCallback* callback = nullptr;
    void run() override
    {
        AudioBuffer<float> b (2, 512);
        double next = Time::getMillisecondCounterHiRes();
        while (! threadShouldExit())
        {
            b.clear();
            callback->audioDeviceIOCallbackWithContext (nullptr, 0, b.getArrayOfWritePointers(), 2, 512, {});
            next += 512.0 * 1000.0 / 44100.0;
            const auto left = next - Time::getMillisecondCounterHiRes();
            if (left > 1.0) wait (roundToInt (left)); else if (left < -200.0) next = Time::getMillisecondCounterHiRes();
        }
    }
};
struct TestDeviceType : public AudioIODeviceType
{
    TestDeviceType() : AudioIODeviceType ("Test clock") {}
    void scanForDevices() override {}
    StringArray getDeviceNames (bool input) const override { return input ? StringArray() : StringArray ("Test clock"); }
    int getDefaultDeviceIndex (bool) const override { return 0; }
    int getIndexOfDevice (AudioIODevice* d, bool) const override { return d != nullptr ? 0 : -1; }
    bool hasSeparateInputsAndOutputs() const override { return false; }
    AudioIODevice* createDevice (const String& out, const String&) override { return out.isEmpty() ? nullptr : new TestDevice(); }
};
inline void useTestDevice (te::Engine& e)
{
    auto& dm = e.getDeviceManager().deviceManager;
    dm.addAudioDeviceType (std::make_unique<TestDeviceType>());
    dm.setCurrentAudioDeviceType ("Test clock", true);
    AudioDeviceManager::AudioDeviceSetup s; dm.getAudioDeviceSetup (s);
    s.outputDeviceName = "Test clock"; s.inputDeviceName = {}; s.sampleRate = 44100.0; s.bufferSize = 512; s.useDefaultOutputChannels = true;
    std::cout << "TEST CLOCK " << dm.setAudioDeviceSetup (s, true) << std::endl;
}
#endif

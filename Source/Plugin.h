#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <atomic>

// Step 1: four samples play together on the keys. Per sample: which file, and its LEVEL. Nothing else yet.
namespace ss
{
constexpr int numSlots = 4;
constexpr int maxFiles = 999;      // Flow turns one file at a time only while a parameter has fewer than 1000 steps
constexpr int numBuiltIn = 4;
constexpr int numPeaks = 90;
constexpr int rootNote = 60;       // the key that plays a sample at its own pitch
extern const char* const builtInNames[numBuiltIn];

struct Sample : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<Sample>;
    juce::AudioBuffer<float> audio;     // always two channels
    int length = 0;
    double rate = 48000.0;
    std::array<float, numPeaks> peaks {};
};

struct Source   // one entry of the list: a built-in sound or a file of the folder
{
    int builtIn = -1;
    juce::File file;
    juce::String name() const { return builtIn >= 0 ? juce::String (builtInNames[builtIn]) : file.getFileNameWithoutExtension(); }
    bool operator== (const Source& o) const { return builtIn == o.builtIn && file == o.file; }
};
}

class SampleSynth : public juce::AudioProcessor, private juce::Timer, private juce::Thread
{
public:
    SampleSynth();
    ~SampleSynth() override;

    // ---- for the window ----
    juce::AudioParameterFloat* level[ss::numSlots] {};
    juce::RangedAudioParameter* sound[ss::numSlots] {};
    juce::String slotName (int slot) const;
    bool slotMissing (int slot) const;                       // the file of a project is not on this computer
    std::array<float, ss::numPeaks> slotPeaks (int slot) const;
    void stepSound (int slot, int delta);
    juce::File getFolder() const;
    void setFolder (const juce::File&);
    void rescan();
    int numSources() const;
    std::atomic<int> uiVersion { 0 };                        // goes up when a sound or the list changes
    juce::String soundText (int slot, int index) const;
    bool isBusy() const { return pending.load() > 0 || scanning.load(); }
    void pump() { timerCallback(); }                         // tests

    // ---- AudioProcessor ----
    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Sample Synth"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Init"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

private:
    struct Play { ss::Sample::Ptr sample; double pos = 0; float fade = 0, fadeStep = 0; };
    struct Voice
    {
        int note = -1; bool on = false, down = false, held = false; float gain = 0, env = 0, step = 0; bool releasing = false; juce::uint32 age = 0;
        Play now[ss::numSlots], old[ss::numSlots];
    };
    static constexpr int numVoices = 24, maxKeys = 12;

    void timerCallback() override;
    void run() override;
    ss::Sample::Ptr load (const ss::Source&);
    void setSample (int slot, const ss::Source&, ss::Sample::Ptr);
    void loadLater (int slot, const ss::Source&);
    int indexOf (const ss::Source&) const;
    void noteOn (int note, float velocity);
    void noteOff (int note);
    void release (Voice&, double seconds);
    void handleMidi (const juce::MidiMessage&);
    void render (juce::AudioBuffer<float>&, int start, int count);
    void mixPlay (Play&, float* l, float* r, int count, double ratio, const float* gains, const Voice&, float env0);
    std::unique_ptr<juce::PropertiesFile> openSettings() const;

    juce::AudioFormatManager formats;
    mutable juce::CriticalSection lock;                      // list, sources, folder, requests (never taken by the audio thread)
    std::vector<ss::Source> list;
    juce::File folder;
    ss::Source source[ss::numSlots];
    bool missing[ss::numSlots] {};
    std::atomic<int> applied[ss::numSlots];                  // the parameter value that `source` stands for
    bool needSync = true, scanWanted = false, listReady = false;
    struct Request { bool wanted = false; ss::Source src; } request[ss::numSlots];
    std::atomic<int> pending { 0 };
    std::atomic<bool> scanning { false };

    ss::Sample::Ptr shown[ss::numSlots];
    juce::ReferenceCountedArray<ss::Sample> pool;            // keeps every sample alive until no voice uses it; emptied by the timer
    juce::SpinLock swapLock;
    ss::Sample::Ptr next[ss::numSlots];
    bool hasNext[ss::numSlots] {};
    ss::Sample::Ptr current[ss::numSlots];                   // audio thread

    Voice voices[numVoices];
    juce::SmoothedValue<float> gain[ss::numSlots];
    juce::AudioBuffer<float> gainBuf;
    bool pedal = false;
    juce::uint32 ageCounter = 0;
    double sr = 48000.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleSynth)
};

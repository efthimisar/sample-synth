#pragma once
#include "Plugin.h"

class SampleSynthEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SampleSynthEditor (SampleSynth&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    static constexpr int W = 1320, H = 640;
private:
    enum Part { none, prev, next, name, wave, bar, folder };
    struct Hit { Part part = none; int slot = -1; bool operator!= (const Hit& o) const { return part != o.part || slot != o.slot; } };
    Hit hitAt (juce::Point<float>) const;                   // in design units
    juce::Point<float> toDesign (const juce::MouseEvent&) const;
    void timerCallback() override;
    void setLevel (int slot, float v);
    SampleSynth& synth;
    juce::Typeface::Ptr face;
    std::array<float, ss::numPeaks> peaks[ss::numSlots];
    float shownLevel[ss::numSlots] {};
    int version = -1;
    Hit hover, drag;
    float dragStart = 0, wheel = 0;
    std::unique_ptr<juce::FileChooser> chooser;
};

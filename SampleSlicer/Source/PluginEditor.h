#pragma once

#include "PluginProcessor.h"

class WaveformComponent : public juce::Component
{
public:
    explicit WaveformComponent(SampleSlicerAudioProcessor& processor);
    ~WaveformComponent() override = default;

    void paint(juce::Graphics& g) override;
    void resized() override {}
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    int sampleFromX(int x) const;
    SampleSlicerAudioProcessor& processor;
    int dragAnchor = 0;
};

class SampleSlicerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                         private juce::Timer
{
public:
    explicit SampleSlicerAudioProcessorEditor(SampleSlicerAudioProcessor&);
    ~SampleSlicerAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    void timerCallback() override;
    void applyPinState();
    void updatePlayButton();
    int sampleFromX(int x) const;

    SampleSlicerAudioProcessor& processor;
    WaveformComponent waveform;

    juce::TextButton recordButton { "REC" };
    juce::TextButton captureButton { "CAPTURE" };
    juce::TextButton playButton { "PLAY" };
    juce::TextButton loopButton { "LOOP" };
    juce::TextButton pinButton { "PIN" };
    juce::TextButton trimButton { "TRIM" };
    juce::TextButton fadeButton { "FADE IN" };
    juce::TextButton reverseButton { "REV" };
    juce::TextButton normalizeButton { "NORM" };
    juce::TextButton deleteButton { "DEL" };
    juce::TextButton transientButton { "AUTO-SLICE" };
    juce::TextButton exportSelectionButton { "EXPORT SELECTION" };
    juce::TextButton exportSlicesButton { "EXPORT SLICES" };
    juce::ComboBox barsBox;
    juce::ComboBox grainBox;
    juce::ComboBox envelopeBox;

    juce::Label bpmLabel;
    juce::Label grainCountLabel;
    bool fadeIn = true;

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> grainAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> barsAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> envelopeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> pinAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleSlicerAudioProcessorEditor)
};

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <vector>

class SampleSlicerAudioProcessor : public juce::AudioProcessor
{
public:
    SampleSlicerAudioProcessor();
    ~SampleSlicerAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Sample Slicer"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override
    {
        if (layouts.getMainInputChannelSet() != juce::AudioChannelSet::stereo()
            || layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
            return false;
        return true;
    }

    juce::AudioProcessorValueTreeState& getParameters() { return parameters; }

    void setRecording(bool shouldRecord);
    bool isRecording() const { return recording.load(); }
    void captureLastBars(int bars);
    bool captureWasSuccessful() const { return captured.load(); }

    void startAudition(bool loop);
    void stopAudition();
    bool isAuditioning() const { return auditioning.load(); }

    void setSelection(int start, int end);
    juce::Range<int> getSelection() const;
    juce::AudioBuffer<float> copySelection() const;

    const juce::AudioBuffer<float>& getBufferUnsafe() const { return audioBuffer; }
    juce::SpinLock& getModelLock() { return modelLock; }
    const std::vector<int>& getSlices() const { return slices; }
    std::vector<int>& getSlicesMutable() { return slices; }

    void trimToSelection();
    void fadeSelection(bool fadeIn);
    void reverseSelection();
    void normalizeSelection();
    void deleteSelection();
    void sliceAt(int position);
    void transientSlice();
    void clearSlices();
    void exportSelection();
    void exportSlices();
    double getHostBpm() const;
    double getHostSampleRate() const { return sampleRate.load(); }

private:
    juce::AudioProcessorValueTreeState parameters;
    juce::AudioBuffer<float> audioBuffer;
    std::vector<float> ringLeft, ringRight;
    int ringWrite = 0;
    int ringFilled = 0;
    juce::SpinLock modelLock;
    std::vector<int> slices;
    juce::Range<int> selection { 0, 0 };

    std::atomic<bool> recording { false };
    std::atomic<bool> captured { false };
    std::atomic<bool> auditioning { false };
    std::atomic<bool> auditionLoop { false };
    std::atomic<double> sampleRate { 44100.0 };
    std::atomic<double> lastHostBpm { 140.0 };
    std::atomic<int> playPosition { 0 };
    int playStart = 0;
    int playEnd = 0;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void writeWav(const juce::AudioBuffer<float>& buffer, const juce::File& file);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SampleSlicerAudioProcessor)
};

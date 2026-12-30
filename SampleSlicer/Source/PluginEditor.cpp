#include "PluginProcessor.h"
#include "PluginEditor.h"

WaveformComponent::WaveformComponent(SampleSlicerAudioProcessor& p)
    : processor(p)
{
    setWantsKeyboardFocus(true);
}

int WaveformComponent::sampleFromX(int x) const
{
    juce::SpinLock::ScopedLockType lock(processor.getModelLock());
    const int numSamples = processor.getBufferUnsafe().getNumSamples();
    if (getWidth() <= 0 || numSamples <= 0) return 0;
    return juce::jlimit(0, numSamples, (int) ((double) x / getWidth() * numSamples));
}

void WaveformComponent::mouseDown(const juce::MouseEvent& event)
{
    dragAnchor = sampleFromX(event.x);
    processor.setSelection(dragAnchor, dragAnchor);
    repaint();
}

void WaveformComponent::mouseDrag(const juce::MouseEvent& event)
{
    processor.setSelection(dragAnchor, sampleFromX(event.x));
    repaint();
}

void WaveformComponent::mouseUp(const juce::MouseEvent&) {}

void WaveformComponent::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.fillAll(juce::Colour(0xff141820));
    g.setColour(juce::Colour(0xff2a3040));
    g.drawRect(bounds, 1.0f);

    juce::AudioBuffer<float> bufferCopy;
    std::vector<int> sliceCopy;
    juce::Range<int> selection;
    float grainMs = 25.0f;
    {
        juce::SpinLock::ScopedLockType lock(processor.getModelLock());
        bufferCopy.makeCopyOf(processor.getBufferUnsafe(), true);
        sliceCopy = processor.getSlices();
        grainMs = processor.getParameters().getRawParameterValue("grainMs")->load();
    }
    selection = processor.getSelection();

    const int numSamples = bufferCopy.getNumSamples();
    if (numSamples <= 0)
    {
        g.setColour(juce::Colours::grey);
        g.drawText("Record or capture audio", bounds, juce::Justification::centred);
        return;
    }

    const float midY = bounds.getCentreY();
    const int width = juce::jmax(1, getWidth());
    g.setColour(juce::Colour(0xff79c7ff));
    for (int x = 0; x < width; ++x)
    {
        const int start = (int) ((double) x / width * numSamples);
        const int end = juce::jmin(numSamples, (int) ((double) (x + 1) / width * numSamples));
        if (end <= start) continue;

        float minValue = 1.0f, maxValue = -1.0f;
        for (int channel = 0; channel < bufferCopy.getNumChannels(); ++channel)
        {
            minValue = juce::jmin(minValue, bufferCopy.getMagnitude(channel, start, end - start) * -1.0f);
            maxValue = juce::jmax(maxValue, bufferCopy.getMagnitude(channel, start, end - start));
        }
        g.drawLine((float) x, midY + minValue * bounds.getHeight() * 0.44f,
                   (float) x, midY + maxValue * bounds.getHeight() * 0.44f);
    }

    if (selection.getLength() > 0)
    {
        const float sx = (float) selection.getStart() / numSamples * bounds.getWidth();
        const float ex = (float) selection.getEnd() / numSamples * bounds.getWidth();
        g.setColour(juce::Colour(0x55ffd166));
        g.fillRect(juce::Rectangle<float>(sx, 0.0f, ex - sx, bounds.getHeight()));
    }

    g.setColour(juce::Colour(0xfff0a45d));
    for (int slice : sliceCopy)
    {
        const float x = (float) juce::jlimit(0, numSamples, slice) / numSamples * bounds.getWidth();
        g.drawLine(x, 0.0f, x, bounds.getHeight());
    }

    if (processor.getParameters().getRawParameterValue("grainMs") != nullptr)
    {
        const double sr = processor.getHostSampleRate();
        const int grainSamples = juce::jmax(1, (int) (grainMs * sr / 1000.0));
        g.setColour(juce::Colour(0x33ffffff));
        for (int pos = 0; pos < numSamples; pos += grainSamples)
        {
            const float x = (float) pos / numSamples * bounds.getWidth();
            g.drawLine(x, bounds.getHeight() - 12.0f, x, bounds.getHeight());
        }
    }

    const double duration = numSamples / juce::jmax(1.0, processor.getHostSampleRate());
    const float peak = bufferCopy.getMagnitude(0, selection.getStart(),
                                               juce::jmax(1, selection.getLength()));
    g.setColour(juce::Colours::white.withAlpha(0.85f));
    g.drawText(juce::String(duration, 2) + " s", juce::Rectangle<int>(8, 6, 180, 18),
               juce::Justification::left, false);
    g.drawText("Peak " + juce::String(juce::Decibels::gainToDecibels(peak, -120.0f), 1) + " dB",
               juce::Rectangle<int>(8, 24, 180, 18), juce::Justification::left, false);
}

SampleSlicerAudioProcessorEditor::SampleSlicerAudioProcessorEditor(SampleSlicerAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p), waveform(p)
{
    setSize(940, 520);
    setWantsKeyboardFocus(true);

    addAndMakeVisible(recordButton);
    addAndMakeVisible(captureButton);
    addAndMakeVisible(playButton);
    addAndMakeVisible(loopButton);
    addAndMakeVisible(pinButton);
    addAndMakeVisible(waveform);

    addAndMakeVisible(trimButton);
    addAndMakeVisible(fadeButton);
    addAndMakeVisible(reverseButton);
    addAndMakeVisible(normalizeButton);
    addAndMakeVisible(deleteButton);
    addAndMakeVisible(transientButton);
    addAndMakeVisible(exportSelectionButton);
    addAndMakeVisible(exportSlicesButton);
    addAndMakeVisible(barsBox);
    addAndMakeVisible(grainBox);
    addAndMakeVisible(envelopeBox);
    addAndMakeVisible(bpmLabel);
    addAndMakeVisible(grainCountLabel);

    for (int i : { 1, 2, 4, 8 })
        barsBox.addItem(juce::String(i) + " bars", i);
    barsBox.setSelectedItemIndex(3);

    const juce::StringArray grains { "5 ms", "10 ms", "25 ms", "50 ms", "100 ms", "250 ms" };
    for (int i = 0; i < grains.size(); ++i)
        grainBox.addItem(grains[i], i + 1);
    grainBox.setSelectedItemIndex(2);
    grainBox.onChange = [this]
    {
        const float values[] = { 5.0f, 10.0f, 25.0f, 50.0f, 100.0f, 250.0f };
        const int index = juce::jlimit(0, 5, grainBox.getSelectedItemIndex());
        *processor.getParameters().getRawParameterValue("grainMs") = values[index];
    };

    envelopeBox.addItemList({ "Hann", "Tukey", "Rectangular", "Triangular" }, 1);

    barsAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.getParameters(), "bars", barsBox);
    envelopeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
        processor.getParameters(), "envelope", envelopeBox);
    pinAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.getParameters(), "pin", pinButton);

    recordButton.onClick = [this]
    {
        processor.setRecording(!processor.isRecording());
        recordButton.setToggleState(processor.isRecording(), juce::dontSendNotification);
        recordButton.setColour(juce::TextButton::buttonOnColourId,
                               juce::Colours::red);
    };

    captureButton.onClick = [this]
    {
        const int barsIndex = barsBox.getSelectedItemIndex();
        const int barsValues[] = { 1, 2, 4, 8 };
        processor.captureLastBars(barsValues[juce::jlimit(0, 3, barsIndex)]);
        waveform.repaint();
    };

    playButton.onClick = [this]
    {
        if (processor.isAuditioning())
            processor.stopAudition();
        else
            processor.startAudition(processor.getParameters().getRawParameterValue("loop")->load() > 0.5f);
        updatePlayButton();
    };

    loopButton.setClickingTogglesState(true);
    loopButton.onClick = [this]
    {
        *processor.getParameters().getRawParameterValue("loop") =
            loopButton.getToggleState() ? 1.0f : 0.0f;
    };

    pinButton.onClick = [this] { applyPinState(); };

    trimButton.onClick = [this] { processor.trimToSelection(); waveform.repaint(); };
    fadeButton.onClick = [this]
    {
        processor.fadeSelection(fadeIn);
        fadeIn = !fadeIn;
        fadeButton.setButtonText(fadeIn ? "FADE IN" : "FADE OUT");
        waveform.repaint();
    };
    reverseButton.onClick = [this] { processor.reverseSelection(); waveform.repaint(); };
    normalizeButton.onClick = [this] { processor.normalizeSelection(); waveform.repaint(); };
    deleteButton.onClick = [this] { processor.deleteSelection(); waveform.repaint(); };
    transientButton.onClick = [this] { processor.transientSlice(); waveform.repaint(); };
    exportSelectionButton.onClick = [this] { processor.exportSelection(); };
    exportSlicesButton.onClick = [this] { processor.exportSlices(); };

    startTimerHz(20);
    applyPinState();
}

SampleSlicerAudioProcessorEditor::~SampleSlicerAudioProcessorEditor()
{
    stopTimer();
}

void SampleSlicerAudioProcessorEditor::applyPinState()
{
    pinButton.setToggleState(processor.getParameters().getRawParameterValue("pin")->load() > 0.5f,
                             juce::dontSendNotification);
    if (auto* peer = getPeer())
        peer->setAlwaysOnTop(pinButton.getToggleState());
}

void SampleSlicerAudioProcessorEditor::updatePlayButton()
{
    playButton.setButtonText(processor.isAuditioning() ? "STOP" : "PLAY");
}

void SampleSlicerAudioProcessorEditor::timerCallback()
{
    bpmLabel.setText("BPM: " + juce::String(processor.getHostBpm(), 1),
                     juce::dontSendNotification);
    updatePlayButton();

    const auto selection = processor.getSelection();
    int numBufferSamples = 0;
    {
        juce::SpinLock::ScopedLockType lock(processor.getModelLock());
        numBufferSamples = processor.getBufferUnsafe().getNumSamples();
    }
    const double sr = processor.getHostSampleRate();
    const float grainMs = processor.getParameters().getRawParameterValue("grainMs")->load();
    if (numBufferSamples > 0 && sr > 0.0)
    {
        const double duration = selection.getLength() / sr;
        const int count = juce::jmax(0, (int) std::ceil(duration / (grainMs / 1000.0)));
        grainCountLabel.setText("Selection " + juce::String(duration, 2) + " s -> "
                                + juce::String(count) + " grains",
                                juce::dontSendNotification);
    }
    else
    {
        grainCountLabel.setText("No buffer captured", juce::dontSendNotification);
    }
    waveform.repaint();
}

int SampleSlicerAudioProcessorEditor::sampleFromX(int x) const
{
    juce::SpinLock::ScopedLockType lock(processor.getModelLock());
    const int numSamples = processor.getBufferUnsafe().getNumSamples();
    return numSamples > 0 ? juce::jlimit(0, numSamples,
                                         (int) ((double) x / juce::jmax(1, waveform.getWidth()) * numSamples))
                          : 0;
}

void SampleSlicerAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff0d1016));
}

void SampleSlicerAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop(52);
    recordButton.setBounds(top.removeFromLeft(70).reduced(4));
    captureButton.setBounds(top.removeFromLeft(90).reduced(4));
    playButton.setBounds(top.removeFromLeft(70).reduced(4));
    loopButton.setBounds(top.removeFromLeft(70).reduced(4));
    pinButton.setBounds(top.removeFromRight(70).reduced(4));
    barsBox.setBounds(top.removeFromRight(100).reduced(4));
    bpmLabel.setBounds(top.removeFromRight(130).reduced(4));

    auto bottom = area.removeFromBottom(84);
    grainBox.setBounds(bottom.removeFromLeft(100).reduced(4));
    envelopeBox.setBounds(bottom.removeFromLeft(120).reduced(4));
    grainCountLabel.setBounds(bottom.removeFromLeft(260).reduced(4));

    auto firstRow = bottom.removeFromTop(40);
    trimButton.setBounds(firstRow.removeFromLeft(70).reduced(3));
    fadeButton.setBounds(firstRow.removeFromLeft(90).reduced(3));
    reverseButton.setBounds(firstRow.removeFromLeft(70).reduced(3));
    normalizeButton.setBounds(firstRow.removeFromLeft(70).reduced(3));
    deleteButton.setBounds(firstRow.removeFromLeft(70).reduced(3));
    transientButton.setBounds(firstRow.removeFromLeft(130).reduced(3));
    exportSelectionButton.setBounds(firstRow.removeFromLeft(150).reduced(3));
    exportSlicesButton.setBounds(firstRow.removeFromLeft(130).reduced(3));

    waveform.setBounds(area.reduced(8));
}

bool SampleSlicerAudioProcessorEditor::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey)
    {
        playButton.triggerClick();
        return true;
    }
    if (key == juce::KeyPress('r'))
    {
        recordButton.triggerClick();
        return true;
    }
    if (key == juce::KeyPress('c'))
    {
        captureButton.triggerClick();
        return true;
    }
    if (key == juce::KeyPress('s'))
    {
        processor.sliceAt(processor.getSelection().getEnd());
        waveform.repaint();
        return true;
    }
    if (key == juce::KeyPress::deleteKey)
    {
        processor.deleteSelection();
        waveform.repaint();
        return true;
    }
    if (key == juce::KeyPress('t'))
    {
        processor.trimToSelection();
        waveform.repaint();
        return true;
    }
    if (key == juce::KeyPress('f'))
    {
        fadeButton.triggerClick();
        return true;
    }
    if (key == juce::KeyPress('v'))
    {
        processor.reverseSelection();
        waveform.repaint();
        return true;
    }
    if (key == juce::KeyPress('n'))
    {
        processor.normalizeSelection();
        waveform.repaint();
        return true;
    }
    if (key == juce::KeyPress::createFromDescription("ctrl+e"))
    {
        processor.exportSelection();
        return true;
    }
    if (key == juce::KeyPress::createFromDescription("ctrl+shift+e"))
    {
        processor.exportSlices();
        return true;
    }
    if (key == juce::KeyPress('p'))
    {
        pinButton.triggerClick();
        return true;
    }
    return false;
}

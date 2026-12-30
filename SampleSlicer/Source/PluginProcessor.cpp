#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SampleSlicerAudioProcessor();
}

namespace
{
juce::NormalisableRange<float> grainRange() { return { 5.0f, 250.0f, 1.0f }; }
}

juce::AudioProcessorValueTreeState::ParameterLayout SampleSlicerAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<juce::AudioParameterBool>("pin", "Pin on top", false));
    layout.add(std::make_unique<juce::AudioParameterChoice>("bars", "Capture bars", juce::StringArray { "1", "2", "4", "8" }, 3));
    layout.add(std::make_unique<juce::AudioParameterFloat>("grainMs", "Grain length (ms)", grainRange(), 25.0f));
    layout.add(std::make_unique<juce::AudioParameterChoice>("envelope", "Grain envelope",
                                                          juce::StringArray { "Hann", "Tukey", "Rectangular", "Triangular" }, 0));
    layout.add(std::make_unique<juce::AudioParameterBool>("loop", "Loop audition", false));
    return layout;
}

SampleSlicerAudioProcessor::SampleSlicerAudioProcessor()
    : parameters(*this, nullptr, "SampleSlicerState", createParameterLayout())
{
    audioBuffer.setSize(2, 1);
    ringLeft.assign(30 * 48000, 0.0f);
    ringRight.assign(30 * 48000, 0.0f);
}

void SampleSlicerAudioProcessor::prepareToPlay(double newSampleRate, int)
{
    sampleRate.store(newSampleRate);
    juce::SpinLock::ScopedLockType lock(modelLock);
    const int capacity = juce::jmax(1, (int) std::ceil(newSampleRate * 30.0));
    ringLeft.assign(capacity, 0.0f);
    ringRight.assign(capacity, 0.0f);
    ringWrite = 0;
    ringFilled = 0;
}

void SampleSlicerAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    if (auto* playHead = getPlayHead())
    {
        juce::AudioPlayHead::CurrentPositionInfo position;
        if (playHead->getCurrentPosition(position))
            lastHostBpm.store(juce::jmax(1.0, position.bpm));
    }

    const int numSamples = buffer.getNumSamples();
    juce::AudioBuffer<float> passthrough;
    passthrough.makeCopyOf(buffer, true);

    if (recording.load())
    {
        juce::SpinLock::ScopedLockType lock(modelLock);
        const int capacity = (int) ringLeft.size();
        for (int i = 0; i < numSamples; ++i)
        {
            ringLeft[ringWrite] = buffer.getSample(0, i);
            ringRight[ringWrite] = buffer.getNumChannels() > 1 ? buffer.getSample(1, i)
                                                              : buffer.getSample(0, i);
            ringWrite = (ringWrite + 1) % capacity;
            ringFilled = juce::jmin(ringFilled + 1, capacity);
        }
    }

    if (auditioning.load())
    {
        juce::SpinLock::ScopedLockType lock(modelLock);
        int pos = playPosition.load();
        for (int i = 0; i < numSamples; ++i)
        {
            if (pos >= playEnd)
            {
                if (auditionLoop.load())
                    pos = playStart;
                else
                {
                    auditioning.store(false);
                    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
                        buffer.setSample(channel, i, 0.0f);
                    continue;
                }
            }

            const int sourceChannelCount = audioBuffer.getNumChannels();
            for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            {
                const int sourceChannel = juce::jmin(channel, sourceChannelCount - 1);
                buffer.setSample(channel, i, pos < audioBuffer.getNumSamples()
                                                 ? audioBuffer.getSample(sourceChannel, pos)
                                                 : 0.0f);
            }
            ++pos;
        }
        playPosition.store(pos);
    }
    else
    {
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        {
            for (int i = 0; i < numSamples; ++i)
                buffer.setSample(channel, i, passthrough.getSample(channel, i));
        }
    }
}

juce::AudioProcessorEditor* SampleSlicerAudioProcessor::createEditor()
{
    return new SampleSlicerAudioProcessorEditor(*this);
}

void SampleSlicerAudioProcessor::setRecording(bool shouldRecord)
{
    recording.store(shouldRecord);
}

void SampleSlicerAudioProcessor::captureLastBars(int bars)
{
    const double sr = sampleRate.load();
    const double bpm = juce::jmax(1.0, getHostBpm());
    const int length = juce::jmax(1, (int) std::ceil((60.0 / bpm) * 4.0 * bars * sr));

    juce::SpinLock::ScopedLockType lock(modelLock);
    const int available = juce::jmin(ringFilled, (int) ringLeft.size());
    const int copyLength = juce::jmin(length, available);
    if (copyLength <= 0)
    {
        captured.store(false);
        return;
    }

    audioBuffer.setSize(2, copyLength, false, false, true);
    const int capacity = (int) ringLeft.size();
    const int start = (ringWrite - copyLength + capacity) % capacity;
    for (int i = 0; i < copyLength; ++i)
    {
        const int index = (start + i) % capacity;
        audioBuffer.setSample(0, i, ringLeft[index]);
        audioBuffer.setSample(1, i, ringRight[index]);
    }

    selection = juce::Range<int>(0, copyLength);
    slices.clear();
    slices.push_back(0);
    slices.push_back(copyLength);
    captured.store(true);
}

void SampleSlicerAudioProcessor::startAudition(bool loop)
{
    juce::SpinLock::ScopedLockType lock(modelLock);
    if (audioBuffer.getNumSamples() == 0)
        return;

    playStart = juce::jlimit(0, juce::jmax(0, audioBuffer.getNumSamples() - 1), selection.getStart());
    playEnd = juce::jlimit(playStart + 1, audioBuffer.getNumSamples(), selection.getEnd());
    if (selection.getLength() <= 0)
    {
        playStart = 0;
        playEnd = audioBuffer.getNumSamples();
    }

    playPosition.store(playStart);
    auditionLoop.store(loop);
    auditioning.store(true);
}

void SampleSlicerAudioProcessor::stopAudition()
{
    auditioning.store(false);
}

void SampleSlicerAudioProcessor::setSelection(int start, int end)
{
    juce::SpinLock::ScopedLockType lock(modelLock);
    start = juce::jlimit(0, audioBuffer.getNumSamples(), start);
    end = juce::jlimit(0, audioBuffer.getNumSamples(), end);
    if (start > end) std::swap(start, end);
    selection = juce::Range<int>(start, end);
}

juce::Range<int> SampleSlicerAudioProcessor::getSelection() const
{
    juce::SpinLock::ScopedLockType lock(modelLock);
    return selection;
}

juce::AudioBuffer<float> SampleSlicerAudioProcessor::copySelection() const
{
    juce::SpinLock::ScopedLockType lock(modelLock);
    const int start = juce::jlimit(0, audioBuffer.getNumSamples(), selection.getStart());
    const int length = juce::jlimit(0, audioBuffer.getNumSamples() - start, selection.getLength());
    juce::AudioBuffer<float> copy;
    copy.setSize(audioBuffer.getNumChannels(), length);
    for (int channel = 0; channel < copy.getNumChannels(); ++channel)
        copy.copyFrom(channel, 0, audioBuffer, channel, start, length);
    return copy;
}

void SampleSlicerAudioProcessor::trimToSelection()
{
    juce::SpinLock::ScopedLockType lock(modelLock);
    const int start = selection.getStart();
    const int length = selection.getLength();
    if (length <= 0) return;

    juce::AudioBuffer<float> trimmed;
    trimmed.setSize(audioBuffer.getNumChannels(), length);
    for (int channel = 0; channel < trimmed.getNumChannels(); ++channel)
        trimmed.copyFrom(channel, 0, audioBuffer, channel, start, length);
    audioBuffer.makeCopyOf(trimmed, true);

    for (auto& slice : slices)
        slice = juce::jlimit(0, length, slice - start);
    std::sort(slices.begin(), slices.end());
    slices.erase(std::unique(slices.begin(), slices.end()), slices.end());
    selection = juce::Range<int>(0, length);
}

void SampleSlicerAudioProcessor::fadeSelection(bool fadeIn)
{
    juce::SpinLock::ScopedLockType lock(modelLock);
    const int start = selection.getStart();
    const int length = selection.getLength();
    if (length <= 1) return;

    for (int channel = 0; channel < audioBuffer.getNumChannels(); ++channel)
    {
        auto* samples = audioBuffer.getWritePointer(channel, start);
        for (int i = 0; i < length; ++i)
        {
            const float gain = fadeIn ? (float) i / (length - 1)
                                      : 1.0f - (float) i / (length - 1);
            samples[i] *= gain;
        }
    }
}

void SampleSlicerAudioProcessor::reverseSelection()
{
    juce::SpinLock::ScopedLockType lock(modelLock);
    const int start = selection.getStart();
    const int length = selection.getLength();
    if (length <= 1) return;

    for (int channel = 0; channel < audioBuffer.getNumChannels(); ++channel)
    {
        auto* samples = audioBuffer.getWritePointer(channel);
        for (int i = 0; i < length / 2; ++i)
            std::swap(samples[start + i], samples[start + length - 1 - i]);
    }
}

void SampleSlicerAudioProcessor::normalizeSelection()
{
    juce::SpinLock::ScopedLockType lock(modelLock);
    const int start = selection.getStart();
    const int length = selection.getLength();
    if (length <= 0) return;

    float peak = 0.0f;
    for (int channel = 0; channel < audioBuffer.getNumChannels(); ++channel)
        peak = juce::jmax(peak, audioBuffer.getMagnitude(channel, start, length));
    if (peak <= 1.0e-7f) return;
    const float gain = 0.99f / peak;
    for (int channel = 0; channel < audioBuffer.getNumChannels(); ++channel)
    {
        auto* samples = audioBuffer.getWritePointer(channel, start);
        for (int i = 0; i < length; ++i)
            samples[i] *= gain;
    }
}

void SampleSlicerAudioProcessor::deleteSelection()
{
    juce::SpinLock::ScopedLockType lock(modelLock);
    const int start = selection.getStart();
    const int length = selection.getLength();
    if (length <= 0) return;

    const int newLength = audioBuffer.getNumSamples() - length;
    juce::AudioBuffer<float> remaining;
    remaining.setSize(audioBuffer.getNumChannels(), juce::jmax(1, newLength));
    for (int channel = 0; channel < remaining.getNumChannels(); ++channel)
    {
        if (start > 0)
            remaining.copyFrom(channel, 0, audioBuffer, channel, 0, start);
        if (start + length < audioBuffer.getNumSamples())
            remaining.copyFrom(channel, start, audioBuffer, channel, start + length,
                               audioBuffer.getNumSamples() - start - length);
    }

    audioBuffer.makeCopyOf(remaining, true);
    std::vector<int> shifted;
    for (int slice : slices)
    {
        if (slice < start)
            shifted.push_back(slice);
        else if (slice > start + length)
            shifted.push_back(slice - length);
    }
    slices = std::move(shifted);
    if (slices.empty()) slices.push_back(0);
    selection = juce::Range<int>(juce::jmin(start, newLength), juce::jmin(start, newLength));
}

void SampleSlicerAudioProcessor::sliceAt(int position)
{
    juce::SpinLock::ScopedLockType lock(modelLock);
    position = juce::jlimit(0, audioBuffer.getNumSamples(), position);
    if (std::find(slices.begin(), slices.end(), position) == slices.end())
        slices.push_back(position);
    std::sort(slices.begin(), slices.end());
    slices.erase(std::unique(slices.begin(), slices.end()), slices.end());
}

void SampleSlicerAudioProcessor::clearSlices()
{
    juce::SpinLock::ScopedLockType lock(modelLock);
    slices.clear();
}

void SampleSlicerAudioProcessor::transientSlice()
{
    juce::SpinLock::ScopedLockType lock(modelLock);
    slices.clear();
    slices.push_back(0);
    const int numSamples = audioBuffer.getNumSamples();
    if (numSamples < 4096) return;

    const int hop = juce::jmax(64, (int) sampleRate.load() * 5 / 1000);
    const int window = juce::jmax(128, (int) sampleRate.load() * 20 / 1000);
    float previous = 1.0e-6f;
    int lastSlice = 0;
    for (int pos = window; pos + window < numSamples; pos += hop)
    {
        float energy = 0.0f;
        for (int channel = 0; channel < audioBuffer.getNumChannels(); ++channel)
            energy += audioBuffer.getRMSLevel(channel, pos, window);
        if (energy > previous * 2.8f && pos - lastSlice > (int) sampleRate.load() * 30 / 1000)
        {
            slices.push_back(pos);
            lastSlice = pos;
        }
        previous = juce::jmax(0.02f, previous * 0.92f + energy * 0.08f);
    }
    slices.push_back(numSamples);
}

double SampleSlicerAudioProcessor::getHostBpm() const
{
    if (auto* playHead = getPlayHead())
    {
        juce::AudioPlayHead::CurrentPositionInfo position;
        if (playHead->getCurrentPosition(position))
            return juce::jmax(1.0, position.bpm);
    }
    return lastHostBpm.load();
}

void SampleSlicerAudioProcessor::writeWav(const juce::AudioBuffer<float>& buffer, const juce::File& file)
{
    file.getParentDirectory().createDirectory();
    auto output = std::make_unique<juce::FileOutputStream>(file);
    if (!output->openedOk()) return;

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wav.createWriterFor(output.release(), sampleRate.load(), (unsigned) buffer.getNumChannels(),
                            24, juce::StringPairArray(), 0));
    if (writer == nullptr) return;

    writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
    writer.reset();
}

void SampleSlicerAudioProcessor::exportSelection()
{
    juce::AudioBuffer<float> copy = copySelection();

    juce::FileChooser chooser("Export selection as WAV", juce::File(), "*.wav");
    if (!chooser.browseForFileToSave(true))
        return;
    writeWav(copy, chooser.getResult().withFileExtension(".wav"));
}

void SampleSlicerAudioProcessor::exportSlices()
{
    juce::AudioBuffer<float> bufferCopy;
    std::vector<int> sliceCopy;
    juce::Range<int> selectionCopy;
    {
        juce::SpinLock::ScopedLockType lock(modelLock);
        bufferCopy.makeCopyOf(audioBuffer, true);
        sliceCopy = slices;
        selectionCopy = selection;
    }

    juce::FileChooser chooser("Choose folder for sliced WAV files");
    if (!chooser.browseForDirectory())
        return;
    juce::File folder = chooser.getResult();
    if (!folder.exists()) folder.createDirectory();

    std::sort(sliceCopy.begin(), sliceCopy.end());
    sliceCopy.erase(std::unique(sliceCopy.begin(), sliceCopy.end()), sliceCopy.end());
    int index = 1;
    for (int i = 0; i + 1 < (int) sliceCopy.size(); ++i)
    {
        const int start = juce::jlimit(0, bufferCopy.getNumSamples(), sliceCopy[i]);
        const int end = juce::jlimit(start, bufferCopy.getNumSamples(), sliceCopy[i + 1]);
        const int length = end - start;
        if (length <= 0) continue;

        juce::AudioBuffer<float> slice;
        slice.setSize(bufferCopy.getNumChannels(), length);
        for (int channel = 0; channel < slice.getNumChannels(); ++channel)
            slice.copyFrom(channel, 0, bufferCopy, channel, start, length);

        juce::String name = "source_slice_" + juce::String(index++).paddedLeft('0', 3) + ".wav";
        writeWav(slice, folder.getChildFile(name));
    }
}

void SampleSlicerAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destData);
}

void SampleSlicerAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml != nullptr && xml->hasTagName(parameters.state.getType()))
        parameters.replaceState(juce::ValueTree::fromXml(*xml));
}

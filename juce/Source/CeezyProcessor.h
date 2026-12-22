// The Ceezy plugin: the engine of CeezyEngine.h (8 Faust voices and the output
// stage), a second engine for Tone Mix as in the original plugin
// (reference/ceezy/source/CeezyPlugin.cpp, mixEngine), one host parameter per
// endpoint of the Cmajor patch (CeezyData.h), and the panel of the original
// without its drawing, as web/ceezy-panel.js has it: three memories of 16
// tones (preset, internal, cartridge; the 48 host programs), recall, write,
// makeAdsr, the 16-character display.
#pragma once

#include "CeezyData.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <atomic>
#include <memory>

namespace ceezy
{
class Engine; // CeezyEngine.h, which only CeezyProcessor.cpp compiles

inline const char* const bankNames[3] = { "PRESET", "INTERNAL", "CARTRIDGE" };

struct Memory
{
    juce::String name;
    std::array<float, numToneParams> values {};
};
} // namespace ceezy

class CeezyProcessor : public juce::AudioProcessor,
                       private juce::AsyncUpdater,
                       private juce::AudioProcessorParameter::Listener
{
public:
    CeezyProcessor();
    ~CeezyProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Faust Ceezy"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    // The 48 tones of the three memories (CeezyPanel::programChanged()).
    int getNumPrograms() override { return 48; }
    int getCurrentProgram() override { return bank * 16 + tone; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==============================================================================
    // The panel, on the message thread.

    juce::RangedAudioParameter* parameter (int index) const { return params[size_t (index)]; }
    float value (int index) const;
    float value (const char* id) const;
    // Sets a parameter within its range and on its steps; `touch` shows it on the display.
    void setValue (int index, float v, bool touch = false);
    void setValue (const char* id, float v, bool touch = false);
    void beginEdit (int index) { params[size_t (index)]->beginChangeGesture(); }
    void endEdit (int index) { params[size_t (index)]->endChangeGesture(); }

    // CeezyPanel::recall(): a tone from a memory, its vibrato on when it has one.
    void recall (int bank, int tone);
    // WRITE: the internal memory and the cartridge keep the tone as it is.
    bool write (int bank, int tone);
    void rename (const juce::String& name);
    // CeezyPanel::makeAdsr(): env is "dca1", "dcw2"...; held the parameter moved.
    void makeAdsr (const juce::String& env, int held);
    void say (const juce::String& text);

    int currentBank() const { return bank; }
    int currentTone() const { return tone; }
    bool isEdited() const { return edited.load(); }
    const ceezy::Memory& memory (int b, int t) const { return memories[size_t (b)][size_t (t)]; }

    // Tone Mix: the memory and tone of the second tone, its level 1 to 9.
    void setMix (int bank, int tone, int level);
    int mixBank() const { return mix[0]; }
    int mixTone() const { return mix[1]; }
    int mixLevel() const { return mix[2]; }

    // The two lines of the 16-character display.
    std::array<juce::String, 2> lcd() const;
    juce::String valueText (int index, float v) const;

    // Notes from the on-screen keyboard, merged with the host MIDI.
    juce::MidiKeyboardState keyboard;

    std::atomic<int> activeVoices { 0 };
    std::atomic<float> peak { 0.0f }; // highest since the editor last read it
    juce::AudioProcessLoadMeasurer load;

    // All notes off and silence, at the next block; clears the on-screen keyboard.
    void panic()
    {
        keyboard.reset();
        panicRequested = true;
    }

private:
    std::unique_ptr<ceezy::Engine> engine, mixEngine;
    std::array<juce::RangedAudioParameter*, ceezy::numParams> params {};
    std::array<int, ceezy::numParams> toneSlot {}; // index in toneParams, or -1
    std::array<float, ceezy::numParams> last {}, mixLast {};
    std::array<std::atomic<float>, ceezy::numToneParams> mixValues {};
    std::atomic<float> mixGain { 1.0f };
    std::array<std::array<ceezy::Memory, 16>, 3> memories;
    int bank = 0, tone = 0;
    std::array<int, 3> mix { 0, 4, 9 };
    std::atomic<bool> edited { false };
    bool loading = false;
    int volumeIndex = -1, toneMixIndex = -1, powerIndex = -1, midiChannelIndex = -1;
    struct Shown
    {
        int index = -1;
        juce::String text;
        juce::uint32 until = 0;
    } touched, message;
    std::atomic<bool> panicRequested { false };
    std::atomic<int> pendingProgram { -1 };
    std::array<float, 128> left {}, right {}, mixLeft {}, mixRight {}; // ceezy::Engine::blockSize

    void syncParameters();
    void render (juce::AudioBuffer<float>&, int start, int end, bool mixing);
    void updateMix();
    void handleAsyncUpdate() override;
    void parameterValueChanged (int, float) override;
    void parameterGestureChanged (int, bool) override {}

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CeezyProcessor)
};

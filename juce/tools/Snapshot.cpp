// Offscreen check of the plugin.
//
//   CeezySnapshot OUTDIR
//
// 1. Renders the 32 tones of the preset and internal memories through a fresh
//    processor (program, note 60 at velocity 100 for 1 s of 1.5 s, 48 kHz,
//    blocks of 128) into OUTDIR/render/<index>.f32, as `engine-render --tones`
//    does with the engine alone: scripts/juce_compare.py wants them identical,
//    so that the host parameters, programs and MIDI path change nothing.
// 2. Checks the programs, the voices (eight, four with two lines, the damped
//    voice taken by a ninth note), solo, Tone Mix, MIDI program change, the
//    panel (makeAdsr, write, rename), the state round trip, the Stop button.
// 3. Renders the editor to OUTDIR/ceezy.png and OUTDIR/ceezy-dcw1.png.
// Prints every measurement; exits with 1 if a check fails.
#include "CeezyEditor.h"

#include <iostream>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
constexpr double sampleRate = 48000.0;
constexpr int blockSize = 128;
int failures = 0;

void check (bool condition, const juce::String& what)
{
    std::cout << (condition ? "  PASS  " : "  FAIL  ") << what << "\n";
    failures += condition ? 0 : 1;
}

template <typename Type>
Type* findChild (juce::Component& root, const juce::String& name)
{
    for (auto* child : root.getChildren())
    {
        if (auto* typed = dynamic_cast<Type*> (child); typed != nullptr && typed->getName() == name)
            return typed;
        if (auto* found = findChild<Type> (*child, name))
            return found;
    }
    return nullptr;
}

void pump (int milliseconds)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds);
}

struct Level
{
    float peak = 0.0f;
    bool finite = true;
};

// Renders `seconds`, the events of `midi` at the start.
Level render (juce::AudioProcessor& processor, juce::MidiBuffer midi, double seconds, int block = 512)
{
    juce::AudioBuffer<float> buffer (2, block);
    const int blocks = juce::jmax (1, juce::roundToInt (seconds * sampleRate / block));
    Level level;
    for (int i = 0; i < blocks; ++i)
    {
        buffer.clear();
        processor.processBlock (buffer, midi);
        midi.clear();
        for (int c = 0; c < 2; ++c)
            for (int s = 0; s < block; ++s)
                level.finite = level.finite && std::isfinite (buffer.getSample (c, s));
        level.peak = juce::jmax (level.peak, buffer.getMagnitude (0, block));
    }
    return level;
}

juce::MidiBuffer events (std::initializer_list<juce::MidiMessage> messages)
{
    juce::MidiBuffer midi;
    for (const auto& message : messages)
        midi.addEvent (message, 0);
    return midi;
}

juce::MidiBuffer notes (std::initializer_list<int> keys)
{
    juce::MidiBuffer midi;
    for (const int k : keys)
        midi.addEvent (juce::MidiMessage::noteOn (1, k, juce::uint8 (100)), 0);
    return midi;
}

void silence (CeezyProcessor& processor)
{
    processor.panic();
    render (processor, events ({ juce::MidiMessage::allNotesOff (1) }), 0.05);
}

void save (juce::Component& editor, const juce::File& file)
{
    auto image = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    juce::PNGImageFormat().writeImageToStream (image, stream);
    std::cout << "wrote " << file.getFullPathName() << "\n";
}

// juce/tools/EngineRender.cpp --tones, through the plugin.
bool renderTone (int index, const juce::File& out)
{
    std::unique_ptr<juce::AudioProcessor> processor (createPluginFilter());
    processor->setPlayConfigDetails (0, 2, sampleRate, blockSize);
    processor->prepareToPlay (sampleRate, blockSize);
    processor->setCurrentProgram (index);
    const int total = juce::roundToInt (1.5 * sampleRate), off = juce::roundToInt (sampleRate);
    std::vector<float> data (size_t (total) * 2);
    juce::AudioBuffer<float> buffer (2, blockSize);
    bool finite = true;
    for (int pos = 0; pos < total; pos += blockSize)
    {
        const int n = juce::jmin (blockSize, total - pos);
        buffer.setSize (2, n, false, false, true);
        buffer.clear();
        juce::MidiBuffer midi;
        if (pos == 0)
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, juce::uint8 (100)), 0);
        if (off >= pos && off < pos + n)
            midi.addEvent (juce::MidiMessage::noteOff (1, 60), off - pos);
        processor->processBlock (buffer, midi);
        for (int i = 0; i < n; ++i)
        {
            data[size_t (2 * (pos + i))] = buffer.getSample (0, i);
            data[size_t (2 * (pos + i) + 1)] = buffer.getSample (1, i);
            finite = finite && std::isfinite (buffer.getSample (0, i)) && std::isfinite (buffer.getSample (1, i));
        }
    }
    out.replaceWithData (data.data(), data.size() * sizeof (float));
    return finite;
}
} // namespace

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File folder (argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (argv[1])
                                      : juce::File::getCurrentWorkingDirectory());
    folder.createDirectory();

    std::cout << "The 32 tones through the plugin\n";
    const auto dir = folder.getChildFile ("render");
    dir.createDirectory();
    int finite = 0;
    for (int i = 0; i < 32; ++i)
        finite += renderTone (i, dir.getChildFile (juce::String (i) + ".f32")) ? 1 : 0;
    std::cout << "  wrote 32 renders to " << dir.getFullPathName() << "\n";
    check (finite == 32, "every tone renders finite samples");

    std::unique_ptr<juce::AudioProcessor> processor (createPluginFilter());
    auto& ceezy = dynamic_cast<CeezyProcessor&> (*processor);
    processor->setPlayConfigDetails (0, 2, sampleRate, 512);
    processor->prepareToPlay (sampleRate, 512);

    std::cout << "Programs\n";
    std::cout << "  " << processor->getNumPrograms() << " programs, current " << processor->getCurrentProgram() << " \""
              << processor->getProgramName (0) << "\", " << processor->getParameters().size() << " host parameters\n";
    check (processor->getNumPrograms() == 48 && processor->getCurrentProgram() == 0 && processor->getProgramName (0) == "P01 BRASS ENSEMBLE",
           "48 programs, P01 BRASS ENSEMBLE at start");
    check (processor->getParameters().size() == ceezy::numParams, "one host parameter per endpoint of the patch");
    check (processor->getProgramName (16) == "I01 SAWTOOTH" && processor->getProgramName (47) == "C16 INITIAL TONE",
           "the internal memory and the cartridge follow");
    check (! ceezy.isEdited(), "a fresh instance is not edited");
    processor->setCurrentProgram (12);
    std::cout << "  program 12 \"" << processor->getProgramName (12) << "\": vibrato depth " << ceezy.value ("vibratoDepth")
              << ", vibrato " << ceezy.value ("vibratoOn") << "\n";
    check (ceezy.value ("vibratoOn") == (ceezy.value ("vibratoDepth") > 0 ? 1.0f : 0.0f), "recall switches the vibrato on when the tone has one");

    std::cout << "The 48 tones one after the other on one instance\n";
    {
        int silent = 0;
        for (int i = 0; i < 48; ++i)
        {
            processor->setCurrentProgram (i);
            silence (ceezy);
            const auto played = render (*processor, notes ({ 60 }), 0.4);
            render (*processor, events ({ juce::MidiMessage::noteOff (1, 60) }), 0.05);
            if (! (played.peak > 1.0e-3f && played.finite))
            {
                ++silent;
                std::cout << "  " << processor->getProgramName (i) << ": peak " << played.peak << "\n";
            }
        }
        check (silent == 0, "every program sounds, recalled after the one before");
    }

    std::cout << "Voices\n";
    processor->setCurrentProgram (1); // TRUMPET, one line
    silence (ceezy);
    const float before = render (*processor, {}, 0.1).peak;
    const auto chord = render (*processor, notes ({ 48, 55, 60, 64 }), 0.5);
    std::cout << "  peak before " << before << ", chord " << chord.peak << ", voices " << ceezy.activeVoices.load() << "\n";
    check (before < 1.0e-6f && chord.peak > 1.0e-2f && chord.finite, "silent before the chord, sounding while it plays");
    check (ceezy.activeVoices.load() == 4, "four voices for four notes");
    render (*processor, notes ({ 65, 67, 69, 71, 72 }), 0.5);
    std::cout << "  nine notes: voices " << ceezy.activeVoices.load() << "\n";
    check (ceezy.activeVoices.load() == 8, "nine notes on eight voices");
    silence (ceezy);
    ceezy.setValue ("lineSelect", 3);
    render (*processor, notes ({ 48, 52, 55, 60, 64, 67 }), 0.5);
    std::cout << "  two lines, six notes: voices " << ceezy.activeVoices.load() << "\n";
    check (ceezy.activeVoices.load() == 4, "four voices with two lines");
    silence (ceezy);
    ceezy.setValue ("lineSelect", 0);
    ceezy.setValue ("solo", 1);
    render (*processor, notes ({ 48, 55, 60 }), 0.3);
    std::cout << "  solo, three notes: voices " << ceezy.activeVoices.load() << "\n";
    check (ceezy.activeVoices.load() == 1, "solo plays one voice");
    ceezy.setValue ("solo", 0);
    ceezy.panic();
    const auto afterPanic = render (*processor, {}, 0.05);
    check (afterPanic.peak < 1.0e-6f && ceezy.activeVoices.load() == 0, "panic silences everything at once");

    std::cout << "Tone Mix\n";
    processor->setCurrentProgram (1);
    silence (ceezy);
    const auto alone = render (*processor, notes ({ 60 }), 0.3);
    silence (ceezy);
    ceezy.setMix (0, 4, 9); // JAZZ ORGAN at full level
    ceezy.setValue ("toneMix", 1);
    const auto mixed = render (*processor, notes ({ 60, 64 }), 0.3);
    std::cout << "  one tone " << alone.peak << ", with Tone Mix " << mixed.peak << ", voices " << ceezy.activeVoices.load()
              << ", display \"" << ceezy.lcd()[0].trim() << " / " << ceezy.lcd()[1].trim() << "\"\n";
    check (ceezy.activeVoices.load() == 2 && mixed.peak > alone.peak, "Tone Mix: one voice of each tone, solo");
    check (ceezy.lcd()[0].startsWith ("TONE MIX LEVEL=9"), "the display shows the mix");
    ceezy.setValue ("toneMix", 0);
    silence (ceezy);

    std::cout << "MIDI program change\n";
    render (*processor, events ({ juce::MidiMessage::programChange (1, 17) }), 0.02);
    pump (100);
    std::cout << "  program change 17 -> " << processor->getCurrentProgram() << " \"" << processor->getProgramName (processor->getCurrentProgram()) << "\"\n";
    check (processor->getCurrentProgram() == 17 && ! ceezy.isEdited(), "program change 17 recalls internal tone 2");
    render (*processor, events ({ juce::MidiMessage::programChange (2, 3) }), 0.02);
    pump (100);
    check (processor->getCurrentProgram() == 17, "a program change on another channel is ignored");

    std::cout << "The panel\n";
    processor->setCurrentProgram (0);
    // An envelope that holds on step 4 and ends on step 5 becomes an ADSR whose
    // sustain is step 4's level and release step 5's rate.
    ceezy.setValue ("dca1Sustain", 4);
    ceezy.setValue ("dca1End", 5);
    const float level4 = ceezy.value ("dca1Level4"), rate5 = ceezy.value ("dca1Rate5");
    ceezy.makeAdsr ("dca1", ceezy::paramIndex ("dca1Rate1"));
    std::cout << "  DCA 1 sustain/end 4/5 -> " << ceezy.value ("dca1Sustain") << "/" << ceezy.value ("dca1End") << ", level 2 "
              << ceezy.value ("dca1Level2") << " (step 4: " << level4 << "), rate 3 " << ceezy.value ("dca1Rate3") << " (step 5: " << rate5 << ")\n";
    check (ceezy.value ("dca1Sustain") == 2 && ceezy.value ("dca1End") == 3 && ceezy.value ("dca1Level2") == level4
               && ceezy.value ("dca1Rate3") == rate5 && ceezy.isEdited(),
           "makeAdsr: the envelope becomes attack, decay, sustain, release; the tone is edited");
    ceezy.setValue ("dca1Level1", 42);
    check (! ceezy.write (0, 3), "presets are read only");
    check (ceezy.write (2, 2) && processor->getCurrentProgram() == 34 && ! ceezy.isEdited(), "WRITE to cartridge 3");
    ceezy.rename ("my tone");
    check (processor->getProgramName (34) == "C03 MY TONE", "the written tone has its name");
    processor->setCurrentProgram (5);
    processor->setCurrentProgram (34);
    check (ceezy.value ("dca1Level1") == 42, "the cartridge gives the tone back");

    std::cout << "State\n";
    ceezy.setValue ("volume", 0.5f);
    ceezy.setMix (1, 7, 4);
    juce::MemoryBlock state;
    processor->getStateInformation (state);
    std::unique_ptr<juce::AudioProcessor> other (createPluginFilter());
    auto& restored = dynamic_cast<CeezyProcessor&> (*other);
    other->setStateInformation (state.getData(), int (state.getSize()));
    std::cout << "  program " << other->getCurrentProgram() << " \"" << other->getProgramName (34) << "\", volume " << restored.value ("volume")
              << ", mix " << restored.mixBank() << "/" << restored.mixTone() << "/" << restored.mixLevel() << "\n";
    check (other->getCurrentProgram() == 34 && other->getProgramName (34) == "C03 MY TONE" && restored.value ("dca1Level1") == 42
               && std::abs (restored.value ("volume") - 0.5f) < 1e-6f && restored.mixBank() == 1 && restored.mixTone() == 7 && restored.mixLevel() == 4,
           "the state brings back the values, the program, the memories and the mix");
    other = nullptr;

    std::cout << "Editor\n";
    processor->setCurrentProgram (0);
    std::unique_ptr<juce::AudioProcessorEditor> editor (processor->createEditor());
    auto& ceezyEditor = dynamic_cast<CeezyEditor&> (*editor);
    check (editor->getWidth() == CeezyEditor::width && editor->getHeight() == CeezyEditor::height, "editor at its design size");
    silence (ceezy);
    render (*processor, notes ({ 57, 64 }), 0.3);
    pump (1600); // the display's message of the WRITE above lasts 1.5 s
    ceezyEditor.refresh();
    save (*editor, folder.getChildFile ("ceezy.png"));
    ceezy.setValue ("toneMix", 1);
    ceezyEditor.showEnvelope (1);
    pump (200);
    ceezyEditor.refresh();
    save (*editor, folder.getChildFile ("ceezy-dcw1.png"));
    ceezy.setValue ("toneMix", 0);
    if (auto* stop = findChild<juce::Button> (*editor, "Stop"))
    {
        render (*processor, notes ({ 60 }), 0.1);
        stop->onClick();
        const auto stopped = render (*processor, {}, 0.05);
        check (stopped.peak < 1.0e-6f, "Stop silences the instrument");
    }
    else
    {
        check (false, "the Stop button is found");
    }

    editor = nullptr;
    processor->releaseResources();
    std::cout << (failures == 0 ? "all checks passed" : juce::String (failures) + " check(s) failed") << "\n";
    return failures == 0 ? 0 : 1;
}

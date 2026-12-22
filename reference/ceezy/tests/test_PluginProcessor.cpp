#include <gtest/gtest.h>

#include "helpers/Helpers.h"

TEST (PluginProcessor, MidiAndPanelKeysProduceSound)
{
    for (const bool fromPanel : { false, true })
    {
        auto processor = test::makePreparedProcessor();
        yup::AudioBuffer<float> audio (2, 512);
        yup::MidiBuffer midi;
        audio.clear();
        test::renderBlock (*processor, audio, midi);
        EXPECT_TRUE (test::blockIsFinite (audio));
        EXPECT_FLOAT_EQ (test::blockPeak (audio), 0.0f);

        if (fromPanel)
            processor->playNote (69, true);
        else
            midi.addEvent (yup::MidiMessage::noteOn (1, 69, 1.0f), 0);

        float peak = 0.0f;
        for (int block = 0; block < 8; ++block)
        {
            test::renderBlock (*processor, audio, midi);
            EXPECT_TRUE (test::blockIsFinite (audio));
            peak = std::max (peak, test::blockPeak (audio));
            midi.clear();
        }
        EXPECT_GT (peak, 0.001f);
        processor->releaseResources();
    }
}

TEST (PluginProcessor, RestoresPatchParameters)
{
    CeezyPlugin processor;
    const auto volume = processor.getParameterByID ("volume");
    ASSERT_NE (volume, nullptr);
    volume->setValue (0.5f);

    yup::DataTree state;
    ASSERT_TRUE (processor.saveStateIntoDataTree (state).wasOk());
    volume->setValue (0.1f);
    ASSERT_TRUE (processor.loadStateFromDataTree (state).wasOk());
    EXPECT_FLOAT_EQ (volume->getValue(), 0.5f);
}

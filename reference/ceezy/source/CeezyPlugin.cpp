/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2026 - kunitoki@gmail.com

   YUP is an open source library subject to open-source licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   to use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================
*/

#include "CeezyPlugin.h"
#include "CeezyEditor.h"

// Generated from patch/Ceezy.cmajorpatch when building, by cmajor_add_patch
#include "Ceezy.h"

#include <cmath>

//==============================================================================

CeezyPlugin::CeezyPlugin()
    : CmajorProcessor (yup::CmajorProgram::fromGenerated<Ceezy>())
    , panel (*this)
    , mixEngine (yup::CmajorProgram::fromGenerated<Ceezy>())
{
    for (auto& note : playedNotes)
        note.store (0, std::memory_order_relaxed);

    startTimerHz (30);
}

CeezyPlugin::~CeezyPlugin()
{
    stopTimer();
}

//==============================================================================

void CeezyPlugin::playNote (int note, bool isDown)
{
    const auto written = numPlayed.load (std::memory_order_relaxed);

    playedNotes[written % playedNotes.size()].store ((note & 0x7f) | (isDown ? 0x100 : 0), std::memory_order_relaxed);
    numPlayed.store (written + 1, std::memory_order_release);
}

void CeezyPlugin::timerCallback()
{
    if (const auto program = pendingProgram.exchange (-1); program >= 0)
        panel.programChanged (program);

    panel.setHeldKeys (heldKeys.load (std::memory_order_relaxed));
    panel.tick();

    if (const auto channel = getParameterByID ("midiChannel"))
        midiChannel.store (yup::roundToInt (channel->getValue()), std::memory_order_relaxed);

    const auto mixes = panel.isToneMixOn();

    if (mixes)
        updateMixEngine();

    mixing.store (mixes, std::memory_order_relaxed);
}

void CeezyPlugin::updateMixEngine()
{
    // The second tone is played as the first is: every parameter that is not of a tone
    // follows, and the volume is what Tone Mix sets it to against the first
    const auto& toneIDs = CeezyPanel::getToneParameterIDs();
    const auto& tone = panel.getMixTone();

    for (const auto& parameter : mixEngine.getParameters())
    {
        const auto id = parameter->getID();
        const auto own = getParameterByID (id);

        if (const auto index = toneIDs.indexOf (id); index >= 0)
            parameter->setValue (tone[static_cast<size_t> (index)]);
        else if (own != nullptr)
            parameter->setValue (id == "volume" ? own->getValue() * std::sqrt (panel.getMixLevel()) : own->getValue());
    }
}

//==============================================================================

void CeezyPlugin::prepareToPlay (const yup::AudioSpec& spec)
{
    CmajorProcessor::prepareToPlay (spec);

    mixEngine.prepareToPlay (spec);
    mixAudio.setSize (2, spec.maxBlockSize);
    mixMidi.ensureSize (2048);
}

void CeezyPlugin::releaseResources()
{
    CmajorProcessor::releaseResources();
    mixEngine.releaseResources();
}

void CeezyPlugin::processBlock (yup::AudioProcessContext<float>& context)
{
    const auto numSamples = context.audio.getNumSamples();
    const auto channel = midiChannel.load (std::memory_order_relaxed);

    // A program change is for the panel, which recalls the tone on the message thread
    for (const auto event : context.midi)
        if (event.numBytes >= 2 && (event.data[0] & 0xf0) == 0xc0 && (event.data[0] & 0x0f) + 1 == channel)
            pendingProgram.store (event.data[1], std::memory_order_relaxed);

    for (const auto written = numPlayed.load (std::memory_order_acquire); numTaken != written; ++numTaken)
    {
        const auto played = playedNotes[numTaken % playedNotes.size()].load (std::memory_order_relaxed);
        const auto note = played & 0x7f;

        context.midi.addEvent ((played & 0x100) != 0 ? yup::MidiMessage::noteOn (channel, note, 0.8f)
                                                     : yup::MidiMessage::noteOff (channel, note),
                               0);
    }

    // The keys that are held, whoever plays them, are what the keyboard of the editor shows
    for (const auto event : context.midi)
    {
        if (event.numBytes < 3 || (event.data[0] & 0x0f) + 1 != channel)
            continue;

        const auto status = event.data[0] & 0xf0;
        const auto key = event.data[1] - 36;

        if (status == 0xb0 && (event.data[1] == 120 || event.data[1] == 123))
            heldKeysNow = 0;
        else if ((status == 0x90 || status == 0x80) && key >= 0 && key < 49)
            heldKeysNow = status == 0x90 && event.data[2] > 0 ? heldKeysNow | (yup::uint64 (1) << key)
                                                              : heldKeysNow & ~(yup::uint64 (1) << key);
    }

    heldKeys.store (heldKeysNow, std::memory_order_relaxed);

    // The base class leaves in the buffer what the patch sends, so the second tone gets its copy first
    const auto mixes = mixing.load (std::memory_order_relaxed) && numSamples <= mixAudio.getNumSamples();

    if (mixes)
    {
        mixMidi.clear();
        mixMidi.addEvents (context.midi, 0, numSamples, 0);
    }

    CmajorProcessor::processBlock (context);

    if (! mixes)
        return;

    yup::AudioBuffer<float> mixBlock (mixAudio.getArrayOfWritePointers(), mixAudio.getNumChannels(), numSamples);
    yup::AudioProcessContext<float> mixContext { mixBlock, mixMidi, mixParameters, context.playHead };

    mixEngine.processBlock (mixContext);

    for (int index = 0; index < yup::jmin (context.audio.getNumChannels(), mixBlock.getNumChannels()); ++index)
        context.audio.addFrom (index, 0, mixBlock, index, 0, numSamples);
}

//==============================================================================

yup::Result CeezyPlugin::loadStateFromDataTree (const yup::DataTree& state)
{
    const auto result = CmajorProcessor::loadStateFromDataTree (state);

    panel.load (state);

    return result;
}

yup::Result CeezyPlugin::saveStateIntoDataTree (yup::DataTree& state)
{
    const auto result = CmajorProcessor::saveStateIntoDataTree (state);

    panel.save (state);

    return result;
}

yup::AudioProcessorEditor* CeezyPlugin::createEditor()
{
    return new CeezyEditor (*this);
}

//==============================================================================

extern "C" yup::AudioProcessor* createPluginProcessor()
{
    return new CeezyPlugin();
}

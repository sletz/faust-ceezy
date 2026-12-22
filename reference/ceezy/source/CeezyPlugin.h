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

#pragma once

#include <cmajor/cmajor.h>

#include "CeezyPanel.h"

#include <array>
#include <atomic>

//==============================================================================
/** The CZ-101 as a plugin: the Cmajor patch of `patch/Ceezy.cmajorpatch` as its processor,
    with the front panel of the instrument for an editor.

    The patch is the sound and its endpoints are the parameters. What the instrument does
    around its sound is here and in CeezyPanel: the memories, the notes played on the
    keyboard of the editor, the program changes, and Tone Mix, the second tone played
    along by a second instance of the patch that the host does not see.
*/
class CeezyPlugin final
    : public yup::CmajorProcessor
    , private yup::Timer
{
public:
    CeezyPlugin();
    ~CeezyPlugin() override;

    //==============================================================================
    /** The front panel, for the editor. Message thread only. */
    CeezyPanel& getPanel() noexcept { return panel; }

    /** Plays or releases a note from the keyboard of the editor. */
    void playNote (int note, bool isDown);

    //==============================================================================
    void prepareToPlay (const yup::AudioSpec& spec) override;
    void releaseResources() override;
    void processBlock (yup::AudioProcessContext<float>& context) override;

    yup::Result loadStateFromDataTree (const yup::DataTree& state) override;
    yup::Result saveStateIntoDataTree (yup::DataTree& state) override;

    bool hasEditor() const override { return true; }

    yup::AudioProcessorEditor* createEditor() override;

private:
    void timerCallback() override;
    void updateMixEngine();

    CeezyPanel panel;

    // The second tone of Tone Mix
    yup::CmajorProcessor mixEngine;
    yup::AudioBuffer<float> mixAudio;
    yup::MidiBuffer mixMidi;
    yup::ParameterChangeBuffer mixParameters;
    std::atomic<bool> mixing { false };

    std::atomic<int> midiChannel { 1 };
    std::atomic<int> pendingProgram { -1 };

    // The keys of the keyboard that are held, a bit for each from note 36, for the editor
    std::atomic<yup::uint64> heldKeys { 0 };
    yup::uint64 heldKeysNow = 0;

    // The notes of the keyboard of the editor, on their way to the audio thread: the note,
    // with 0x100 when it goes down
    std::array<std::atomic<int>, 64> playedNotes;
    std::atomic<yup::uint32> numPlayed { 0 };
    yup::uint32 numTaken = 0;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CeezyPlugin)
};

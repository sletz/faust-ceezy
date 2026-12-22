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

#include <yup_audio_processors/yup_audio_processors.h>

#include <array>
#include <cmath>
#include <vector>

//==============================================================================
/** The front panel of the CZ-101: what its buttons do, what its display and its lamps show,
    and its memories.

    It works as the instrument does. A tone is recalled from one of three memories of
    sixteen, the presets, the internal memory and the cartridge, into the parameters of
    the processor, which are what plays. A parameter key puts a parameter on the display,
    where the CURSOR keys pick a value and the VALUE keys change it. A tone that was
    changed is compared with the one recalled, and written to a memory.

    Two things differ, for a pointer presses one button at a time: WRITE and INITIALIZE are
    pressed and let go, then the next key is the one they apply to, and nothing presses
    both MASTER TUNE keys to center the tuning.

    What a control does that is a parameter, the interface does by itself: the power, the
    switches of the effects and of the modulation, the line selection. So does it turn its
    plate to the panel for playing, whose knobs and sliders are linked to the parameters:
    the panel shows on the display the one that is held, and has the envelopes of its sliders
    as an attack, a decay, a sustain and a release: one that sounds as these do is shown by
    them, any other becomes them when a slider of it moves. A tone counts as changed whoever
    changed it, the host included.

    Everything here runs on the message thread.
*/
class CeezyPanel
{
public:
    /** The values of the parameters of a tone, in the order of getToneParameterIDs(). */
    using Tone = std::vector<float>;

    explicit CeezyPanel (yup::AudioProcessorBase& processorToControl);

    //==============================================================================
    /** A button went down or up, named as ceezy.yui names it. */
    void keyChanged (const yup::String& key, bool isDown);

    /** Repeats a key that is held and brings the display and the lamps up to date. To be
        called thirty times a second.
    */
    void tick();

    /** Recalls a tone as a program change asks: 0 to 15 are the presets, 16 to 31 the
        internal memory and 32 to 47 the cartridge. Nothing happens when the MIDI page
        disabled them.
    */
    void programChanged (int program);

    /** Tells the keys of the keyboard that are held, a bit for each from the lowest. */
    void setHeldKeys (yup::uint64 keys);

    //==============================================================================
    /** What the panel shows, the `info` model of the interface: the characters of the
        display, where its cursor is, what the lamps of its pages tell and the keys that are
        held. Its `perform` is the interface's to change: the panel that is up.
    */
    const yup::DataTree& getInfo() const noexcept { return info; }

    /** Whether a second tone plays along, and which, and how loud from 0 to 1: every level
        under 9 is 2.45 dB less, as the instrument has it.
    */
    bool isToneMixOn() const;
    const Tone& getMixTone() const;

    float getMixLevel() const noexcept { return std::exp2 (-0.407f * static_cast<float> (9 - mixLevel)); }

    /** The parameters a memory keeps: those of the two lines, the line selection, the
        detune and the vibrato.
    */
    static const yup::StringArray& getToneParameterIDs();

    //==============================================================================
    /** Adds the memories and where the panel is to the state of the plugin, and reads them back. */
    void save (yup::DataTree& state) const;
    void load (const yup::DataTree& state);

private:
    //==============================================================================
    // A value of the page shown: where the display has it, and how it is written.
    enum class Kind
    {
        number,
        plusOne,
        signedNumber,
        polarity,
        keyName,
        enabled
    };

    struct Field
    {
        yup::String id;
        int column;
        int row;
        int width;
        Kind kind;
    };

    void press (const yup::String& key);
    void pressWhileWriting (const yup::String& key);
    void pressEnvelopeKey (const yup::String& key);
    void changeValue (int delta);
    void followHeldParameter();
    bool makeAdsr (const yup::String& envelope, const yup::String& heldID);
    void refresh();

    std::vector<Field> getFields() const;
    void getLines (yup::String& line1, yup::String& line2) const;
    yup::String getFieldText (const Field& field) const;
    yup::StringArray getParametersOfKey (const yup::String& key) const;

    float get (const yup::String& parameterID) const;
    void set (const yup::String& parameterID, float value, bool notifyHost = true);

    bool isOn (const yup::String& parameterID) const { return get (parameterID) > 0.5f; }

    bool isPerforming() const;
    Tone capture() const;
    void apply (const Tone& tone, bool notifyHost = true);
    void recall (bool notifyHost = true);
    void markEdited();
    Tone makeTone (const yup::String& description) const;
    std::array<Tone, 16>& getMemory (int bankToGet);
    const std::array<Tone, 16>& getMemory (int bankToGet) const;

    static bool isEnvelopeKey (const yup::String& key) { return key.length() == 4 && key.startsWith ("dc"); }

    //==============================================================================
    yup::AudioProcessorBase& processor;
    std::vector<yup::AudioParameter::Ptr> toneParameters;
    yup::DataTree info = yup::DataTree ("info");
    yup::String shownCharacters;
    yup::uint64 shownKeys = 0;

    // The memories: 0 the presets, 1 the internal one, 2 the cartridge
    yup::StringArray presetNames;
    std::array<Tone, 16> presets;
    std::array<Tone, 16> internal;
    std::array<Tone, 16> cartridge;
    Tone initial;

    int bank = 0;
    int tone = 0;
    bool select = false;

    // The tone as it was recalled, as it was changed while the first is listened to, and as
    // the panel last saw it in the parameters
    Tone original;
    Tone altered;
    Tone seen;
    bool edited = false;
    bool comparing = false;

    // The page of the display: the key that opened it, none for the tone, the value its
    // cursor is under, and the step of an envelope
    yup::String page;
    int field = 0;
    int step = 1;
    yup::String levelBeforeEndID;
    float levelBeforeEnd = 0.0f;

    bool writing = false;
    int writeBank = 1;
    bool initializing = false;
    yup::String message;

    int mixBank = 0;
    int mixTone = 0;
    int mixLevel = 9;
    bool programChangeEnabled = true;

    yup::String heldKey;
    int heldTicks = 0;

    // The parameter a knob of the panel for playing holds or held last, for as long as the
    // display shows it
    yup::String touchedID;
    int touchedTicks = 0;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CeezyPanel)
};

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

#include "CeezyPanel.h"

namespace
{

// The preset tones, written for this example: a name, then the parameters that differ from
// an initialized tone. An envelope is its steps, rate/level, the one ending in `s` holding
// while the key is held and the last one being the end.
struct PresetTone
{
    const char* name;
    const char* description;
};

constexpr PresetTone presetTones[] = {
    { "BRASS ENSEMBLE", "lineSelect=3 detuneFine=10 dcw1=78/85,55/60s,50/0 dca1=85/99,60/90s,62/0 vibratoDelay=40 vibratoRate=62 vibratoDepth=6" },
    { "TRUMPET", "dcw1=80/95,50/70s,55/0 dca1=88/99,65/92s,65/0 vibratoDelay=50 vibratoRate=64 vibratoDepth=8" },
    { "STRING SECTION", "lineSelect=3 detuneFine=14 dcw1=60/72s,50/0 dca1=62/99s,52/0 vibratoDelay=45 vibratoRate=60 vibratoDepth=7" },
    { "ELECTRIC PIANO", "lineSelect=2 detuneOctave=1 dco1WaveFirst=4 dcw1=99/70,52/25,36/0 dca1=99/99,60/88,34/0 dca1KeyFollow=4 dco2WaveFirst=5 dcw2=99/60,60/0 dca2=99/90,50/0" },
    { "JAZZ ORGAN", "lineSelect=2 dco1WaveFirst=1 dco1WaveSecond=1 dcw1=99/45s,60/0 dca1=99/99s,80/0 dco2WaveFirst=3 dcw2=99/10s,60/0 dca2=99/88s,80/0 vibratoRate=70 vibratoDepth=5" },
    { "FLUTE", "octave=1 dco1WaveFirst=1 dcw1=70/30,50/18s,50/0 dca1=72/99s,60/0 vibratoDelay=45 vibratoRate=62 vibratoDepth=6" },
    { "RESO BASS", "octave=-1 dco1WaveFirst=5 dcw1=99/90,58/25s,50/0 dca1=99/99,60/85s,68/0" },
    { "CLAVI", "dco1WaveFirst=2 dcw1=99/85,50/45,38/0 dca1=99/99,62/85,40/0 dca1KeyFollow=3" },
    { "BELLS", "lineSelect=2 ring=1 detuneOctave=1 detuneNote=7 dcw1=99/30,30/0 dca1=99/99,30/0 dca1KeyFollow=3 dcw2=99/20,30/0 dca2=99/95,28/0 dca2KeyFollow=3" },
    { "VIBRAPHONE", "dcw1=99/40,52/10,32/0 dca1=99/99,32/0 dca1KeyFollow=4 vibratoRate=55 vibratoDepth=3" },
    { "SYNC LEAD", "lineSelect=3 detuneFine=6 dco1WaveFirst=7 dcw1=45/99,40/55s,50/0 dca1=95/99s,70/0" },
    { "GLASS PAD", "lineSelect=2 detuneFine=20 dco1WaveFirst=3 dcw1=40/70,35/30s,45/0 dca1=50/99s,45/0 dco2WaveFirst=6 dcw2=35/60,30/20s,45/0 dca2=48/90s,45/0 vibratoDelay=50 vibratoRate=50 vibratoDepth=5" },
    { "SOLO WHISTLE", "octave=1 dcw1=99/6s,50/0 dca1=70/99s,65/0 vibratoDelay=30 vibratoRate=66 vibratoDepth=9" },
    { "NOISE DRUM", "lineSelect=3 noise=1 dco1=99/50,60/0 dcw1=99/60,55/0 dca1=99/99,52/0" },
    { "ACCORDION", "lineSelect=3 detuneFine=16 dco1WaveFirst=2 dco1WaveSecond=2 dcw1=90/75s,60/0 dca1=80/90s,70/0" },
    { "SWEEP", "lineSelect=2 detuneNote=7 detuneFine=5 dco1WaveFirst=5 dcw1=30/99,28/10,30/60s,45/0 dca1=75/99s,50/0 dcw2=35/80,30/20s,45/0 dca2=70/92s,50/0" }
};

const char* const bankNames[] = { "preset", "internal", "cartridge" };

yup::String centered (const yup::String& text)
{
    return yup::String::repeatedString (" ", yup::jmax (0, (16 - text.length()) / 2)) + text;
}

yup::String toText (const CeezyPanel::Tone& tone)
{
    yup::String text;

    for (const auto value : tone)
        text << value << ' ';

    return text;
}

template <typename Value>
void setChanged (yup::DataTree::Transaction& transaction, const yup::DataTree& tree, const yup::Identifier& name, const Value& value)
{
    if (tree.getProperty (name) != yup::var (value))
        transaction.setProperty (name, value);
}

} // namespace

//==============================================================================

const yup::StringArray& CeezyPanel::getToneParameterIDs()
{
    static const yup::StringArray ids = []
    {
        yup::StringArray result { "lineSelect", "octave", "ring", "noise", "detunePolarity", "detuneOctave", "detuneNote", "detuneFine", "vibratoWave", "vibratoDelay", "vibratoRate", "vibratoDepth" };

        for (int line = 1; line <= 2; ++line)
        {
            const yup::String number (line);

            result.add ("dco" + number + "WaveFirst");
            result.add ("dco" + number + "WaveSecond");
            result.add ("dcw" + number + "KeyFollow");
            result.add ("dca" + number + "KeyFollow");
            result.add ("line" + number + "Level");
            result.add ("line" + number + "Multiple");

            for (const char* envelope : { "dco", "dcw", "dca" })
            {
                const auto prefix = envelope + number;

                for (int stepNumber = 1; stepNumber <= 8; ++stepNumber)
                    result.add (prefix + "Rate" + yup::String (stepNumber));

                for (int stepNumber = 1; stepNumber <= 8; ++stepNumber)
                    result.add (prefix + "Level" + yup::String (stepNumber));

                result.add (prefix + "Sustain");
                result.add (prefix + "End");
            }
        }

        return result;
    }();

    return ids;
}

//==============================================================================

CeezyPanel::CeezyPanel (yup::AudioProcessorBase& processorToControl)
    : processor (processorToControl)
{
    for (const auto& id : getToneParameterIDs())
    {
        const auto parameter = processor.getParameterByID (id);
        jassert (parameter != nullptr);

        toneParameters.push_back (parameter);
        initial.push_back (parameter != nullptr ? parameter->getDefaultValue() : 0.0f);
    }

    {
        yup::Array<yup::var> keys;

        for (int index = 0; index < 49; ++index)
            keys.add (false);

        auto transaction = info.beginTransaction();
        transaction.setProperty ("perform", false);
        transaction.setProperty ("keys", keys);
    }

    // The internal memory starts with the eight wave forms, alone and then doubled and
    // detuned, as tones to begin from. The cartridge is empty.
    for (size_t index = 0; index < presets.size(); ++index)
    {
        presetNames.add (presetTones[index].name);
        presets[index] = makeTone (presetTones[index].description);
        internal[index] = makeTone ("dco1WaveFirst=" + yup::String (static_cast<int> (index % 8))
                                    + " dcw1=85/99,55/60s,55/0 dca1=95/99s,62/0"
                                    + (index < 8 ? "" : " lineSelect=3 detuneFine=12"));
        cartridge[index] = initial;
    }

    recall (false);
    refresh();
}

CeezyPanel::Tone CeezyPanel::makeTone (const yup::String& description) const
{
    const auto& ids = getToneParameterIDs();
    auto result = initial;

    const auto setValue = [&] (const yup::String& id, float value)
    {
        const auto index = ids.indexOf (id);
        jassert (index >= 0);

        if (index >= 0)
            result[static_cast<size_t> (index)] = value;
    };

    for (const auto& token : yup::StringArray::fromTokens (description, " ", ""))
    {
        const auto id = token.upToFirstOccurrenceOf ("=", false, false);
        const auto value = token.fromFirstOccurrenceOf ("=", false, false);

        if (! value.containsChar ('/'))
        {
            setValue (id, value.getFloatValue());
            continue;
        }

        const auto steps = yup::StringArray::fromTokens (value, ",", "");
        int sustain = 0;

        for (int index = 0; index < steps.size(); ++index)
        {
            const yup::String number (index + 1);

            setValue (id + "Rate" + number, steps[index].upToFirstOccurrenceOf ("/", false, false).getFloatValue());
            setValue (id + "Level" + number, steps[index].fromFirstOccurrenceOf ("/", false, false).getFloatValue());

            if (steps[index].endsWithChar ('s'))
                sustain = index + 1;
        }

        setValue (id + "Sustain", static_cast<float> (sustain));
        setValue (id + "End", static_cast<float> (steps.size()));
    }

    return result;
}

//==============================================================================

float CeezyPanel::get (const yup::String& parameterID) const
{
    const auto parameter = processor.getParameterByID (parameterID);
    jassert (parameter != nullptr);

    return parameter != nullptr ? parameter->getValue() : 0.0f;
}

void CeezyPanel::set (const yup::String& parameterID, float value, bool notifyHost)
{
    const auto parameter = processor.getParameterByID (parameterID);
    jassert (parameter != nullptr);

    if (parameter == nullptr)
        return;

    value = yup::jlimit (parameter->getMinimumValue(), parameter->getMaximumValue(), value);

    if (yup::approximatelyEqual (parameter->getValue(), value))
        return;

    if (! notifyHost)
    {
        parameter->setValue (value);
        return;
    }

    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost (value);
    parameter->endChangeGesture();
}

CeezyPanel::Tone CeezyPanel::capture() const
{
    Tone result;

    for (const auto& parameter : toneParameters)
        result.push_back (parameter != nullptr ? parameter->getValue() : 0.0f);

    return result;
}

bool CeezyPanel::isPerforming() const
{
    return static_cast<bool> (info.getProperty ("perform"));
}

void CeezyPanel::setHeldKeys (yup::uint64 keys)
{
    if (keys == shownKeys)
        return;

    yup::Array<yup::var> held;

    for (int index = 0; index < 49; ++index)
        held.add ((keys & (yup::uint64 (1) << index)) != 0);

    shownKeys = keys;
    info.beginTransaction().setProperty ("keys", held);
}

void CeezyPanel::apply (const Tone& toneToApply, bool notifyHost)
{
    const auto& ids = getToneParameterIDs();

    for (int index = 0; index < ids.size() && index < static_cast<int> (toneToApply.size()); ++index)
        set (ids[index], toneToApply[static_cast<size_t> (index)], notifyHost);

    seen = capture();
}

std::array<CeezyPanel::Tone, 16>& CeezyPanel::getMemory (int bankToGet)
{
    return bankToGet == 0 ? presets : bankToGet == 1 ? internal
                                                     : cartridge;
}

const std::array<CeezyPanel::Tone, 16>& CeezyPanel::getMemory (int bankToGet) const
{
    return bankToGet == 0 ? presets : bankToGet == 1 ? internal
                                                     : cartridge;
}

void CeezyPanel::recall (bool notifyHost)
{
    original = getMemory (bank)[static_cast<size_t> (tone)];
    edited = false;
    comparing = false;

    apply (original, notifyHost);

    // A tone that has a vibrato comes with it switched on
    set ("vibratoOn", get ("vibratoDepth") > 0.0f ? 1.0f : 0.0f, notifyHost);
}

void CeezyPanel::markEdited()
{
    edited = true;
    comparing = false;
}

bool CeezyPanel::isToneMixOn() const
{
    return isOn ("toneMix") && isOn ("power");
}

const CeezyPanel::Tone& CeezyPanel::getMixTone() const
{
    return getMemory (mixBank)[static_cast<size_t> (mixTone)];
}

//==============================================================================

void CeezyPanel::keyChanged (const yup::String& key, bool isDown)
{
    heldKey.clear();
    heldTicks = 0;

    if (! isDown)
        return;

    // The keys that step a value go on stepping it while they are held
    if (key == "valueUp" || key == "valueDown" || key == "tuneUp" || key == "tuneDown")
        heldKey = key;

    press (key);
    refresh();
}

void CeezyPanel::followHeldParameter()
{
    // A knob or a slider of the panel for playing holds its parameter for as long as it is
    // dragged: the display shows it, and a little longer
    for (const auto& parameter : processor.getParameters())
    {
        const auto id = parameter->getID();

        if (! parameter->isPerformingChangeGesture() || id == "volume" || id == "pitchBend")
            continue;

        // A slider of an envelope that is held makes it the attack, the decay, the sustain
        // and the release the four are, as near to what it was as these get
        const auto envelope = id.substring (0, 4);

        if (isEnvelopeKey (envelope) && (id.contains ("Rate") || id.contains ("Level")))
            makeAdsr (envelope, id);

        touchedID = id;
        touchedTicks = 45;
        return;
    }

    // An envelope the four sliders play as it sounds is given to them: no tone changes by that
    const auto wasSeen = capture() == seen;
    bool given = false;

    for (const char* envelope : { "dcw1", "dca1", "dcw2", "dca2" })
        given = makeAdsr (envelope, {}) || given;

    if (given && wasSeen)
        seen = capture();
}

bool CeezyPanel::makeAdsr (const yup::String& envelope, const yup::String& heldID)
{
    const auto end = static_cast<int> (get (envelope + "End"));
    const auto sustain = static_cast<int> (get (envelope + "Sustain"));

    if (sustain == 2 && end == 3)
        return false;

    const auto holds = sustain > 0 && sustain < end;

    // With no slider held, an envelope that three steps would not play as it sounds is left alone:
    // one that goes anywhere but to silence after the step it holds at, or after the first, or
    // that a key released early ends at another rate
    if (heldID.isEmpty())
    {
        if (end < 2 || (holds && sustain > 2))
            return false;

        for (int number = (holds ? sustain : 1) + 1; number < end; ++number)
            if (get (envelope + "Level" + yup::String (number)) > 0.0f)
                return false;

        if (holds && ! yup::approximatelyEqual (get (envelope + "Rate" + yup::String (sustain + 1)), get (envelope + "Rate" + yup::String (end))))
            return false;
    }

    // The sustain is the level that is held and the release the step a released key goes to
    const auto level = holds ? get (envelope + "Level" + yup::String (sustain)) : end > 2 ? get (envelope + "Level2")
                                                                                          : 0.0f;
    const auto release = get (envelope + "Rate" + yup::String (holds ? sustain + 1 : end));

    if (heldID != envelope + "Level2")
        set (envelope + "Level2", level);

    if (heldID != envelope + "Rate3")
        set (envelope + "Rate3", release);

    // The end goes first: a key that is held would end at the sustain
    set (envelope + "End", 3.0f);
    set (envelope + "Sustain", 2.0f);

    return true;
}

void CeezyPanel::tick()
{
    if (touchedTicks > 0)
        --touchedTicks;

    if (isPerforming())
        followHeldParameter();

    if (! isOn ("power"))
    {
        writing = false;
        initializing = false;
    }

    // A tone is changed by whatever changes its parameters: a switch or a knob of the
    // interface, the host
    if (auto now = capture(); now != seen)
    {
        seen = std::move (now);
        markEdited();
    }

    if (heldKey.isNotEmpty() && ++heldTicks > 12 && heldTicks % 2 == 0)
        press (heldKey);

    refresh();
}

void CeezyPanel::programChanged (int program)
{
    if (! programChangeEnabled || ! isOn ("power") || program < 0 || program >= 48)
        return;

    bank = program / 16;
    tone = program % 16;
    select = tone >= 8;
    page.clear();

    recall();
    refresh();
}

void CeezyPanel::press (const yup::String& key)
{
    // What the interface does by itself: these switch their parameters there
    if (key == "power" || key == "perform" || key == "vibrato" || key == "porta" || key == "solo"
        || key == "lineSelect" || key == "ring" || key == "noise")
        return;

    if (! isOn ("power"))
        return;

    message.clear();

    if (key == "tuneUp" || key == "tuneDown")
    {
        set ("masterTune", get ("masterTune") + (key == "tuneUp" ? 2.0f : -2.0f));
        return;
    }

    if (writing)
    {
        pressWhileWriting (key);
        return;
    }

    // INITIALIZE, then the key of a parameter: the parameter goes back to where a new tone has it
    if (initializing)
    {
        initializing = false;

        if (key == "initialize")
            return;

        const auto ids = getParametersOfKey (key);
        const auto& toneIDs = getToneParameterIDs();

        for (const auto& id : ids)
            set (id, initial[static_cast<size_t> (toneIDs.indexOf (id))]);

        if (! ids.isEmpty())
            markEdited();
    }

    if (key == "write")
    {
        writing = true;
        writeBank = bank == 2 ? 2 : 1;
    }
    else if (key == "initialize")
    {
        initializing = true;
    }
    else if (key == "preset" || key == "internal" || key == "cartridge")
    {
        const auto chosen = key == "preset" ? 0 : key == "internal" ? 1
                                                                    : 2;

        if (page == "toneMix")
        {
            mixBank = chosen;
            return;
        }

        bank = chosen;
        page.clear();
        recall();
    }
    else if (key.startsWith ("tone") && key.length() == 5)
    {
        const auto chosen = key.getLastCharacters (1).getIntValue() - 1 + (select ? 8 : 0);

        if (page == "toneMix")
        {
            mixTone = chosen;
            return;
        }

        tone = chosen;
        page.clear();
        recall();
    }
    else if (key == "toneUp" || key == "toneDown")
    {
        tone = (tone + (key == "toneUp" ? 1 : 15)) % 16;
        select = tone >= 8;
        page.clear();
        recall();
    }
    else if (key == "select")
    {
        select = ! select;
    }
    else if (key == "compare")
    {
        if (! edited)
            return;

        if (! comparing)
            altered = capture();

        apply (comparing ? altered : original);
        comparing = ! comparing;
    }
    else if (key == "toneMix")
    {
        const auto turnsOn = ! isOn ("toneMix");

        set ("toneMix", turnsOn ? 1.0f : 0.0f);
        page = turnsOn ? "toneMix" : "";
        field = 0;

        if (turnsOn)
        {
            mixBank = bank;
            mixTone = tone;
        }
    }
    else if (key == "cursorLeft" || key == "cursorRight")
    {
        field = yup::jlimit (0, yup::jmax (0, static_cast<int> (getFields().size()) - 1), field + (key == "cursorRight" ? 1 : -1));
    }
    else if (key == "valueUp" || key == "valueDown")
    {
        changeValue (key == "valueUp" ? 1 : -1);
    }
    else if (key == "stepUp" || key == "stepDown" || key == "sustain" || key == "end")
    {
        if (isEnvelopeKey (page))
            pressEnvelopeKey (key);
    }
    else
    {
        // Every other key puts what it sets on the display
        page = key;
        field = 0;
        step = 1;
    }
}

void CeezyPanel::pressWhileWriting (const yup::String& key)
{
    if (key == "internal" || key == "cartridge")
    {
        writeBank = key == "internal" ? 1 : 2;
    }
    else if (key == "select")
    {
        select = ! select;
    }
    else if (key.startsWith ("tone") && key.length() == 5)
    {
        bank = writeBank;
        tone = key.getLastCharacters (1).getIntValue() - 1 + (select ? 8 : 0);
        getMemory (bank)[static_cast<size_t> (tone)] = capture();

        writing = false;
        page.clear();
        recall();
    }
    else if (key == "valueDown")
    {
        cartridge = internal;
        writing = false;
        message = "   SAVE  DONE   INTERNAL > CARTR";
    }
    else if (key == "valueUp")
    {
        internal = cartridge;
        writing = false;
        message = "   LOAD  DONE   CARTR > INTERNAL";
    }
    else if (key == "write")
    {
        writing = false;
    }
}

void CeezyPanel::pressEnvelopeKey (const yup::String& key)
{
    const auto end = static_cast<int> (get (page + "End"));

    if (key == "stepUp")
    {
        step = step >= end ? 1 : step + 1;
    }
    else if (key == "stepDown")
    {
        step = step <= 1 ? end : step - 1;
    }
    else if (key == "sustain")
    {
        set (page + "Sustain", static_cast<int> (get (page + "Sustain")) == step ? 0.0f : static_cast<float> (step));
        markEdited();
    }
    else
    {
        const auto levelID = page + "Level" + yup::String (step);

        if (end != step)
        {
            // The envelope ends here, at no level: the one the step had comes back with the end taken away
            levelBeforeEndID = levelID;
            levelBeforeEnd = get (levelID);

            set (levelID, 0.0f);
            set (page + "End", static_cast<float> (step));
        }
        else if (step < 8)
        {
            set (page + "End", 8.0f);

            if (levelBeforeEndID == levelID)
                set (levelID, levelBeforeEnd);
        }

        markEdited();
    }

    field = 0;
}

void CeezyPanel::changeValue (int delta)
{
    const auto fields = getFields();

    if (field >= static_cast<int> (fields.size()))
        return;

    const auto& id = fields[static_cast<size_t> (field)].id;

    if (id == "#mixLevel")
    {
        mixLevel = yup::jlimit (1, 9, mixLevel + delta);
        return;
    }

    if (id == "#programChange")
    {
        programChangeEnabled = ! programChangeEnabled;
        return;
    }

    const auto value = get (id) + static_cast<float> (delta);

    // Two resonant wave forms can't alternate: they would share one window
    if (id.endsWith ("WaveFirst") && value >= 5.0f && get (id.replace ("First", "Second")) >= 6.0f)
        return;

    if (id.endsWith ("WaveSecond") && value >= 6.0f && get (id.replace ("Second", "First")) >= 5.0f)
        return;

    set (id, value);

    if (getToneParameterIDs().contains (id))
        markEdited();

    if (id == "vibratoDepth" && get (id) <= 0.0f)
        set ("vibratoOn", 0.0f);
}

yup::StringArray CeezyPanel::getParametersOfKey (const yup::String& key) const
{
    if (key == "vibratoEdit")
        return { "vibratoWave", "vibratoDelay", "vibratoRate", "vibratoDepth" };

    if (key == "octave")
        return { "octave" };

    if (key == "detune")
        return { "detunePolarity", "detuneOctave", "detuneNote", "detuneFine" };

    const auto line = key.getLastCharacters (1);

    if (key == "wave1" || key == "wave2")
        return { "dco" + line + "WaveFirst", "dco" + line + "WaveSecond" };

    if (key.contains ("Follow"))
        return { key.substring (0, 3) + line + "KeyFollow" };

    yup::StringArray result;

    if (isEnvelopeKey (key))
        for (const auto& id : getToneParameterIDs())
            if (id.startsWith (key) && ! id.contains ("Wave") && ! id.contains ("KeyFollow"))
                result.add (id);

    return result;
}

//==============================================================================

std::vector<CeezyPanel::Field> CeezyPanel::getFields() const
{
    const auto line = page.getLastCharacters (1);

    if (page == "vibratoEdit")
        return { { "vibratoWave", 5, 0, 1, Kind::plusOne }, { "vibratoDelay", 14, 0, 2, Kind::number }, { "vibratoRate", 5, 1, 2, Kind::number }, { "vibratoDepth", 14, 1, 2, Kind::number } };

    if (page == "octave")
        return { { "octave", 10, 1, 2, Kind::signedNumber } };

    if (page == "wave1" || page == "wave2")
        return { { "dco" + line + "WaveFirst", 6, 1, 1, Kind::plusOne }, { "dco" + line + "WaveSecond", 15, 1, 1, Kind::number } };

    if (isEnvelopeKey (page))
        return { { page + "Rate" + yup::String (step), 5, 1, 2, Kind::number }, { page + "Level" + yup::String (step), 14, 1, 2, Kind::number } };

    if (page.contains ("Follow"))
        return { { page.substring (0, 3) + line + "KeyFollow", 13, 1, 1, Kind::number } };

    if (page == "detune")
        return { { "detunePolarity", 8, 0, 1, Kind::polarity }, { "detuneOctave", 15, 0, 1, Kind::number }, { "detuneNote", 5, 1, 2, Kind::number }, { "detuneFine", 14, 1, 2, Kind::number } };

    if (page == "bendRange")
        return { { "bendRange", 10, 1, 2, Kind::number } };

    if (page == "portaTime")
        return { { "portamentoTime", 10, 1, 2, Kind::number } };

    if (page == "transpose")
        return { { "keyTranspose", 9, 1, 2, Kind::keyName } };

    if (page == "toneMix")
        return { { "#mixLevel", 15, 0, 1, Kind::number } };

    if (page == "midi")
        return { { "midiChannel", 11, 0, 2, Kind::number }, { "#programChange", 12, 1, 3, Kind::enabled } };

    return {};
}

yup::String CeezyPanel::getFieldText (const Field& fieldToShow) const
{
    static const char* const keyNames[] = { "G ", "G#", "A ", "A#", "B ", "C ", "C#", "D ", "D#", "E ", "F ", "F#" };

    if (fieldToShow.kind == Kind::enabled)
        return programChangeEnabled ? "ENA" : "DIS";

    const auto value = fieldToShow.id == "#mixLevel" ? mixLevel : yup::roundToInt (get (fieldToShow.id));

    switch (fieldToShow.kind)
    {
        case Kind::plusOne:
            return yup::String (value + 1);

        case Kind::signedNumber:
            return value > 0 ? "+" + yup::String (value) : value < 0 ? yup::String (value)
                                                                     : yup::String (" 0");

        case Kind::polarity:
            return value > 0 ? "-" : "+";

        case Kind::keyName:
            return keyNames[yup::jlimit (0, 11, value + 5)];

        case Kind::number:
        case Kind::enabled:
            break;
    }

    return yup::String (value).paddedLeft ('0', fieldToShow.width);
}

void CeezyPanel::getLines (yup::String& line1, yup::String& line2) const
{
    const auto number = [] (int index)
    {
        return yup::String (index + 1).paddedLeft (' ', 2);
    };

    if (! isOn ("power"))
    {
    }
    else if (message.isNotEmpty())
    {
        line1 = message.substring (0, 16);
        line2 = message.substring (16);
    }
    else if (writing)
    {
        line1 = " WRITE TONE TO";
        line2 = centered (yup::String (writeBank == 1 ? "INTERNAL" : "CARTRIDGE") + " NO. ?");
    }
    else if (touchedTicks > 0 && isPerforming())
    {
        if (const auto parameter = processor.getParameterByID (touchedID))
        {
            line1 = centered (parameter->getName().toUpperCase().substring (0, 16));
            line2 = centered (parameter->convertToString (parameter->getValue()).toUpperCase().substring (0, 16));
        }
    }
    else if (page.isEmpty())
    {
        line1 = bank == 0 ? " *PRESET*  NO." + number (tone) : centered (bank == 1 ? "*INTERNAL*" : "*CARTRIDGE*");
        line2 = bank == 0 ? centered (presetNames[tone]) : "     NO." + number (tone);
    }
    else if (page == "vibratoEdit")
    {
        line1 = "WAVE=   DELAY=";
        line2 = "RATE=   DEPTH=";
    }
    else if (page == "octave")
    {
        line1 = "     OCTAVE";
        line2 = "    RANGE=";
    }
    else if (page == "wave1" || page == "wave2")
    {
        line1 = "   WAVE FORM";
        line2 = "FIRST=  SECOND=";
    }
    else if (isEnvelopeKey (page))
    {
        const auto mark = static_cast<int> (get (page + "End")) == step     ? "END"
                        : static_cast<int> (get (page + "Sustain")) == step ? "SUS"
                                                                            : "";

        line1 = yup::String (page.startsWith ("dco") ? "PITCH " : page.startsWith ("dcw") ? "WAVE  "
                                                                                          : "AMP   ")
              + "STEP " + yup::String (step) + " " + mark;
        line2 = "RATE=   LEVEL=";
    }
    else if (page.contains ("Follow"))
    {
        line1 = "   KEY FOLLOW";
        line2 = page.startsWith ("dcw") ? " WAVE  RANGE=" : " AMP   RANGE=";
    }
    else if (page == "detune")
    {
        line1 = "DETUNE ( ) OCT=";
        line2 = "NOTE=    FINE=";
    }
    else if (page == "bendRange")
    {
        line1 = "   BEND RANGE";
        line2 = "    RANGE=";
    }
    else if (page == "portaTime")
    {
        line1 = "   PORTAMENTO";
        line2 = "     TIME=";
    }
    else if (page == "transpose")
    {
        line1 = " KEY TRANSPOSE";
        line2 = "     KEY=";
    }
    else if (page == "toneMix")
    {
        line1 = "TONE MIX LEVEL=";
        line2 = yup::String (mixBank == 0 ? "PRESET" : mixBank == 1 ? "INTERNAL"
                                                                    : "CARTRIDGE")
              + " NO." + number (mixTone);
    }
    else if (page == "midi")
    {
        line1 = "  MIDI  CH=";
        line2 = "PROG CHANGE=";
    }

    line1 = line1.paddedRight (' ', 16).substring (0, 16);
    line2 = line2.paddedRight (' ', 16).substring (0, 16);

    if (! isOn ("power") || message.isNotEmpty() || writing || (touchedTicks > 0 && isPerforming()))
        return;

    for (const auto& shown : getFields())
    {
        auto& target = shown.row == 0 ? line1 : line2;
        target = target.replaceSection (shown.column, shown.width, getFieldText (shown));
    }
}

void CeezyPanel::refresh()
{
    const auto on = isOn ("power");
    const auto fields = getFields();

    yup::String line1, line2;
    getLines (line1, line2);

    field = yup::jlimit (0, yup::jmax (0, static_cast<int> (fields.size()) - 1), field);

    const auto hasCursor = on && ! writing && message.isEmpty() && ! fields.empty() && ! (touchedTicks > 0 && isPerforming());
    const auto& tree = info;
    auto transaction = info.beginTransaction();

    if (const auto characters = line1 + line2; characters != shownCharacters)
    {
        yup::Array<yup::var> cells;

        for (int index = 0; index < characters.length(); ++index)
            cells.add (characters.substring (index, index + 1));

        shownCharacters = characters;
        transaction.setProperty ("lcd", cells);
    }

    // The cursor is under the last digit of the value it is on
    setChanged (transaction, tree, "cursorColumn", hasCursor ? fields[static_cast<size_t> (field)].column + fields[static_cast<size_t> (field)].width - 1 : -1);
    setChanged (transaction, tree, "cursorRow", hasCursor ? fields[static_cast<size_t> (field)].row : 0);

    setChanged (transaction, tree, "page", on && ! writing ? page : yup::String());
    setChanged (transaction, tree, "bank", on ? yup::String (bankNames[writing ? writeBank : bank]) : yup::String());
    setChanged (transaction, tree, "toneLed", on && ! writing ? tone % 8 : -1);
    setChanged (transaction, tree, "select", on && select);
    setChanged (transaction, tree, "compare", on && edited);
    setChanged (transaction, tree, "write", on && writing);
    setChanged (transaction, tree, "initialize", on && initializing);
}

//==============================================================================

void CeezyPanel::save (yup::DataTree& state) const
{
    auto transaction = state.beginTransaction();

    transaction.setProperty ("panelBank", bank);
    transaction.setProperty ("panelTone", tone);
    transaction.setProperty ("panelEdited", edited);
    transaction.setProperty ("panelOriginal", toText (original));
    transaction.setProperty ("panelMixBank", mixBank);
    transaction.setProperty ("panelMixTone", mixTone);
    transaction.setProperty ("panelMixLevel", mixLevel);
    transaction.setProperty ("panelProgramChange", programChangeEnabled);
    transaction.setProperty ("panelPerform", isPerforming());

    for (int index = 0; index < 16; ++index)
    {
        transaction.setProperty ("panelInternal" + yup::String (index), toText (internal[static_cast<size_t> (index)]));
        transaction.setProperty ("panelCartridge" + yup::String (index), toText (cartridge[static_cast<size_t> (index)]));
    }
}

void CeezyPanel::load (const yup::DataTree& state)
{
    const auto readNumber = [&state] (const char* name, int fallback, int maximum)
    {
        return state.hasProperty (name) ? yup::jlimit (0, maximum, static_cast<int> (state.getProperty (name))) : fallback;
    };

    // A memory written by another version of the patch, with other parameters, is left as it is
    const auto readTone = [&state] (const yup::String& name, Tone& target)
    {
        if (! state.hasProperty (name))
            return;

        auto values = yup::StringArray::fromTokens (state.getProperty (name).toString(), " ", "");
        values.removeEmptyStrings();

        if (values.size() != getToneParameterIDs().size())
            return;

        for (int index = 0; index < values.size(); ++index)
            target[static_cast<size_t> (index)] = values[index].getFloatValue();
    };

    bank = readNumber ("panelBank", bank, 2);
    tone = readNumber ("panelTone", tone, 15);
    mixBank = readNumber ("panelMixBank", mixBank, 2);
    mixTone = readNumber ("panelMixTone", mixTone, 15);
    mixLevel = yup::jmax (1, readNumber ("panelMixLevel", mixLevel, 9));
    edited = readNumber ("panelEdited", edited ? 1 : 0, 1) != 0;
    programChangeEnabled = readNumber ("panelProgramChange", programChangeEnabled ? 1 : 0, 1) != 0;

    for (int index = 0; index < 16; ++index)
    {
        readTone ("panelInternal" + yup::String (index), internal[static_cast<size_t> (index)]);
        readTone ("panelCartridge" + yup::String (index), cartridge[static_cast<size_t> (index)]);
    }

    original = getMemory (bank)[static_cast<size_t> (tone)];
    readTone ("panelOriginal", original);

    info.beginTransaction().setProperty ("perform", readNumber ("panelPerform", isPerforming() ? 1 : 0, 1) != 0);
    seen = capture();

    select = tone >= 8;
    comparing = false;
    writing = false;
    initializing = false;
    page = isOn ("toneMix") ? "toneMix" : "";

    refresh();
}

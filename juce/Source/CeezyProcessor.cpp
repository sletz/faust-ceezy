#include "CeezyProcessor.h"
#include "CeezyEditor.h"
#include "CeezyEngine.h"

#include <cmath>
#include <limits>

namespace
{
juce::NormalisableRange<float> rangeOf (const ceezy::ParamInfo& p)
{
    return { p.min, p.max, p.step > 0 ? p.step : 0.0f };
}

// The text of a value, as the display of the panel shows it (ceezy-panel.js valueText()).
juce::String textOf (const ceezy::ParamInfo& p, float v)
{
    if (p.kind == ceezy::Kind::boolean)
        return v > 0.5f ? "ON" : "OFF";
    if (p.kind == ceezy::Kind::choice)
    {
        const int i = juce::roundToInt (v);
        return juce::isPositiveAndBelow (i, p.numItems) ? juce::String (p.items[i]).toUpperCase() : juce::String (i);
    }
    const juce::String id (p.id);
    if (id == "pitchBend" || id == "volume")
        return juce::String (juce::roundToInt (v * 99));
    return juce::String (juce::roundToInt (v));
}

juce::String memoryLetter (int bank) { return bank == 0 ? "P" : bank == 1 ? "I" : "C"; }
} // namespace

//==============================================================================
CeezyProcessor::CeezyProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      engine (std::make_unique<ceezy::Engine>()),
      mixEngine (std::make_unique<ceezy::Engine>())
{
    jassert (engine->complete());
    toneSlot.fill (-1);
    for (int k = 0; k < ceezy::numToneParams; ++k)
        toneSlot[size_t (ceezy::toneParams[k])] = k;
    for (int i = 0; i < ceezy::numParams; ++i)
    {
        const auto& info = ceezy::params[i];
        auto* param = new juce::AudioParameterFloat (
            juce::ParameterID { info.id, 1 }, juce::String (info.name),
            rangeOf (info), info.init,
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction ([&info] (float v, int) { return textOf (info, v); })
                .withAutomatable (info.automatable));
        addParameter (param);
        param->addListener (this);
        params[size_t (i)] = param;
    }
    last.fill (std::numeric_limits<float>::quiet_NaN());
    mixLast.fill (std::numeric_limits<float>::quiet_NaN());
    volumeIndex = ceezy::paramIndex ("volume");
    toneMixIndex = ceezy::paramIndex ("toneMix");
    powerIndex = ceezy::paramIndex ("power");
    midiChannelIndex = ceezy::paramIndex ("midiChannel");

    // The memories: the presets, the internal tones, a cartridge of initial tones.
    for (int t = 0; t < 16; ++t)
    {
        auto& p = memories[0][size_t (t)];
        auto& n = memories[1][size_t (t)];
        auto& c = memories[2][size_t (t)];
        p.name = ceezy::presetTones[t].name;
        n.name = ceezy::internalTones[t].name;
        c.name = "INITIAL TONE";
        for (int k = 0; k < ceezy::numToneParams; ++k)
        {
            p.values[size_t (k)] = ceezy::presetTones[t].values[k];
            n.values[size_t (k)] = ceezy::internalTones[t].values[k];
            c.values[size_t (k)] = ceezy::params[ceezy::toneParams[k]].init;
        }
    }
    recall (0, 0);
    updateMix();
    syncParameters();
}

CeezyProcessor::~CeezyProcessor()
{
    cancelPendingUpdate();
    for (auto* p : params)
        p->removeListener (this);
}

float CeezyProcessor::value (int index) const
{
    auto* p = params[size_t (index)];
    return p->convertFrom0to1 (p->getValue());
}

float CeezyProcessor::value (const char* id) const
{
    const int i = ceezy::paramIndex (id);
    return i >= 0 ? value (i) : 0.0f;
}

void CeezyProcessor::setValue (int index, float v, bool touch)
{
    auto* p = params[size_t (index)];
    const float snapped = p->convertFrom0to1 (p->convertTo0to1 (v));
    if (touch)
        touched = { index, {}, juce::Time::getMillisecondCounter() + 1500 };
    if (snapped != value (index))
        p->setValueNotifyingHost (p->convertTo0to1 (snapped));
}

void CeezyProcessor::setValue (const char* id, float v, bool touch)
{
    if (const int i = ceezy::paramIndex (id); i >= 0)
        setValue (i, v, touch);
}

//==============================================================================
// The panel (web/ceezy-panel.js, after reference/ceezy/source/CeezyPanel.cpp).

void CeezyProcessor::recall (int b, int t)
{
    bank = juce::jlimit (0, 2, b);
    tone = juce::jlimit (0, 15, t);
    const auto& m = memories[size_t (bank)][size_t (tone)];
    loading = true;
    for (int k = 0; k < ceezy::numToneParams; ++k)
        setValue (ceezy::toneParams[k], m.values[size_t (k)]);
    setValue ("vibratoOn", value ("vibratoDepth") > 0 ? 1.0f : 0.0f);
    loading = false;
    edited = false;
    touched = {};
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
}

bool CeezyProcessor::write (int b, int t)
{
    if (b == 0)
    {
        say ("PRESETS ARE READ ONLY");
        return false;
    }
    auto& m = memories[size_t (b)][size_t (t)];
    if (m.name == "INITIAL TONE")
        m.name = "TONE " + memoryLetter (b) + juce::String (t + 1);
    for (int k = 0; k < ceezy::numToneParams; ++k)
        m.values[size_t (k)] = value (ceezy::toneParams[k]);
    bank = b;
    tone = t;
    edited = false;
    say ("WRITTEN TO " + juce::String (ceezy::bankNames[b]).substring (0, 5) + " " + juce::String (t + 1));
    if (mix[0] == b && mix[1] == t)
        updateMix();
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
    return true;
}

void CeezyProcessor::rename (const juce::String& name)
{
    if (bank == 0)
        return;
    memories[size_t (bank)][size_t (tone)].name = name.toUpperCase().substring (0, 16);
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
}

void CeezyProcessor::makeAdsr (const juce::String& env, int held)
{
    auto g = [&] (const juce::String& k) { return value ((env + k).toRawUTF8()); };
    const int end = juce::roundToInt (g ("End")), sustain = juce::roundToInt (g ("Sustain"));
    if (sustain == 2 && end == 3)
        return;
    const bool holds = sustain > 0 && sustain < end;
    const float level = holds ? g ("Level" + juce::String (sustain)) : end > 2 ? g ("Level2") : 0.0f;
    const float release = g ("Rate" + juce::String (holds ? sustain + 1 : end));
    const auto heldId = held >= 0 ? juce::String (ceezy::params[held].id) : juce::String();
    if (heldId != env + "Level2")
        setValue ((env + "Level2").toRawUTF8(), level);
    if (heldId != env + "Rate3")
        setValue ((env + "Rate3").toRawUTF8(), release);
    setValue ((env + "End").toRawUTF8(), 3);
    setValue ((env + "Sustain").toRawUTF8(), 2);
}

void CeezyProcessor::say (const juce::String& text)
{
    message = { -1, text, juce::Time::getMillisecondCounter() + 1500 };
}

void CeezyProcessor::setMix (int b, int t, int level)
{
    mix = { juce::jlimit (0, 2, b), juce::jlimit (0, 15, t), juce::jlimit (1, 9, level) };
    updateMix();
}

// CeezyPlugin::updateMixEngine(): the second tone's values; its volume set by
// the level (CeezyPanel::getMixLevel()), the rest the first tone's.
void CeezyProcessor::updateMix()
{
    const auto& m = memories[size_t (mix[0])][size_t (mix[1])];
    for (int k = 0; k < ceezy::numToneParams; ++k)
        mixValues[size_t (k)] = m.values[size_t (k)];
    mixGain = std::pow (2.0f, -0.407f * float (9 - mix[2]));
}

std::array<juce::String, 2> CeezyProcessor::lcd() const
{
    const auto now = juce::Time::getMillisecondCounter();
    auto pad = [] (const juce::String& s) { return s.substring (0, 16).paddedRight (' ', 16); };
    auto center = [&] (const juce::String& s) { return pad (juce::String::repeatedString (" ", juce::jmax (0, (16 - s.length()) / 2)) + s); };
    const auto label = juce::String (ceezy::bankNames[bank]) + " NO." + juce::String (tone + 1).paddedLeft (' ', 2);
    if (value (powerIndex) < 0.5f)
        return { pad (""), pad ("") };
    if (message.text.isNotEmpty() && now < message.until)
        return { center (message.text), center (label) };
    if (touched.index >= 0 && now < touched.until)
        return { center (juce::String (ceezy::params[touched.index].name).toUpperCase()),
                 center (valueText (touched.index, value (touched.index))) };
    if (value (toneMixIndex) > 0.5f)
        return { pad ("TONE MIX LEVEL=" + juce::String (mix[2])),
                 pad (juce::String (ceezy::bankNames[mix[0]]).substring (0, 6) + " NO." + juce::String (mix[1] + 1).paddedLeft (' ', 2)) };
    return { center (memories[size_t (bank)][size_t (tone)].name + (edited ? "*" : "")), center (label) };
}

juce::String CeezyProcessor::valueText (int index, float v) const
{
    return textOf (ceezy::params[index], v);
}

//==============================================================================
bool CeezyProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void CeezyProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    load.reset (sampleRate, samplesPerBlock);
    engine->prepare (int (sampleRate));
    mixEngine->prepare (int (sampleRate));
    keyboard.reset();
}

// Host parameters to the two engines, those that moved since the last block.
void CeezyProcessor::syncParameters()
{
    const float gain = std::sqrt (mixGain.load());
    for (int i = 0; i < ceezy::numParams; ++i)
    {
        const float v = static_cast<juce::AudioParameterFloat*> (params[size_t (i)])->get();
        if (v != last[size_t (i)])
        {
            engine->set (i, v);
            last[size_t (i)] = v;
        }
        const int slot = toneSlot[size_t (i)];
        const float m = slot >= 0 ? mixValues[size_t (slot)].load() : i == volumeIndex ? v * gain : v;
        if (m != mixLast[size_t (i)])
        {
            mixEngine->set (i, m);
            mixLast[size_t (i)] = m;
        }
    }
}

void CeezyProcessor::render (juce::AudioBuffer<float>& buffer, int start, int end, bool mixing)
{
    const int channels = buffer.getNumChannels();
    float blockPeak = 0.0f;
    int active = 0;
    for (int pos = start; pos < end;)
    {
        const int n = std::min (ceezy::Engine::blockSize, end - pos);
        active = engine->compute (n, left.data(), right.data()).active;
        if (mixing)
        {
            active += mixEngine->compute (n, mixLeft.data(), mixRight.data()).active;
            for (int i = 0; i < n; ++i)
            {
                left[size_t (i)] += mixLeft[size_t (i)];
                right[size_t (i)] += mixRight[size_t (i)];
            }
        }
        for (int i = 0; i < n; ++i)
            blockPeak = std::max ({ blockPeak, std::abs (left[size_t (i)]), std::abs (right[size_t (i)]) });
        if (channels >= 2)
        {
            buffer.copyFrom (0, pos, left.data(), n);
            buffer.copyFrom (1, pos, right.data(), n);
        }
        else if (channels == 1)
        {
            buffer.copyFrom (0, pos, left.data(), n, 0.5f);
            buffer.addFrom (0, pos, right.data(), n, 0.5f);
        }
        pos += n;
    }
    activeVoices = active;
    float previous = peak.load();
    while (blockPeak > previous && ! peak.compare_exchange_weak (previous, blockPeak)) {}
}

void CeezyProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    juce::AudioProcessLoadMeasurer::ScopedTimer timer (load, n);
    for (int c = 2; c < buffer.getNumChannels(); ++c)
        buffer.clear (c, 0, n);

    keyboard.processNextMidiBuffer (midi, 0, n, true);
    if (panicRequested.exchange (false))
    {
        engine->panic();
        mixEngine->panic();
    }
    syncParameters();
    // The second tone plays, and gets the MIDI messages, only while Tone Mix is on
    // (CeezyPlugin::processBlock).
    const bool mixing = engine->get (toneMixIndex) > 0.5f && engine->get (powerIndex) > 0.5f;

    // MIDI at its sample: render up to each event, then apply it.
    int pos = 0;
    for (const auto meta : midi)
    {
        const int at = juce::jlimit (0, n, meta.samplePosition);
        if (at > pos)
        {
            render (buffer, pos, at, mixing);
            pos = at;
        }
        if (meta.numBytes >= 2 && (meta.data[0] & 0xf0) == 0xc0)
        {
            // Program change on the channel of the panel: a tone, recalled on the message thread.
            if ((meta.data[0] & 0x0f) + 1 == juce::roundToInt (engine->get (midiChannelIndex)))
            {
                pendingProgram = meta.data[1];
                triggerAsyncUpdate();
            }
            continue;
        }
        engine->midi (meta.data, meta.numBytes);
        if (mixing)
            mixEngine->midi (meta.data, meta.numBytes);
    }
    if (pos < n)
        render (buffer, pos, n, mixing);
    midi.clear();
}

//==============================================================================
void CeezyProcessor::setCurrentProgram (int index)
{
    if (juce::isPositiveAndBelow (index, 48))
        recall (index / 16, index % 16);
}

const juce::String CeezyProcessor::getProgramName (int index)
{
    if (! juce::isPositiveAndBelow (index, 48))
        return {};
    return memoryLetter (index / 16) + juce::String (index % 16 + 1).paddedLeft ('0', 2) + " "
         + memories[size_t (index / 16)][size_t (index % 16)].name;
}

// CeezyPanel::programChanged(): 0 to 15 the presets, 16 to 31 the internal memory, 32 to 47 the cartridge.
void CeezyProcessor::handleAsyncUpdate()
{
    const int program = pendingProgram.exchange (-1);
    if (program >= 0 && program < 48 && value (powerIndex) > 0.5f)
        recall (program / 16, program % 16);
}

void CeezyProcessor::parameterValueChanged (int index, float)
{
    if (! loading && juce::isPositiveAndBelow (index, ceezy::numParams) && toneSlot[size_t (index)] >= 0)
        edited = true;
}

void CeezyProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement xml ("CEEZY");
    xml.setAttribute ("bank", bank);
    xml.setAttribute ("tone", tone);
    xml.setAttribute ("edited", edited.load());
    xml.setAttribute ("mixBank", mix[0]);
    xml.setAttribute ("mixTone", mix[1]);
    xml.setAttribute ("mixLevel", mix[2]);
    for (int i = 0; i < ceezy::numParams; ++i)
    {
        auto* e = xml.createNewChildElement ("P");
        e->setAttribute ("id", ceezy::params[i].id);
        e->setAttribute ("v", double (value (i)));
    }
    for (int b = 1; b < 3; ++b)
        for (int t = 0; t < 16; ++t)
        {
            const auto& m = memories[size_t (b)][size_t (t)];
            auto* e = xml.createNewChildElement ("MEMORY");
            e->setAttribute ("bank", b);
            e->setAttribute ("tone", t);
            e->setAttribute ("name", m.name);
            juce::StringArray values;
            for (const float v : m.values)
                values.add (juce::String (v));
            e->setAttribute ("values", values.joinIntoString (" "));
        }
    copyXmlToBinary (xml, dest);
}

void CeezyProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("CEEZY"))
        return;
    for (auto* e : xml->getChildWithTagNameIterator ("MEMORY"))
    {
        const int b = e->getIntAttribute ("bank"), t = e->getIntAttribute ("tone");
        juce::StringArray values;
        values.addTokens (e->getStringAttribute ("values"), " ", "");
        if (b < 1 || b > 2 || t < 0 || t > 15 || values.size() != ceezy::numToneParams)
            continue;
        auto& m = memories[size_t (b)][size_t (t)];
        m.name = e->getStringAttribute ("name", m.name);
        for (int k = 0; k < ceezy::numToneParams; ++k)
            m.values[size_t (k)] = values[k].getFloatValue();
    }
    loading = true;
    for (int i = 0; i < ceezy::numParams; ++i)
    {
        float v = ceezy::params[i].init;
        for (auto* e : xml->getChildWithTagNameIterator ("P"))
            if (e->getStringAttribute ("id") == ceezy::params[i].id)
                v = float (e->getDoubleAttribute ("v", v));
        setValue (i, v);
    }
    loading = false;
    bank = juce::jlimit (0, 2, xml->getIntAttribute ("bank", 0));
    tone = juce::jlimit (0, 15, xml->getIntAttribute ("tone", 0));
    edited = xml->getBoolAttribute ("edited", false);
    setMix (xml->getIntAttribute ("mixBank", 0), xml->getIntAttribute ("mixTone", 4), xml->getIntAttribute ("mixLevel", 9));
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
}

juce::AudioProcessorEditor* CeezyProcessor::createEditor()
{
    return new CeezyEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CeezyProcessor();
}

#include "CeezyEditor.h"

#include <cmath>
#include <functional>
#include <limits>
#include <vector>

namespace ceezy
{
//==============================================================================
// The colours of the web page (web/style.css).
namespace colours
{
const juce::Colour page { 0xff0f1117 }, bar { 0xff16181f }, barLine { 0xff262a36 };
const juce::Colour shell { 0xff2b3247 }, shellTop { 0xff353d56 }, plate { 0xff323a52 };
const juce::Colour ink { 0xffd9dce6 }, dim { 0xff8d93a8 }, heading { 0xffe6c14a };
const juce::Colour led { 0xffff4d3a }, ledOff { 0xff3a1a18 }, ivory { 0xffece6d6 };
const juce::Colour lcd { 0xffb7c4a3 }, lcdInk { 0xff1d2418 }, field { 0xff1b1f2c }, fieldLine { 0xff3a4054 };
const juce::Colour button { 0xff262a36 }, curve { 0xff11131a };
} // namespace colours

static juce::Font font (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
}

static juce::Font mono (float size, bool bold = false)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), size, bold ? juce::Font::bold : juce::Font::plain));
}

static void caption (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> r, juce::Colour c = colours::ink)
{
    g.setColour (c);
    g.setFont (font (9.5f, true));
    g.drawFittedText (text.toUpperCase(), r, juce::Justification::centred, 1, 0.8f);
}

static const ParamInfo& info (int index) { return params[index]; }

//==============================================================================
class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        setColour (juce::ComboBox::backgroundColourId, colours::field);
        setColour (juce::ComboBox::textColourId, colours::ink);
        setColour (juce::ComboBox::outlineColourId, colours::fieldLine);
        setColour (juce::ComboBox::arrowColourId, colours::dim);
        setColour (juce::PopupMenu::backgroundColourId, colours::field);
        setColour (juce::PopupMenu::textColourId, colours::ink);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::heading);
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colour (0xff222222));
        setColour (juce::TextButton::buttonColourId, colours::button);
        setColour (juce::TextButton::buttonOnColourId, colours::heading);
        setColour (juce::TextButton::textColourOffId, colours::ink);
        setColour (juce::TextButton::textColourOnId, juce::Colour (0xff222222));
        setColour (juce::Slider::backgroundColourId, colours::field);
        setColour (juce::Slider::trackColourId, colours::heading.withAlpha (0.25f));
        setColour (juce::Slider::textBoxTextColourId, colours::ink);
        setColour (juce::Slider::textBoxOutlineColourId, colours::fieldLine);
        setColour (juce::TextEditor::backgroundColourId, colours::field);
        setColour (juce::TextEditor::textColourId, colours::ink);
        setColour (juce::TextEditor::highlightColourId, colours::heading.withAlpha (0.4f));
        setColour (juce::Label::textColourId, colours::ink);
        setColour (juce::AlertWindow::backgroundColourId, colours::shell);
        setColour (juce::AlertWindow::textColourId, colours::ink);
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return font (11.0f); }
    juce::Font getPopupMenuFont() override { return font (12.0f); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return font (11.0f); }
    juce::Font getLabelFont (juce::Label&) override { return font (11.0f); }
    juce::Font getSliderPopupFont (juce::Slider&) override { return font (11.0f); }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&) override
    {
        const auto r = juce::Rectangle<float> (0, 0, float (w), float (h)).reduced (0.5f);
        g.setColour (colours::field);
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (colours::fieldLine);
        g.drawRoundedRectangle (r, 3.0f, 1.0f);
        juce::Path arrow;
        const float x = float (w) - 8.0f, y = float (h) * 0.5f;
        arrow.addTriangle (x - 3.0f, y - 1.5f, x + 3.0f, y - 1.5f, x, y + 2.0f);
        g.setColour (colours::dim);
        g.fillPath (arrow);
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (2, 0, box.getWidth() - 14, box.getHeight());
        label.setFont (getComboBoxFont (box));
    }
};

//==============================================================================
// A control bound to a host parameter; refresh() repaints it when the value moved.
class Bound : public juce::Component
{
public:
    Bound (CeezyProcessor& p, int i) : proc (p), index (i) { setWantsKeyboardFocus (false); }

    virtual void refresh()
    {
        const float v = proc.value (index);
        if (v != shown)
        {
            shown = v;
            repaint();
        }
    }

    void rebind (int i)
    {
        index = i;
        shown = std::numeric_limits<float>::quiet_NaN();
        refresh();
    }

    int parameterIndex() const { return index; }

protected:
    CeezyProcessor& proc;
    int index;
    float shown = std::numeric_limits<float>::quiet_NaN();
    float dragged = 0.0f;
    int lastY = 0;
    std::function<void()> onStart;

    float range() const { return info (index).max - info (index).min; }
    float step() const { return info (index).step > 0 ? info (index).step : range() / 100.0f; }

    // Dragging up raises the value (down when `reversed`), 150 pixels the range.
    void startDrag (const juce::MouseEvent& e)
    {
        if (onStart)
            onStart();
        proc.beginEdit (index);
        dragged = proc.value (index);
        lastY = e.getPosition().y;
    }

    void drag (const juce::MouseEvent& e, float pixels, bool reversed)
    {
        const float dy = float (lastY - e.getPosition().y) * (reversed ? -1.0f : 1.0f);
        lastY = e.getPosition().y;
        dragged = juce::jlimit (info (index).min, info (index).max,
                                dragged + dy / pixels * range() * (e.mods.isShiftDown() ? 0.1f : 1.0f));
        proc.setValue (index, dragged, true);
    }

    void wheel (const juce::MouseWheelDetails& w, bool reversed)
    {
        if (w.deltaY == 0)
            return;
        if (onStart)
            onStart();
        const float s = (w.deltaY > 0 ? step() : -step()) * (reversed ? -1.0f : 1.0f);
        proc.setValue (index, proc.value (index) + s, true);
    }

    void reset()
    {
        if (onStart)
            onStart();
        proc.setValue (index, info (index).init, true);
    }
};

class Refreshable
{
public:
    virtual ~Refreshable() = default;
    virtual void refresh() = 0;
};

//==============================================================================
class Knob : public Bound
{
public:
    Knob (CeezyProcessor& p, const char* id, juce::String cap, std::function<juce::String (float)> s = {})
        : Bound (p, paramIndex (id)), text (std::move (cap)), shortText (std::move (s))
    {
        setSize (48, 66);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& p = info (index);
        const float v = proc.value (index);
        const float cx = float (getWidth()) * 0.5f, cy = 20.0f;
        g.setColour (juce::Colour (0xff0d0e12));
        g.fillEllipse (cx - 17, cy - 17, 34, 34);
        juce::Path arc;
        arc.addCentredArc (cx, cy, 18.5f, 18.5f, 0, -2.356f, 2.356f, true);
        g.setColour (juce::Colour (0xff555b6e));
        g.strokePath (arc, juce::PathStrokeType (1.5f));
        juce::ColourGradient body (juce::Colour (0xff4a4d57), cx - 5, cy - 6, juce::Colour (0xff101114), cx + 10, cy + 12, true);
        g.setGradientFill (body);
        g.fillEllipse (cx - 14, cy - 14, 28, 28);
        const float a = (-135.0f + 270.0f * (v - p.min) / (p.max - p.min)) * juce::MathConstants<float>::pi / 180.0f;
        g.setColour (juce::Colour (0xfff2f2f2));
        g.drawLine (cx, cy, cx + 12.0f * std::sin (a), cy - 12.0f * std::cos (a), 2.2f);
        caption (g, text, { 0, 40, getWidth(), 12 });
        g.setColour (colours::dim);
        g.setFont (font (9.0f));
        g.drawFittedText (shortText ? shortText (v) : proc.valueText (index, v), { 0, 53, getWidth(), 12 },
                          juce::Justification::centred, 1, 0.8f);
    }

    void mouseDown (const juce::MouseEvent& e) override { startDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override { drag (e, 150.0f, false); }
    void mouseUp (const juce::MouseEvent&) override { proc.endEdit (index); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { wheel (w, false); }
    void mouseDoubleClick (const juce::MouseEvent&) override { reset(); }

private:
    juce::String text;
    std::function<juce::String (float)> shortText;
};

// A slider of the envelopes: rates read downwards on the panel (`reversed`),
// levels upwards; moving one makes its envelope an ADSR (makeAdsr()).
class Fader : public Bound
{
public:
    Fader (CeezyProcessor& p, const juce::String& id, juce::String cap, bool rev)
        : Bound (p, paramIndex (id.toRawUTF8())), text (std::move (cap)), reversed (rev)
    {
        const auto env = id.substring (0, 4);
        onStart = [this, env] { proc.makeAdsr (env, index); };
        setSize (24, 104);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& p = info (index);
        const float f = (proc.value (index) - p.min) / (p.max - p.min);
        const float x = float (getWidth()) * 0.5f;
        g.setColour (juce::Colour (0xff08080a));
        g.fillRoundedRectangle (x - 3, 0, 6, 88, 3);
        const float top = (reversed ? f : 1 - f) * 77.0f;
        juce::ColourGradient cap (juce::Colour (0xfff3efe2), x, top, juce::Colour (0xffcfc8b4), x, top + 11, false);
        g.setGradientFill (cap);
        g.fillRoundedRectangle (x - 11, top, 22, 11, 2);
        caption (g, text, { 0, 91, getWidth(), 12 });
    }

    void mouseDown (const juce::MouseEvent& e) override { startDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override { drag (e, 90.0f, reversed); }
    void mouseUp (const juce::MouseEvent&) override { proc.endEdit (index); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { wheel (w, reversed); }
    void mouseDoubleClick (const juce::MouseEvent&) override { reset(); }

private:
    juce::String text;
    bool reversed;
};

// A key of the panel with its caption and LED: a switch of a parameter, or an action.
class Toggle : public Bound
{
public:
    Toggle (CeezyProcessor& p, const char* id, juce::String cap, std::function<void()> press = {})
        : Bound (p, paramIndex (id)), text (std::move (cap)), onPress (std::move (press))
    {
        setSize (44, 44);
    }

    void paint (juce::Graphics& g) override
    {
        caption (g, text, { 0, 0, getWidth(), 12 });
        const bool on = proc.value (index) > 0.5f;
        const float x = float (getWidth()) * 0.5f;
        g.setColour (on ? colours::led : colours::ledOff);
        g.fillEllipse (x - 3, 14, 6, 6);
        juce::ColourGradient body (juce::Colour (0xff2a2d36), x, 23, juce::Colour (0xff15171c), x, 43, false);
        g.setGradientFill (body);
        g.fillRoundedRectangle (x - 17, 23, 34, 20, 3);
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        if (onPress)
            onPress();
        else
            proc.setValue (index, proc.value (index) > 0.5f ? 0.0f : 1.0f, true);
    }

private:
    juce::String text;
    std::function<void()> onPress;
};

class PushKey : public juce::Component, public Refreshable
{
public:
    enum class Tint { dark, light, red };

    PushKey (juce::String cap, std::function<void()> act, Tint t = Tint::dark, std::function<bool()> ledOn = {})
        : text (std::move (cap)), action (std::move (act)), tint (t), led (std::move (ledOn))
    {
        setName (text);
        setSize (52, 44);
    }

    void refresh() override
    {
        if (led && led() != lit)
        {
            lit = ! lit;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        caption (g, text, { 0, 0, getWidth(), 12 });
        const float x = float (getWidth()) * 0.5f;
        if (led)
        {
            g.setColour (led() ? colours::led : colours::ledOff);
            g.fillEllipse (x - 3, 14, 6, 6);
        }
        const auto top = tint == Tint::light ? juce::Colour (0xfff3efe2) : tint == Tint::red ? juce::Colour (0xffe2584f) : juce::Colour (0xff2a2d36);
        const auto bottom = tint == Tint::light ? juce::Colour (0xffd2cbb7) : tint == Tint::red ? juce::Colour (0xffa8302a) : juce::Colour (0xff15171c);
        g.setGradientFill (juce::ColourGradient (top, x, 23, bottom, x, 43, false));
        g.fillRoundedRectangle (x - 17, 23, 34, 20, 3);
    }

    void mouseDown (const juce::MouseEvent&) override { click(); }
    void click() { action(); }

private:
    juce::String text;
    std::function<void()> action;
    Tint tint;
    std::function<bool()> led;
    bool lit = false;
};

class Lcd : public juce::Component, public Refreshable
{
public:
    explicit Lcd (CeezyProcessor& p) : proc (p) { setSize (290, 66); }

    void refresh() override
    {
        const auto now = proc.lcd();
        if (now != lines)
        {
            lines = now;
            repaint();
        }
    }

    juce::String text() const { return lines[0] + "\n" + lines[1]; }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff0b0b0d));
        g.fillRoundedRectangle (r, 4);
        caption (g, "DIGITAL SYNTHESIZER", { 0, 3, getWidth(), 11 }, colours::dim);
        const auto screen = r.reduced (6).withTrimmedTop (12);
        g.setColour (colours::lcd);
        g.fillRoundedRectangle (screen, 2);
        g.setColour (colours::lcdInk);
        g.setFont (mono (18.0f, true));
        g.drawText (lines[0], screen.withHeight (screen.getHeight() * 0.5f).toNearestInt(), juce::Justification::centred);
        g.drawText (lines[1], screen.withTrimmedTop (screen.getHeight() * 0.5f).toNearestInt(), juce::Justification::centred);
    }

private:
    CeezyProcessor& proc;
    std::array<juce::String, 2> lines;
};

// The 16 tone buttons of the memory in use.
class ToneButtons : public juce::Component, public Refreshable
{
public:
    explicit ToneButtons (CeezyProcessor& p) : proc (p) { setSize (288, 40); }

    void refresh() override
    {
        if (proc.currentTone() != shown)
        {
            shown = proc.currentTone();
            repaint();
        }
    }

    juce::Rectangle<float> cell (int i) const { return { float (i % 8) * 36.0f, float (i / 8) * 22.0f, 32.0f, 18.0f }; }

    void paint (juce::Graphics& g) override
    {
        for (int i = 0; i < 16; ++i)
        {
            const auto r = cell (i);
            const bool current = i == proc.currentTone();
            g.setGradientFill (juce::ColourGradient (current ? juce::Colour (0xffffd75a) : juce::Colour (0xfff3efe2), r.getX(), r.getY(),
                                                     current ? juce::Colour (0xffd9a93a) : juce::Colour (0xffd2cbb7), r.getX(), r.getBottom(), false));
            g.fillRoundedRectangle (r, 3);
            g.setColour (juce::Colour (0xff222222));
            g.setFont (font (10.0f, current));
            g.drawText (juce::String (i + 1), r, juce::Justification::centred);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < 16; ++i)
            if (cell (i).contains (e.position))
                proc.recall (proc.currentBank(), i);
    }

private:
    CeezyProcessor& proc;
    int shown = -1;
};

class PowerSwitch : public Bound
{
public:
    explicit PowerSwitch (CeezyProcessor& p) : Bound (p, paramIndex ("power")) { setSize (44, 20); }

    void paint (juce::Graphics& g) override
    {
        const bool on = proc.value (index) > 0.5f;
        g.setColour (juce::Colour (0xff111111));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 10);
        g.setColour (on ? juce::Colour (0xffdddddd) : juce::Colour (0xff777777));
        g.fillEllipse (on ? 26.0f : 2.0f, 2, 16, 16);
    }

    void mouseDown (const juce::MouseEvent&) override { proc.setValue (index, proc.value (index) > 0.5f ? 0.0f : 1.0f); }
};

class VolumeSlider : public Bound
{
public:
    explicit VolumeSlider (CeezyProcessor& p) : Bound (p, paramIndex ("volume")) { setSize (72, 14); }

    void paint (juce::Graphics& g) override
    {
        const float f = proc.value (index), w = float (getWidth());
        g.setColour (juce::Colour (0xff111111));
        g.fillRoundedRectangle (0, 5, w, 4, 2);
        g.setColour (colours::heading.withAlpha (0.7f));
        g.fillRoundedRectangle (0, 5, f * w, 4, 2);
        g.setColour (colours::ink);
        g.fillEllipse (f * (w - 12), 1, 12, 12);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        proc.beginEdit (index);
        mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { proc.setValue (index, juce::jlimit (0.0f, 1.0f, e.position.x / float (getWidth())), true); }
    void mouseUp (const juce::MouseEvent&) override { proc.endEdit (index); }
    void mouseDoubleClick (const juce::MouseEvent&) override { reset(); }
};

// The pitch bend wheel of the panel: it springs back to the middle.
class PitchWheel : public Bound
{
public:
    explicit PitchWheel (CeezyProcessor& p) : Bound (p, paramIndex ("pitchBend")) { setSize (26, 90); }

    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colour (0xff111111));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 5);
        const float top = (1.0f - proc.value (index)) * 72.0f;
        for (int y = 0; y < 18; y += 4)
        {
            g.setColour (juce::Colour (0xff333333));
            g.fillRect (2.0f, top + float (y), 22.0f, 2.0f);
            g.setColour (juce::Colour (0xff1c1c1c));
            g.fillRect (2.0f, top + float (y) + 2.0f, 22.0f, 2.0f);
        }
        g.setColour (juce::Colour (0xffdddddd));
        g.fillRect (2.0f, top, 22.0f, 2.0f);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        proc.beginEdit (index);
        mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { proc.setValue (index, 1.0f - juce::jlimit (0.0f, 1.0f, e.position.y / float (getHeight()))); }
    void mouseUp (const juce::MouseEvent&) override
    {
        proc.setValue (index, 0.5f);
        proc.endEdit (index);
    }
};

// A number of the EDIT area: drag, wheel, double-click to type it.
class NumberBox : public Bound
{
public:
    NumberBox (CeezyProcessor& p, int i, std::function<juce::String (float)> s = {}) : Bound (p, i), shortText (std::move (s))
    {
        editor.setJustification (juce::Justification::centred);
        editor.setFont (font (11.0f));
        editor.onReturnKey = [this] { commit(); };
        editor.onFocusLost = [this] { commit(); };
        editor.onEscapeKey = [this] { editor.setVisible (false); };
        addChildComponent (editor);
    }

    void resized() override { editor.setBounds (getLocalBounds()); }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (colours::field);
        g.fillRoundedRectangle (r, 3);
        g.setColour (colours::fieldLine);
        g.drawRoundedRectangle (r, 3, 1);
        g.setColour (colours::ink);
        g.setFont (font (11.0f));
        const float v = proc.value (index);
        g.drawFittedText (shortText ? shortText (v) : proc.valueText (index, v), getLocalBounds().reduced (2, 0),
                          juce::Justification::centred, 1, 0.8f);
    }

    void mouseDown (const juce::MouseEvent& e) override { startDrag (e); }
    void mouseDrag (const juce::MouseEvent& e) override { drag (e, 150.0f, false); }
    void mouseUp (const juce::MouseEvent&) override { proc.endEdit (index); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { wheel (w, false); }
    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        editor.setText (juce::String (juce::roundToInt (proc.value (index))), false);
        editor.setVisible (true);
        editor.grabKeyboardFocus();
        editor.selectAll();
    }

private:
    std::function<juce::String (float)> shortText;
    juce::TextEditor editor;

    void commit()
    {
        if (! editor.isVisible())
            return;
        editor.setVisible (false);
        proc.setValue (index, editor.getText().getFloatValue(), true);
    }
};

// A menu of a parameter: an enum's items, or the values min..max as `text` says.
class Choice : public juce::ComboBox, public Refreshable
{
public:
    Choice (CeezyProcessor& p, int i, std::function<juce::String (int)> t = {}) : proc (p), text (std::move (t)) { bind (i); }

    void bind (int i)
    {
        index = i;
        clear (juce::dontSendNotification);
        const auto& pi = info (index);
        for (int v = int (pi.min); v <= int (pi.max); ++v)
            addItem (text ? text (v) : pi.items ? juce::String (pi.items[v - int (pi.min)]) : juce::String (v), v - int (pi.min) + 1);
        onChange = [this] { proc.setValue (index, float (getSelectedId() - 1) + info (index).min, true); };
        shown = std::numeric_limits<float>::quiet_NaN();
        refresh();
    }

    void refresh() override
    {
        const float v = proc.value (index);
        if (v != shown)
        {
            shown = v;
            setSelectedId (juce::roundToInt (v - info (index).min) + 1, juce::dontSendNotification);
        }
    }

private:
    CeezyProcessor& proc;
    std::function<juce::String (int)> text;
    int index = 0;
    float shown = 0;
};

// The curve of an envelope as times and levels (app.js drawCurve()).
class EnvelopeCurve : public juce::Component, public Refreshable
{
public:
    explicit EnvelopeCurve (CeezyProcessor& p) : proc (p) { setSize (360, 92); }

    void show (const juce::String& e)
    {
        env = e;
        repaint();
    }

    void refresh() override
    {
        std::array<float, 18> now {};
        for (int s = 0; s < 8; ++s)
        {
            now[size_t (s)] = get ("Rate" + juce::String (s + 1));
            now[size_t (8 + s)] = get ("Level" + juce::String (s + 1));
        }
        now[16] = get ("Sustain");
        now[17] = get ("End");
        if (now != values)
        {
            values = now;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (colours::curve);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 4);
        const auto kind = env.substring (0, 3);
        const int end = juce::roundToInt (get ("End")), sustain = juce::roundToInt (get ("Sustain"));
        // Levels from the bottom to under the legend; times as app.js lays them out.
        const float sx = float (getWidth()) / 520.0f, top = 22.0f, bottom = float (getHeight()) - 6.0f;
        auto scale = [&] (float l) {
            return bottom - (kind == "dco" ? (l < 64 ? l / 16.0f : (l - 60.0f) * 2.0f) / 78.0f : l / 99.0f) * (bottom - top);
        };
        float x = 6.0f;
        juce::Path path;
        path.startNewSubPath (x * sx, scale (0));
        for (int s = 1; s <= end; ++s)
        {
            const float level = s == end ? 0.0f : get ("Level" + juce::String (s));
            x += 10.0f + (99.0f - get ("Rate" + juce::String (s))) * 0.55f;
            path.lineTo (x * sx, scale (level));
            if (s == sustain && s < end)
            {
                g.setColour (colours::heading);
                g.fillEllipse (x * sx - 4, scale (level) - 4, 8, 8);
                x += 24.0f;
                path.lineTo (x * sx, scale (level));
            }
        }
        g.setColour (colours::heading);
        g.strokePath (path, juce::PathStrokeType (2.0f));
        g.setColour (colours::dim);
        g.setFont (font (10.0f));
        g.drawText (env.toUpperCase() + " - " + (kind == "dco" ? "pitch" : kind == "dcw" ? "bend of the wave" : "volume") + ", rates as times",
                    8, 4, getWidth() - 16, 12, juce::Justification::left);
    }

private:
    CeezyProcessor& proc;
    juce::String env { "dca1" };
    std::array<float, 18> values {};

    float get (const juce::String& k) const { return proc.value ((env + k).toRawUTF8()); }
};

//==============================================================================
class Content : public juce::Component, private juce::Timer
{
public:
    explicit Content (CeezyProcessor& p)
        : proc (p), lcd (p), tones (p), power (p), volume (p), wheel (p), curve (p),
          keys (p.keyboard, juce::MidiKeyboardComponent::horizontalKeyboard)
    {
        static const char* const waves[] = { "SAW", "SQR", "PLS", "DBL", "S-P", "RS1", "RS2", "RS3" };
        auto wave = [] (float v) { return juce::String (waves[juce::jlimit (0, 7, juce::roundToInt (v))]); };
        auto wave2 = [] (float v) { return v < 0.5f ? juce::String ("OFF") : juce::String (waves[juce::jlimit (0, 7, juce::roundToInt (v) - 1)]); };
        auto multiple = [] (float v) { return v < 0.5f ? juce::String (juce::CharPointer_UTF8 ("\xc3\x97" "0.5")) : juce::String (juce::CharPointer_UTF8 ("\xc3\x97")) + juce::String (juce::roundToInt (v)); };

        // Side column, display, tone memories
        for (auto* c : std::initializer_list<juce::Component*> { &lcd, &tones, &power, &volume, &wheel, &curve })
            addAndMakeVisible (c);
        refreshers.push_back (&lcd);
        refreshers.push_back (&tones);
        refreshers.push_back (&curve);
        bound.push_back (&power);
        bound.push_back (&volume);
        bound.push_back (&wheel);

        using Tint = PushKey::Tint;
        auto push = [this] (std::unique_ptr<PushKey> k) {
            refreshers.push_back (k.get());
            addAndMakeVisible (*k);
            keysOfPanel.push_back (std::move (k));
        };
        push (std::make_unique<PushKey> ("Preset", [this] { proc.recall (0, proc.currentTone()); }, Tint::dark, [this] { return proc.currentBank() == 0; }));
        push (std::make_unique<PushKey> ("Intern.", [this] { proc.recall (1, proc.currentTone()); }, Tint::dark, [this] { return proc.currentBank() == 1; }));
        push (std::make_unique<PushKey> ("Cartr.", [this] { proc.recall (2, proc.currentTone()); }, Tint::dark, [this] { return proc.currentBank() == 2; }));
        push (std::make_unique<PushKey> (juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x80 Tone")), [this] { proc.recall (proc.currentBank(), (proc.currentTone() + 15) % 16); }, Tint::light));
        push (std::make_unique<PushKey> (juce::String (juce::CharPointer_UTF8 ("Tone \xe2\x96\xb6")), [this] { proc.recall (proc.currentBank(), (proc.currentTone() + 1) % 16); }, Tint::light));
        push (std::make_unique<PushKey> ("Compare", [this] { proc.recall (proc.currentBank(), proc.currentTone()); }, Tint::red));
        push (std::make_unique<PushKey> ("Write", [this] { writeMenu(); }, Tint::red));
        toneMix = add (std::make_unique<Toggle> (proc, "toneMix", "Tone Mix"));

        for (int b = 0; b < 3; ++b)
            mixBank.addItem (bankNames[b], b + 1);
        for (int t = 0; t < 16; ++t)
            mixTone.addItem ("NO. " + juce::String (t + 1), t + 1);
        for (int l = 1; l <= 9; ++l)
            mixLevel.addItem (juce::String (l), l);
        auto sendMix = [this] { proc.setMix (mixBank.getSelectedId() - 1, mixTone.getSelectedId() - 1, mixLevel.getSelectedId()); };
        for (auto* c : { &mixBank, &mixTone, &mixLevel })
        {
            c->onChange = sendMix;
            c->setTitle ("Tone Mix");
            addAndMakeVisible (*c);
        }

        // PERFORM
        perform.push_back (add (std::make_unique<Knob> (proc, "lineSelect", "Line", [] (float v) { return juce::String (params[paramIndex ("lineSelect")].items[juce::jlimit (0, 3, juce::roundToInt (v))]); })));
        perform.push_back (add (std::make_unique<Knob> (proc, "octave", "Octave")));
        perform.push_back (add (std::make_unique<Knob> (proc, "detuneFine", "Detune")));
        perform.push_back (add (std::make_unique<Knob> (proc, "vibratoRate", "Vib Rate")));
        perform.push_back (add (std::make_unique<Knob> (proc, "vibratoDepth", "Vib Depth")));
        perform.push_back (add (std::make_unique<Knob> (proc, "portamentoTime", "Porta Time")));
        switches.push_back (add (std::make_unique<Toggle> (proc, "vibratoOn", "Vibrato", [this] {
            if (proc.value ("vibratoDepth") > 0)
                proc.setValue ("vibratoOn", proc.value ("vibratoOn") > 0.5f ? 0.0f : 1.0f, true);
        })));
        switches.push_back (add (std::make_unique<Toggle> (proc, "portamentoOn", "Porta")));
        switches.push_back (add (std::make_unique<Toggle> (proc, "solo", "Solo")));
        switches.push_back (add (std::make_unique<Toggle> (proc, "ring", "Ring", [this] {
            proc.setValue ("noise", 0);
            proc.setValue ("ring", proc.value ("ring") > 0.5f ? 0.0f : 1.0f, true);
        })));
        switches.push_back (add (std::make_unique<Toggle> (proc, "noise", "Noise", [this] {
            proc.setValue ("ring", 0);
            proc.setValue ("noise", proc.value ("noise") > 0.5f ? 0.0f : 1.0f, true);
        })));

        // LINE 1 and LINE 2
        for (int n = 1; n <= 2; ++n)
        {
            const juce::String l (n);
            auto& line = lines[size_t (n - 1)];
            line.knobs.push_back (add (std::make_unique<Knob> (proc, ("dco" + l + "WaveFirst").toRawUTF8(), "Wave", wave)));
            line.knobs.push_back (add (std::make_unique<Knob> (proc, ("dco" + l + "WaveSecond").toRawUTF8(), "Wave 2", wave2)));
            line.knobs.push_back (add (std::make_unique<Knob> (proc, ("dcw" + l + "Level1").toRawUTF8(), "Bright")));
            line.knobs.push_back (add (std::make_unique<Knob> (proc, ("dcw" + l + "KeyFollow").toRawUTF8(), "Key F.")));
            line.knobs.push_back (add (std::make_unique<Knob> (proc, ("line" + l + "Level").toRawUTF8(), "Level")));
            line.knobs.push_back (add (std::make_unique<Knob> (proc, ("line" + l + "Multiple").toRawUTF8(), "Mult", multiple)));
            for (const char* env : { "dcw", "dca" })
            {
                const juce::String e = juce::String (env) + l;
                line.faders.push_back (add (std::make_unique<Fader> (proc, e + "Rate1", "A", true)));
                line.faders.push_back (add (std::make_unique<Fader> (proc, e + "Rate2", "D", true)));
                line.faders.push_back (add (std::make_unique<Fader> (proc, e + "Level2", "S", false)));
                line.faders.push_back (add (std::make_unique<Fader> (proc, e + "Rate3", "R", true)));
            }
        }

        // EDIT: the steps of an envelope, and what the PERFORM view does not show
        static const char* const envNames[] = { "DCO 1", "DCW 1", "DCA 1", "DCO 2", "DCW 2", "DCA 2" };
        for (int i = 0; i < 6; ++i)
        {
            auto b = std::make_unique<juce::TextButton> (envNames[i]);
            b->setClickingTogglesState (false);
            b->onClick = [this, i] { showEnvelope (i); };
            addAndMakeVisible (*b);
            envTabs.push_back (std::move (b));
        }
        for (int s = 0; s < 16; ++s)
        {
            cells.push_back (add (std::make_unique<NumberBox> (proc, paramIndex ("dca1Rate1"))));
        }
        sustain = std::make_unique<Choice> (proc, paramIndex ("dca1Sustain"), [] (int v) { return v == 0 ? juce::String ("none") : "step " + juce::String (v); });
        end = std::make_unique<Choice> (proc, paramIndex ("dca1End"), [] (int v) { return "step " + juce::String (v); });
        for (auto* c : { sustain.get(), end.get() })
        {
            addAndMakeVisible (*c);
            refreshers.push_back (c);
        }
        static const std::pair<const char*, const char*> fieldList[] = {
            { "detunePolarity", "Detune Polarity" }, { "detuneOctave", "Detune Octave" }, { "detuneNote", "Detune Note" },
            { "detuneFine", "Detune Fine" }, { "vibratoWave", "Vibrato Wave" }, { "vibratoDelay", "Vibrato Delay" },
            { "dca1KeyFollow", "DCA 1 Key Follow" }, { "dca2KeyFollow", "DCA 2 Key Follow" }, { "masterTune", "Master Tune (cents)" },
            { "keyTranspose", "Key Transpose (st)" }, { "bendRange", "Bend Range" }, { "midiChannel", "MIDI Channel" },
        };
        for (const auto& [id, label] : fieldList)
        {
            const int i = paramIndex (id);
            Field f;
            f.label = std::make_unique<juce::Label> (juce::String(), label);
            f.label->setFont (font (10.5f));
            f.label->setColour (juce::Label::textColourId, colours::dim);
            addAndMakeVisible (*f.label);
            if (info (i).kind == Kind::choice)
            {
                f.choice = std::make_unique<Choice> (proc, i);
                addAndMakeVisible (*f.choice);
                refreshers.push_back (f.choice.get());
            }
            else
            {
                f.number = add (std::make_unique<NumberBox> (proc, i));
            }
            fields.push_back (std::move (f));
        }

        // Header and keyboard
        title.setText ("CEEZY", juce::dontSendNotification);
        title.setFont (font (15.0f, true));
        title.setColour (juce::Label::textColourId, colours::heading);
        subtitle.setText (juce::String (juce::CharPointer_UTF8 ("Faust port of ceezy, a phase distortion synth after the Casio CZ-101 \xc2\xb7 JUCE")),
                          juce::dontSendNotification);
        subtitle.setFont (font (12.0f));
        status.setFont (font (12.0f));
        status.setColour (juce::Label::textColourId, colours::dim);
        stop.setName ("Stop");
        stop.onClick = [this] { proc.panic(); };
        for (auto* c : std::initializer_list<juce::Component*> { &title, &subtitle, &status, &stop })
            addAndMakeVisible (c);
        keys.setAvailableRange (36, 84);
        // The computer keys are the editor's (keyStateChanged), as on the web page.
        keys.clearKeyMappings();
        keys.setOctaveForMiddleC (4);
        keys.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, colours::heading.withAlpha (0.5f));
        keys.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, colours::ivory);
        keys.setWantsKeyboardFocus (false);
        setWantsKeyboardFocus (true);
        held.fill (-1);
        addAndMakeVisible (keys);

        showEnvelope (2);
        refresh();
        startTimerHz (20);
    }

    void showEnvelope (int i)
    {
        static const char* const envs[] = { "dco1", "dcw1", "dca1", "dco2", "dcw2", "dca2" };
        const juce::String env = envs[juce::jlimit (0, 5, i)];
        for (size_t k = 0; k < envTabs.size(); ++k)
            envTabs[k]->setToggleState (int (k) == i, juce::dontSendNotification);
        for (int s = 0; s < 8; ++s)
        {
            cells[size_t (s)]->rebind (paramIndex ((env + "Rate" + juce::String (s + 1)).toRawUTF8()));
            cells[size_t (8 + s)]->rebind (paramIndex ((env + "Level" + juce::String (s + 1)).toRawUTF8()));
        }
        sustain->bind (paramIndex ((env + "Sustain").toRawUTF8()));
        end->bind (paramIndex ((env + "End").toRawUTF8()));
        curve.show (env);
        curve.refresh();
    }

    void refresh()
    {
        for (auto* b : bound)
            b->refresh();
        for (auto* r : refreshers)
            r->refresh();
        mixBank.setSelectedId (proc.mixBank() + 1, juce::dontSendNotification);
        mixTone.setSelectedId (proc.mixTone() + 1, juce::dontSendNotification);
        mixLevel.setSelectedId (proc.mixLevel(), juce::dontSendNotification);
        keys.setMidiChannel (juce::jlimit (1, 16, juce::roundToInt (proc.value ("midiChannel"))));
        const float pk = proc.peak.exchange (0.0f);
        status.setText (juce::String (proc.getSampleRate() / 1000.0, 1) + " kHz  " + juce::String (proc.activeVoices.load()) + " voices  load "
                            + juce::String (proc.load.getLoadAsPercentage(), 1) + " %  peak "
                            + (pk > 0 ? juce::String (20.0f * std::log10 (pk), 1) : juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92\xe2\x88\x9e"))) + " dB",
                        juce::dontSendNotification);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::page);
        g.setColour (colours::bar);
        g.fillRect (0, 0, getWidth(), 36);
        g.setColour (colours::barLine);
        g.drawHorizontalLine (36, 0, float (getWidth()));
        // The case, the plate
        const juce::Rectangle<float> shell (8, 44, float (getWidth() - 16), 486);
        g.setGradientFill (juce::ColourGradient (colours::shellTop, 0, shell.getY(), colours::shell, 0, shell.getBottom(), false));
        g.fillRoundedRectangle (shell, 10);
        g.setColour (colours::plate);
        g.fillRoundedRectangle (104, 52, float (getWidth() - 120), 470, 6);
        // The side column
        g.setColour (colours::ink);
        g.setFont (font (20.0f, true));
        g.drawText ("FAUST", 16, 56, 84, 22, juce::Justification::centred);
        g.setColour (colours::heading);
        g.setFont (font (15.0f, true));
        g.drawText ("CEEZY", 16, 78, 84, 18, juce::Justification::centred);
        caption (g, "Power", { 16, 104, 84, 12 });
        caption (g, "Volume", { 16, 148, 84, 12 });
        caption (g, "Pitch", { 16, 290, 84, 12 });
        caption (g, "Bend", { 16, 301, 84, 12 });
        // The sections
        heading (g, "TONE", { 114, 58, 290, 16 });
        heading (g, "PERFORM", { 114, 332, 290, 16 });
        heading (g, "LINE 1", { 416, 58, 292, 16 });
        heading (g, "LINE 2", { 724, 58, 292, 16 });
        heading (g, juce::String (juce::CharPointer_UTF8 ("EDIT \xe2\x80\x94 envelopes step by step, detune, vibrato, tuning")), { 416, 280, 600, 16 });
        g.setColour (colours::ink);
        g.setFont (font (10.0f, true));
        g.drawText ("MIX", 114, 302, 28, 22, juce::Justification::centredLeft);
        g.drawText ("LEVEL", 318, 302, 36, 22, juce::Justification::centredLeft);
        for (int n = 0; n < 2; ++n)
        {
            const int x = 416 + n * 308;
            caption (g, "DCW " + juce::String (n + 1) + " Wave", { x, 258, 114, 12 }, colours::dim);
            caption (g, "DCA " + juce::String (n + 1) + " Amp", { x + 150, 258, 114, 12 }, colours::dim);
        }
        // The table of steps
        g.setColour (colours::dim);
        g.setFont (font (10.0f, true));
        for (int s = 0; s < 8; ++s)
            g.drawText (juce::String (s + 1), 460 + s * 38, 424, 34, 14, juce::Justification::centred);
        g.drawText ("Rate", 416, 440, 44, 20, juce::Justification::centredLeft);
        g.drawText ("Level", 416, 462, 44, 20, juce::Justification::centredLeft);
        g.drawText ("Sustain", 416, 486, 44, 20, juce::Justification::centredLeft);
        g.drawText ("End", 612, 486, 30, 20, juce::Justification::centredLeft);
    }

    void resized() override
    {
        title.setBounds (14, 8, 70, 20);
        subtitle.setBounds (84, 8, 470, 20);
        status.setBounds (560, 8, 390, 20);
        stop.setBounds (getWidth() - 76, 7, 64, 22);
        // Side column
        power.setTopLeftPosition (36, 118);
        volume.setTopLeftPosition (22, 164);
        wheel.setTopLeftPosition (45, 196);
        // TONE
        lcd.setTopLeftPosition (114, 80);
        for (int i = 0; i < 5; ++i)
            keysOfPanel[size_t (i)]->setTopLeftPosition (114 + i * 58, 152);
        tones.setTopLeftPosition (114, 204);
        keysOfPanel[5]->setTopLeftPosition (114, 250);
        keysOfPanel[6]->setTopLeftPosition (172, 250);
        toneMix->setTopLeftPosition (234, 250);
        mixBank.setBounds (142, 302, 96, 22);
        mixTone.setBounds (242, 302, 72, 22);
        mixLevel.setBounds (354, 302, 50, 22);
        // PERFORM
        for (size_t i = 0; i < perform.size(); ++i)
            perform[i]->setTopLeftPosition (114 + int (i) * 48, 354);
        for (size_t i = 0; i < switches.size(); ++i)
            switches[i]->setTopLeftPosition (118 + int (i) * 56, 426);
        // LINE 1 and LINE 2
        for (int n = 0; n < 2; ++n)
        {
            const int x = 416 + n * 308;
            auto& line = lines[size_t (n)];
            for (size_t i = 0; i < line.knobs.size(); ++i)
                line.knobs[i]->setTopLeftPosition (x + int (i) * 48, 78);
            for (size_t i = 0; i < line.faders.size(); ++i)
                line.faders[i]->setTopLeftPosition (x + int (i % 4) * 30 + (i >= 4 ? 150 : 0), 150);
        }
        // EDIT
        for (size_t i = 0; i < envTabs.size(); ++i)
            envTabs[i]->setBounds (416 + int (i) * 56, 300, 52, 20);
        curve.setTopLeftPosition (416, 326);
        for (int s = 0; s < 16; ++s)
            cells[size_t (s)]->setBounds (460 + (s % 8) * 38, s < 8 ? 440 : 462, 34, 19);
        sustain->setBounds (460, 486, 110, 20);
        end->setBounds (642, 486, 110, 20);
        for (size_t i = 0; i < fields.size(); ++i)
        {
            const int y = 300 + int (i) * 18;
            fields[i].label->setBounds (800, y, 120, 17);
            juce::Component* c = fields[i].choice ? static_cast<juce::Component*> (fields[i].choice.get()) : fields[i].number;
            c->setBounds (922, y, 94, 17);
        }
        keys.setBounds (8, 538, getWidth() - 16, getHeight() - 546);
        keys.setKeyWidth (float (getWidth() - 16) / 29.0f);
    }

private:
    CeezyProcessor& proc;
    Lcd lcd;
    ToneButtons tones;
    PowerSwitch power;
    VolumeSlider volume;
    PitchWheel wheel;
    EnvelopeCurve curve;
    juce::MidiKeyboardComponent keys;
    juce::Label title, subtitle, status;
    juce::TextButton stop { "Stop" };
    juce::ComboBox mixBank, mixTone, mixLevel;
    std::vector<std::unique_ptr<Bound>> owned;
    std::vector<Bound*> bound;
    std::vector<Refreshable*> refreshers;
    std::vector<std::unique_ptr<PushKey>> keysOfPanel;
    Bound* toneMix = nullptr;
    std::vector<Bound*> perform, switches;
    struct Line
    {
        std::vector<Bound*> knobs, faders;
    };
    std::array<Line, 2> lines;
    std::vector<std::unique_ptr<juce::TextButton>> envTabs;
    std::vector<NumberBox*> cells;
    std::unique_ptr<Choice> sustain, end;
    struct Field
    {
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<Choice> choice;
        NumberBox* number = nullptr;
    };
    std::vector<Field> fields;

    template <typename Type>
    Type* add (std::unique_ptr<Type> c)
    {
        auto* raw = c.get();
        addAndMakeVisible (*raw);
        bound.push_back (raw);
        owned.push_back (std::move (c));
        return raw;
    }

    static void heading (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> r)
    {
        g.setColour (colours::heading);
        g.setFont (font (11.0f, true));
        g.drawText (text, r.withTrimmedBottom (3), juce::Justification::centredLeft);
        g.setColour (colours::heading.withAlpha (0.4f));
        g.drawHorizontalLine (r.getBottom() - 1, float (r.getX()), float (r.getRight()));
    }

    // WRITE: a memory slot of the internal memory or the cartridge, then a name.
    void writeMenu()
    {
        juce::PopupMenu internal, cartridge, menu;
        for (int t = 0; t < 16; ++t)
        {
            internal.addItem (100 + t, "I" + juce::String (t + 1) + "  " + proc.memory (1, t).name);
            cartridge.addItem (200 + t, "C" + juce::String (t + 1) + "  " + proc.memory (2, t).name);
        }
        menu.addSectionHeader ("Write the tone to");
        menu.addSubMenu ("Internal", internal);
        menu.addSubMenu ("Cartridge", cartridge);
        juce::Component::SafePointer<Content> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (keysOfPanel[6].get()), [safe] (int result) {
            if (safe == nullptr || result < 100)
                return;
            if (! safe->proc.write (result / 100, result % 100))
                return;
            auto* window = new juce::AlertWindow ("Write", "Name (16 characters)", juce::MessageBoxIconType::NoIcon);
            window->addTextEditor ("name", safe->proc.memory (result / 100, result % 100).name);
            window->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
            window->addButton ("Keep", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            window->enterModalState (true, juce::ModalCallbackFunction::create ([safe, window] (int r) {
                if (safe != nullptr && r == 1)
                    safe->proc.rename (window->getTextEditorContents ("name"));
            }), true);
        });
    }

    void timerCallback() override
    {
        refresh();
        // Keyboard focus once the editor is on screen, for the computer keys.
        if (! focused && isShowing())
        {
            grabKeyboardFocus();
            focused = true;
        }
    }

    //==============================================================================
    // The computer keyboard of the web page (app.js): A W S E D F T G Y H U J K
    // play C4 to C5, Z and X move them an octave (two at most each way), Escape
    // silences everything. A key keeps the note it started when the octave moves.
    static constexpr const char* computerKeys = "awsedftgyhujk";
    std::array<int, 13> held {};
    int octaveShift = 0;
    bool focused = false;

    int channel() const { return juce::jlimit (1, 16, juce::roundToInt (proc.value ("midiChannel"))); }

public:
    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            proc.panic();
            held.fill (-1);
            return true;
        }
        const auto mods = key.getModifiers();
        if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown())
            return false;
        const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());
        if (c == 'z' || c == 'x')
        {
            octaveShift = juce::jlimit (-2, 2, octaveShift + (c == 'x' ? 1 : -1));
            return true;
        }
        return c != 0 && juce::String (computerKeys).containsChar (c);
    }

    bool keyStateChanged (bool) override
    {
        bool used = false;
        for (int i = 0; i < 13; ++i)
        {
            const bool down = juce::KeyPress (computerKeys[i]).isCurrentlyDown();
            if (down && held[size_t (i)] < 0)
            {
                held[size_t (i)] = 60 + 12 * octaveShift + i;
                proc.keyboard.noteOn (channel(), held[size_t (i)], 100.0f / 127.0f);
                used = true;
            }
            else if (! down && held[size_t (i)] >= 0)
            {
                proc.keyboard.noteOff (channel(), held[size_t (i)], 0.0f);
                held[size_t (i)] = -1;
                used = true;
            }
        }
        return used;
    }

    // Leaving the editor releases the keys it holds.
    void focusLost (FocusChangeType) override
    {
        for (auto& n : held)
            if (n >= 0)
            {
                proc.keyboard.noteOff (channel(), n, 0.0f);
                n = -1;
            }
    }
};
} // namespace ceezy

//==============================================================================
CeezyEditor::CeezyEditor (CeezyProcessor& p)
    : AudioProcessorEditor (p), lookAndFeel (std::make_unique<ceezy::LookAndFeel>())
{
    setLookAndFeel (lookAndFeel.get());
    content = std::make_unique<ceezy::Content> (p);
    addAndMakeVisible (*content);
    setSize (width, height);
}

CeezyEditor::~CeezyEditor()
{
    content = nullptr;
    setLookAndFeel (nullptr);
}

void CeezyEditor::paint (juce::Graphics& g) { g.fillAll (ceezy::colours::page); }

void CeezyEditor::resized() { content->setBounds (getLocalBounds()); }

void CeezyEditor::showEnvelope (int index) { content->showEnvelope (index); }

void CeezyEditor::refresh() { content->refresh(); }

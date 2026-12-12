#include "PluginEditor.h"

#include "BinaryData.h"

#include <cmath>

// Alpha 0.7.0 retro GUI. Layout and colours follow the owner-approved design
// (simple 960 x 600, expanded 960 x 940). Parameter IDs, ranges, attachments
// and the preset file format are unchanged from Alpha 0.6.1.

namespace
{
    using Mode = LPCVoiceLabProcessor::VoiceMode;

    const juce::Colour legendInk  { 0xff1c1e24 };
    const juce::Colour captionInk { 0xff2a2c33 };
    const juce::Colour greyInk    { 0xff4a4d55 };
    const juce::Colour purple     { 0xff3d2f8a };
    const juce::Colour lilac      { 0xff9b6bff };
    const juce::Colour lilacText  { 0xffcbb6ff };
    const juce::Colour navy       { 0xff1e1b3a };
    const juce::Colour navySel    { 0xff2f2766 };
    const juce::Colour screen     { 0xff04110a };
    const juce::Colour cream      { 0xffece6dc };
    const juce::Colour steel      { 0xff7d818a };
    const juce::Colour column     { 0xff0b0d0e };

    struct Fader { const char* id; const char* caption; const char* unit; double scale; int decimals; bool sign; };

    // Six main faders, then the four TONE faders. IDs unchanged.
    constexpr std::array<Fader, 10> faders {{
        { "micgain",   "MIC IN",    "dB",  1.0,   1, true },
        { "cargain",   "CARRIER",   "dB",  1.0,   1, true },
        { "quality",   "QUALITY",   "",    1.0,   0, false },
        { "wet",       "WET",       "%",   200.0, 0, false },
        { "dry",       "DRY",       "%",   200.0, 0, false },
        { "outgain",   "OUTPUT",    "dB",  1.0,   1, true },
        { "fricative", "FRICATIVE", "dB",  1.0,   1, true },
        { "lowend",    "LOW END",   "%",   100.0, 0, false },
        { "grit",      "GRIT",      "%",   100.0, 0, false },
        { "bandwidth", "BANDWIDTH", "kHz", 0.001, 2, false } }};
    constexpr int kMainFaders = 6;

    // TUNING: id, caption, NuVo?, display slot.
    struct TuningSlot { const char* id; const char* caption; bool nuVo; int slot; };
    constexpr std::array<TuningSlot, 17> tuningSlots {{
        { "nuvo_width", "FORMANT WIDTH", true, 0 }, { "nuvo_nasal", "NASAL REDUCE", true, 1 },
        { "nuvo_tilt", "SPECTRAL TILT", true, 2 }, { "nuvo_shift", "FORMANT SHIFT", true, 3 },
        { "nuvo_resonance", "RESONANCE", true, 4 }, { "nuvo_presence", "PRESENCE", true, 5 },
        { "nuvo_fricative", "FRICATIVE", true, 8 },
        { "nuvo_response", "LPC RESPONSE", true, 6 }, { "nuvo_smoothing", "LPC SMOOTHING", true, 7 },
        { "tb_width", "FORMANT WIDTH", false, 0 }, { "tb_nasal", "NASAL REDUCE", false, 1 },
        { "tb_tilt", "SPECTRAL TILT", false, 2 }, { "tb_shift", "FORMANT SHIFT", false, 3 },
        { "tb_resonance", "RESONANCE", false, 4 }, { "tb_presence", "PRESENCE", false, 5 },
        { "tb_response", "LPC RESPONSE", false, 6 }, { "tb_smoothing", "LPC SMOOTHING", false, 7 } }};

    constexpr std::array<const char*, 12> artCaptions {
        "R RESONANCE", "TRILL DEPTH", "TRILL SENS", "PLOSIVE PUNCH", "PLOSIVE BODY", "PLOSIVE SNAP",
        "PLOSIVE DECAY", "NOISE COLOUR", "NOISE BLEND", "MID FRICATIVE", "HIGH SIBILANCE", "ART SENSITIVITY" };

    // NuWah: main row uses Sens, Sweep, Mouth, Resonance, Wet, Dry; TUNING the rest.
    constexpr std::array<const char*, 10> wahCaptions {
        "SENS", "ATTACK", "RELEASE", "SWEEP", "MOUTH", "SMOOTHING", "RESONANCE", "FORMANT SIZE", "WET", "DRY" };
    constexpr std::array<int, 6> wahMain { 0, 3, 4, 6, 8, 9 };
    constexpr std::array<int, 4> wahTuning { 1, 2, 5, 7 };

    juce::String unitFor (const char* id)
    {
        for (const auto& s : LPCVoiceLabProcessor::nuVoTuning) if (juce::StringRef (s.id) == juce::StringRef (id)) return s.unit;
        for (const auto& s : LPCVoiceLabProcessor::advancedTuning) if (juce::StringRef (s.id) == juce::StringRef (id)) return s.unit;
        return {};
    }

    juce::String withUnit (double value, int decimals, const juce::String& unit, bool sign)
    {
        juce::String text = (sign && value > 0.0005 ? "+" : "") + juce::String (value, decimals);
        return unit.isEmpty() ? text : text + " " + unit;
    }
    double parseNumber (const juce::String& input) { return input.removeCharacters ("+").trim().getDoubleValue(); }

    juce::String styleOf (const juce::Component& c) { return c.getProperties().getWithDefault ("style", {}).toString(); }

    // Readout formatting shared by the tuning, articulation and NuWah faders.
    void plainReadout (juce::Slider& slider, const juce::String& unit)
    {
        const bool sign = unit.startsWith ("dB") || unit == "st";
        slider.textFromValueFunction = [unit, sign] (double v)
        {
            return withUnit (v, std::abs (v) >= 100.0 ? 0 : 1, unit, sign);
        };
        slider.valueFromTextFunction = [] (const juce::String& input) { return parseNumber (input); };
    }
}

//==============================================================================
RetroLook::RetroLook()
{
    oswald = juce::Typeface::createSystemTypefaceFor (BinaryData::OswaldRegular_ttf, BinaryData::OswaldRegular_ttfSize);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff101114));
    setColour (juce::PopupMenu::textColourId, cream);
    setColour (juce::PopupMenu::headerTextColourId, lilacText);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, navySel);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colour (0xffe9fff2));
    setColour (juce::ComboBox::textColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TextButton::textColourOffId, captionInk);
    setColour (juce::TextButton::textColourOnId, captionInk);
    setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff101114));
    setColour (juce::TextEditor::textColourId, juce::Colour (0xffe9fff2));
    setColour (juce::TextEditor::highlightColourId, navySel);
    setColour (juce::AlertWindow::backgroundColourId, juce::Colour (0xff101114));
    setColour (juce::AlertWindow::textColourId, cream);
}

juce::Font RetroLook::legend (float size) const
{
    if (oswald != nullptr)
        return juce::Font (juce::FontOptions (oswald).withHeight (size));
    return juce::Font (juce::FontOptions (size, juce::Font::bold));
}

juce::Font RetroLook::mono (float size) const
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), size, juce::Font::plain));
}

void RetroLook::setLedState (const lpcvis::Palette& p, float segment, float intensity, float radius, float opacity)
{
    pal = &p;
    ledSegment = segment;
    ledIntensity = intensity;
    ledRadius = radius;
    ledOpacity = opacity;
}

void RetroLook::drawLedRun (juce::Graphics& g, juce::Rectangle<float> first, int count, juce::Point<float> step)
{
    if (count <= 0 || dimmed) return;
    auto& glow = glows[{ juce::roundToInt (first.getWidth()), juce::roundToInt (first.getHeight()),
                         juce::roundToInt (step.x), juce::roundToInt (step.y) }];
    glow.setTuning (ledIntensity, ledRadius, pal->ledBloom);
    glow.setOpacity (ledOpacity);
    glow.draw (g, first, count, step);
}

juce::Slider::SliderLayout RetroLook::getSliderLayout (juce::Slider& slider)
{
    if (styleOf (slider) != "led")
        return juce::LookAndFeel_V4::getSliderLayout (slider);
    const auto& props = slider.getProperties();
    const int captionH = props.getWithDefault ("captionH", 18);
    const int segs = props.getWithDefault ("segs", 16);
    const int segH = props.getWithDefault ("segH", 5);
    const int colW = props.getWithDefault ("colW", 34);
    constexpr int gap = 2, pad = 4, readoutH = 16;
    auto bounds = slider.getLocalBounds();
    juce::Slider::SliderLayout layout;
    layout.textBoxBounds = bounds.removeFromBottom (readoutH);
    bounds.removeFromTop (captionH + 4);
    const int stack = segs * segH + (segs - 1) * gap;
    const juce::Rectangle<int> col (bounds.getCentreX() - colW / 2, bounds.getY(), colW, stack + 2 * pad);
    layout.sliderBounds = col.reduced (pad);
    return layout;
}

juce::Label* RetroLook::createSliderTextBox (juce::Slider& slider)
{
    auto* display = juce::LookAndFeel_V4::createSliderTextBox (slider);
    if (styleOf (slider) == "led")
    {
        display->setComponentID ("fader-readout");
        const bool small = (int) slider.getProperties().getWithDefault ("captionH", 18) > 18;
        display->setFont (mono (small ? 10.5f : 13.0f));
        display->setJustificationType (juce::Justification::centred);
        display->setColour (juce::Label::textColourId, purple);
        display->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        display->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
        display->setColour (juce::Label::textWhenEditingColourId, juce::Colour (0xffe9fff2));
        display->setColour (juce::Label::backgroundWhenEditingColourId, juce::Colour (0xff101114));
        display->setColour (juce::Label::outlineWhenEditingColourId, lilac);
    }
    return display;
}

void RetroLook::drawLabel (juce::Graphics& g, juce::Label& label)
{
    if (label.getComponentID() != "fader-readout" || label.isBeingEdited())
    {
        juce::LookAndFeel_V4::drawLabel (g, label);
        return;
    }
    g.setColour (purple);
    g.setFont (label.getFont());
    g.drawFittedText (label.getText(), label.getLocalBounds(), juce::Justification::centred, 1, 0.8f);
}

void RetroLook::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float minPos,
                                  float maxPos, juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (styleOf (slider) != "led")
    {
        juce::LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, minPos, maxPos, style, slider);
        return;
    }
    const auto& props = slider.getProperties();
    const int captionH = props.getWithDefault ("captionH", 18);
    const int segs = props.getWithDefault ("segs", 16);
    const float segH = (float) (int) props.getWithDefault ("segH", 5);
    constexpr float gap = 2.f, pad = 4.f;

    // Caption: dark condensed legend, one or two lines.
    g.setColour (captionInk);
    g.setFont (legend (captionH > 18 ? 12.0f : 14.5f).withExtraKerningFactor (captionH > 18 ? 0.06f : 0.14f));
    g.drawFittedText (slider.getProperties().getWithDefault ("caption", slider.getName()).toString(),
                      juce::Rectangle<int> (0, 0, slider.getWidth(), captionH),
                      juce::Justification::centredBottom, captionH > 18 ? 2 : 1, 0.85f);

    const juce::Rectangle<float> stack ((float) x, (float) y, (float) w, (float) h);
    const auto outer = stack.expanded (pad);
    g.setColour (column);
    g.fillRoundedRectangle (outer, 3.f);
    const bool hot = slider.isMouseOverOrDragging() && slider.isEnabled();
    g.setColour (hot ? lilac : steel);
    g.drawRoundedRectangle (outer.reduced (0.5f), 3.f, 1.f);

    const double proportion = slider.valueToProportionOfLength (slider.getValue());
    const int lit = dimmed ? 0 : juce::jlimit (0, segs, (int) std::lround (proportion * segs));
    const auto segAt = [&] (int i)
    {
        return juce::Rectangle<float> (stack.getX(), stack.getBottom() - segH - (float) i * (segH + gap), stack.getWidth(), segH);
    };
    if (lit > 0)
        drawLedRun (g, segAt (lit - 1), lit, { 0.f, segH + gap });
    const auto on = lpcvis::segmentColour (pal->ledOn, pal->ledHot, ledSegment);
    const auto hotOn = lpcvis::segmentColour (pal->ledHot, pal->ledHot, ledSegment);
    const int hotFrom = segs - (segs >= 16 ? 3 : 2);
    for (int i = 0; i < segs; ++i)
    {
        g.setColour (i < lit ? (i >= hotFrom ? hotOn : on) : pal->ledOff);
        g.fillRoundedRectangle (segAt (i), 1.f);
    }
}

void RetroLook::drawFootswitch (juce::Graphics& g, juce::Button& button, bool ledOn, bool hovered, bool pressed)
{
    auto b = button.getLocalBounds().toFloat();
    const float captionH = 16.f, ledD = 10.f;
    const float d = juce::jmin (b.getWidth() - 6.f, b.getHeight() - captionH - ledD - 18.f);
    const auto led = juce::Rectangle<float> (ledD, ledD).withCentre ({ b.getCentreX(), b.getY() + ledD * 0.5f + 1.f });
    if (ledOn)
    {
        g.setColour (pal->ledOn.withAlpha (0.28f));
        g.fillEllipse (led.expanded (4.f));
        g.setColour (pal->ledOn.withAlpha (0.45f));
        g.fillEllipse (led.expanded (1.5f));
    }
    g.setColour (ledOn ? pal->ledOn : juce::Colour (0xff24333a));
    g.fillEllipse (led);

    auto cap = juce::Rectangle<float> (d, d).withCentre ({ b.getCentreX(), led.getBottom() + 8.f + d * 0.5f });
    // Chrome footswitch: knurled ring, domed cap.
    g.setColour (juce::Colour (0x33000000));
    g.fillEllipse (cap.translated (0.f, 2.5f).expanded (1.f));
    juce::ColourGradient ring (juce::Colour (0xfff4f5f7), cap.getX(), cap.getY(),
                               juce::Colour (0xff8a8e95), cap.getRight(), cap.getBottom(), false);
    g.setGradientFill (ring);
    g.fillEllipse (cap);
    g.setColour (juce::Colour (0xff6e727a));
    g.drawEllipse (cap.reduced (0.75f), 1.5f);
    const auto dome = cap.reduced (d * 0.22f).translated (0.f, pressed ? 1.f : 0.f);
    juce::ColourGradient top (juce::Colours::white, dome.getX() + dome.getWidth() * 0.35f, dome.getY() + dome.getHeight() * 0.3f,
                              juce::Colour (0xff9da1a8), dome.getRight(), dome.getBottom(), true);
    g.setGradientFill (top);
    g.fillEllipse (dome);
    g.setColour (juce::Colour (0xff7d818a));
    g.drawEllipse (dome, 1.f);
    if (hovered)
    {
        g.setColour (lilac.withAlpha (0.6f));
        g.drawEllipse (cap.expanded (2.f), 1.f);
    }
    g.setColour (captionInk);
    g.setFont (legend (14.5f).withExtraKerningFactor (0.14f));
    g.drawText (button.getButtonText(), b.removeFromBottom (captionH), juce::Justification::centred);
}

void RetroLook::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                      bool hovered, bool pressed)
{
    const auto style = styleOf (button);
    auto r = button.getLocalBounds().toFloat();
    const bool on = button.getToggleState();
    if (style == "engine")
    {
        if (on) { g.setColour (navySel); g.fillRoundedRectangle (r, 3.f); }
        else if (hovered) { g.setColour (juce::Colours::white.withAlpha (0.06f)); g.fillRoundedRectangle (r, 3.f); }
    }
    else if (style == "outline" || style == "more")
    {
        if (style == "more" && on) { g.setColour (juce::Colour (0xffddd6f7)); g.fillRoundedRectangle (r.reduced (0.5f), 4.f); }
        else if (hovered || pressed) { g.setColour (juce::Colours::white.withAlpha (pressed ? 0.35f : 0.22f)); g.fillRoundedRectangle (r.reduced (0.5f), 4.f); }
        g.setColour (style == "more" ? purple : juce::Colour (0xff6e727a));
        g.drawRoundedRectangle (r.reduced (0.5f), style == "more" ? 4.f : 3.f, 1.f);
    }
    else if (style == "tab")
    {
        if (on) { g.setColour (purple); g.fillRect (r.removeFromBottom (2.f)); }
        else if (hovered) { g.setColour (greyInk.withAlpha (0.5f)); g.fillRect (r.removeFromBottom (1.f)); }
    }
    else if (style == "bank")
    {
        g.setColour (on ? purple : hovered ? greyInk.withAlpha (0.4f) : juce::Colours::transparentBlack);
        g.fillRect (r.removeFromLeft (2.f));
    }
    else if (style == "tile")
    {
        g.setColour (on ? screen : column);
        g.fillRoundedRectangle (r.reduced (0.5f), 3.f);
        g.setColour (on ? lilac : hovered ? steel : greyInk);
        g.drawRoundedRectangle (r.reduced (0.5f), 3.f, 1.f);
    }
    else if (style == "arrow")
    {
        if (hovered) { g.setColour (juce::Colour (0xff8effc0).withAlpha (0.12f)); g.fillRoundedRectangle (r.reduced (2.f), 3.f); }
    }
    else if (style == "footswitch")
    {
        drawFootswitch (g, button, true, hovered, pressed);
    }
    else if (style == "lab")
    {
        g.setColour (on ? navySel : hovered ? juce::Colour (0xff1a1c22) : juce::Colour (0xff121317));
        g.fillRoundedRectangle (r.reduced (0.5f), 3.f);
        g.setColour (on ? lilac : juce::Colour (0xff3a3d44));
        g.drawRoundedRectangle (r.reduced (0.5f), 3.f, 1.f);
    }
    else
        juce::LookAndFeel_V4::drawButtonBackground (g, button, juce::Colours::grey, hovered, pressed);
}

void RetroLook::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool hovered, bool)
{
    const auto style = styleOf (button);
    auto r = button.getLocalBounds().toFloat();
    const bool on = button.getToggleState();
    if (style == "footswitch") return;   // caption drawn with the switch
    if (style == "engine")
    {
        auto content = r.reduced (12.f, 0.f);
        const auto led = content.removeFromLeft (7.f).withSizeKeepingCentre (7.f, 7.f);
        if (on)
        {
            g.setColour (pal->ledOn.withAlpha (0.35f));
            g.fillEllipse (led.expanded (3.5f));
        }
        g.setColour (on ? pal->ledOn : juce::Colour (0xff24333a));
        g.fillEllipse (led);
        content.removeFromLeft (7.f);
        g.setColour (on ? juce::Colour (0xffe9fff2) : juce::Colour (0xffc4bfe6));
        g.setFont (legend (15.5f).withExtraKerningFactor (0.12f));
        g.drawText (button.getButtonText(), content, juce::Justification::centredLeft);
        return;
    }
    if (style == "arrow")
    {
        const auto c = r.getCentre();
        juce::Path p;
        const float s = 4.5f, dir = button.getButtonText() == "<" ? -1.f : 1.f;
        p.startNewSubPath (c.x - dir * s * 0.6f, c.y - s);
        p.lineTo (c.x + dir * s * 0.6f, c.y);
        p.lineTo (c.x - dir * s * 0.6f, c.y + s);
        g.setColour (juce::Colour (0xff8effc0).withAlpha (hovered ? 1.f : 0.8f));
        g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }
    if (style == "tile")
    {
        const auto& props = button.getProperties();
        auto inner = r.reduced (8.f, 6.f);
        g.setFont (mono (11.f));
        g.setColour (on ? lilacText : juce::Colour (0xff8f949b));
        g.drawText (props["no"].toString() + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + props["kind"].toString(),
                    inner.removeFromTop (14.f), juce::Justification::centredLeft);
        const auto name = button.getButtonText();
        g.setFont (mono (12.5f));
        auto line = inner.removeFromBottom (16.f);
        if (on)
        {
            g.setColour (pal->ledOn.withAlpha (0.25f));
            for (const auto& o : { juce::Point<float> (-1.f, 0.f), { 1.f, 0.f }, { 0.f, -1.f }, { 0.f, 1.f } })
                g.drawText (name, line.translated (o.x, o.y), juce::Justification::centredLeft);
        }
        const bool empty = props["empty"];
        g.setColour (on ? pal->ledOn : empty ? juce::Colour (0xff5a5f66) : juce::Colour (0xffc9cdd2));
        g.drawText (name, line, juce::Justification::centredLeft);
        return;
    }
    juce::Colour ink = captionInk;
    float size = 14.5f, kerning = 0.14f;
    auto justification = juce::Justification::centred;
    if (style == "tab") { ink = on ? purple : greyInk; size = 15.5f; kerning = 0.16f; }
    else if (style == "bank") { ink = on ? purple : greyInk; size = 13.5f; kerning = 0.12f; justification = juce::Justification::centredLeft; r.removeFromLeft (8.f); }
    else if (style == "more") { ink = legendInk; size = 15.5f; kerning = 0.16f; }
    else if (style == "outline") { size = 13.5f; }
    else if (style == "lab") { ink = on ? juce::Colour (0xffe9fff2) : juce::Colour (0xffb9b4c9); size = 13.5f; kerning = 0.10f; }
    g.setColour (ink);
    g.setFont (legend (size).withExtraKerningFactor (kerning));
    auto text = button.getButtonText();
    if (style == "bank") text = text.toUpperCase();
    if (style == "more")
    {
        auto content = r.withSizeKeepingCentre (r.getWidth() - 20.f, r.getHeight());
        auto chevron = content.removeFromRight (10.f).withSizeKeepingCentre (10.f, 10.f);
        g.drawText (text, content, juce::Justification::centred);
        juce::Path p;
        const float y0 = on ? chevron.getBottom() - 3.5f : chevron.getY() + 3.5f, y1 = on ? chevron.getY() + 3.5f : chevron.getBottom() - 3.5f;
        p.startNewSubPath (chevron.getX() + 2.f, y0);
        p.lineTo (chevron.getCentreX(), y1);
        p.lineTo (chevron.getRight() - 2.f, y0);
        g.strokePath (p, juce::PathStrokeType (1.5f));
        return;
    }
    g.drawText (text, r, justification);
}

void RetroLook::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool hovered, bool pressed)
{
    const auto style = styleOf (button);
    if (style == "footswitch")
    {
        // BYPASS: the LED shows the effect is engaged.
        drawFootswitch (g, button, ! button.getToggleState(), hovered, pressed);
        return;
    }
    if (style == "switch")
    {
        const auto b = button.getLocalBounds();
        const int captionH = 28;
        g.setColour (captionInk);
        g.setFont (legend (12.0f).withExtraKerningFactor (0.06f));
        g.drawFittedText (button.getButtonText(), b.withHeight (captionH), juce::Justification::centredBottom, 2, 0.85f);
        const bool state = button.getToggleState();
        const float optH = 20.f, gap = 3.f;
        const juce::Rectangle<float> area (b.getCentreX() - 28.f, (float) captionH + 4.f + (104.f - 2 * optH - gap) * 0.5f, 56.f, 2 * optH + gap);
        const char* names[] { "OFF", "ON" };
        for (int i = 0; i < 2; ++i)
        {
            const auto opt = area.withHeight (optH).translated (0.f, (float) i * (optH + gap));
            const bool sel = (i == 1) == state;
            g.setColour (sel ? navySel : column);
            g.fillRoundedRectangle (opt, 2.f);
            g.setColour (sel ? lilac : (hovered ? juce::Colour (0xff9aa0a8) : steel));
            g.drawRoundedRectangle (opt.reduced (0.5f), 2.f, 1.f);
            g.setColour (sel ? juce::Colour (0xffe9fff2) : juce::Colour (0xff9aa0a8));
            g.setFont (mono (11.f));
            g.drawText (names[i], opt, juce::Justification::centred);
        }
        return;
    }
    juce::LookAndFeel_V4::drawToggleButton (g, button, hovered, pressed);
}

void RetroLook::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    if (styleOf (box) != "screen") return;
    // Green preset screen: glowing text over the screen drawn by the editor.
    const auto text = box.getText().isNotEmpty() ? box.getText() : box.getTextWhenNothingSelected();
    const juce::Rectangle<float> area (0.f, 0.f, (float) width, (float) height);
    g.setFont (mono (21.f).withExtraKerningFactor (0.06f));
    g.setColour (pal->ledOn.withAlpha (0.16f));
    for (const auto& o : { juce::Point<float> (-1.5f, 0.f), { 1.5f, 0.f }, { 0.f, -1.5f }, { 0.f, 1.5f } })
        g.drawFittedText (text, area.translated (o.x, o.y).toNearestInt(), juce::Justification::centred, 1, 0.7f);
    g.setColour (pal->ledOn.withAlpha (0.35f));
    g.drawFittedText (text, area.expanded (0.5f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
    g.setColour (pal->ledOn);
    g.drawFittedText (text, area.toNearestInt(), juce::Justification::centred, 1, 0.7f);
}

void RetroLook::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    // Both custom boxes draw their own text; the internal label stays hidden.
    if (styleOf (box) == "screen" || dynamic_cast<ChoiceBox*> (&box) != nullptr)
    {
        label.setBounds ({});
        return;
    }
    juce::LookAndFeel_V4::positionComboBoxText (box, label);
}

//==============================================================================
juce::Rectangle<float> ChoiceBox::optionArea() const
{
    const int n = juce::jmax (1, getNumItems());
    const float optH = 20.f, gap = 3.f;
    const float total = (float) n * optH + (float) (n - 1) * gap;
    return { (float) getWidth() * 0.5f - 28.f, 32.f + (104.f - total) * 0.5f, 56.f, total };
}

void ChoiceBox::paint (juce::Graphics& g)
{
    g.setColour (captionInk);
    g.setFont (look.legend (12.0f).withExtraKerningFactor (0.06f));
    g.drawFittedText (caption, juce::Rectangle<int> (0, 0, getWidth(), 28), juce::Justification::centredBottom, 2, 0.85f);
    const auto area = optionArea();
    const float optH = 20.f, gap = 3.f;
    for (int i = 0; i < getNumItems(); ++i)
    {
        const auto opt = area.withHeight (optH).translated (0.f, (float) i * (optH + gap));
        const bool sel = getSelectedItemIndex() == i;
        g.setColour (sel ? navySel : column);
        g.fillRoundedRectangle (opt, 2.f);
        g.setColour (sel ? lilac : (isMouseOver() ? juce::Colour (0xff9aa0a8) : steel));
        g.drawRoundedRectangle (opt.reduced (0.5f), 2.f, 1.f);
        g.setColour (sel ? juce::Colour (0xffe9fff2) : juce::Colour (0xff9aa0a8));
        g.setFont (look.mono (11.f));
        g.drawText (i < shortNames.size() ? shortNames[i] : getItemText (i), opt, juce::Justification::centred);
    }
}

void ChoiceBox::mouseDown (const juce::MouseEvent& e)
{
    const auto area = optionArea();
    const float pitch = 23.f;
    const int index = (int) std::floor ((e.position.y - area.getY() + 1.5f) / pitch);
    if (index >= 0 && index < getNumItems() && e.position.y >= area.getY() - 4.f && e.position.y <= area.getBottom() + 4.f)
        setSelectedItemIndex (index, juce::sendNotificationSync);
    repaint();
}

//==============================================================================
LevelMeters::LevelMeters (LPCVoiceLabProcessor& p, RetroLook& l) : processor (p), look (l)
{
    setComponentID ("meters");
    setInterceptsMouseClicks (false, false);
}

void LevelMeters::setGlow (float intensity, float radius, float opacity, float seg)
{
    glow.setTuning (intensity, radius, look.palette().ledBloom);
    glow.setOpacity (opacity);
    segment = seg;
}

void LevelMeters::timerCallback()
{
    const float peaks[] { processor.meterVoice.load (std::memory_order_relaxed),
                          processor.meterCarrier.load (std::memory_order_relaxed),
                          processor.meterOutput.load (std::memory_order_relaxed) };
    bool changed = false;
    for (size_t i = 0; i < 3; ++i)
    {
        const float level = juce::jlimit (0.f, 1.f, (juce::Decibels::gainToDecibels (peaks[i], -60.f) + 60.f) / 60.f);
        const float next = level >= shown[i] ? level : juce::jmax (level, shown[i] - 0.035f);
        changed = changed || std::abs (next - shown[i]) > 0.001f;
        shown[i] = next;
    }
    if (changed) repaint();
}

void LevelMeters::paint (juce::Graphics& g)
{
    const auto& p = look.palette();
    constexpr int segs = 14;
    const char* names[] { "VOICE", "CARRIER", "OUTPUT" };
    const float rowH = 8.f, rowPitch = 22.f, labelW = 58.f, gap = 2.f;
    const float segW = ((float) getWidth() - labelW - 8.f - gap * (segs - 1)) / segs;
    const auto on = lpcvis::segmentColour (p.ledOn, p.ledHot, segment);
    for (int row = 0; row < 3; ++row)
    {
        const float y = 7.f + (float) row * rowPitch;
        g.setColour (captionInk);
        g.setFont (look.legend (13.5f).withExtraKerningFactor (0.12f));
        g.drawText (names[row], juce::Rectangle<float> (0.f, y - 5.f, labelW, rowH + 10.f), juce::Justification::centredLeft);
        const int lit = juce::roundToInt (shown[(size_t) row] * segs);
        const float x0 = labelW + 8.f;
        if (lit > 0)
            glow.draw (g, { x0, y, segW, rowH }, lit, { segW + gap, 0.f });
        for (int s = 0; s < segs; ++s)
        {
            g.setColour (s < lit ? (s >= segs - 2 ? p.ledHot : on) : p.ledOff);
            g.fillRoundedRectangle (x0 + (float) s * (segW + gap), y, segW, rowH, 1.f);
        }
    }
}

//==============================================================================
VisualLabPanel::VisualLabPanel (RetroLook& l) : look (l)
{
    setComponentID ("visual_lab");
    setTitle ("Visual Lab");
    for (auto* b : { &lookTab, &reactTab, &closeButton, &copyButton, &resetButton })
    {
        b->getProperties().set ("style", "lab");
        addAndMakeVisible (*b);
    }
    lookTab.onClick = [this] { showTab (false); };
    reactTab.onClick = [this] { showTab (true); };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    copyButton.onClick = [this] { juce::SystemClipboard::copyTextToClipboard (lpcvis::describe (settings)); };
    resetButton.onClick = [this]
    {
        lpcvis::VisualSettings fresh;
        setSettings (fresh);
        push();
    };
    for (size_t i = 0; i < paletteButtons.size(); ++i)
    {
        auto& b = paletteButtons[i];
        b.setButtonText (lpcvis::palettes()[i].name);
        b.getProperties().set ("style", "lab");
        b.onClick = [this, i] { settings.palette = (int) i; setSettings (settings); push(); };
        addAndMakeVisible (b);
    }
    for (size_t i = 0; i < sourceButtons.size(); ++i)
    {
        auto& b = sourceButtons[i];
        b.setButtonText (lpcvis::sourceName ((lpcvis::EnergySource) i));
        b.getProperties().set ("style", "lab");
        b.onClick = [this, i] { settings.reactive.source = (lpcvis::EnergySource) i; setSettings (settings); push(); };
        addAndMakeVisible (b);
    }
    const auto styleSlider = [] (juce::Slider& s, double lo, double hi, double step)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 58, 20);
        s.setRange (lo, hi, step);
        s.setColour (juce::Slider::trackColourId, juce::Colour (0xff6a4fd0));
        s.setColour (juce::Slider::thumbColourId, lilac);
        s.setColour (juce::Slider::backgroundColourId, juce::Colour (0xff22242a));
        s.setColour (juce::Slider::textBoxTextColourId, juce::Colour (0xffe9fff2));
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff121317));
    };
    for (size_t i = 0; i < lookSliders.size(); ++i)
    {
        const auto& c = lpcvis::tuningControls()[i];
        styleSlider (lookSliders[i], c.low, c.high, 0.01);
        lookSliders[i].setComponentID (c.id);
        lookSliders[i].onValueChange = [this, i]
        {
            if (updating) return;
            settings.values.*lpcvis::tuningControls()[i].value = (float) lookSliders[i].getValue();
            push();
        };
        lookLabels[i].setText (juce::String (c.name).toUpperCase(), juce::dontSendNotification);
        addAndMakeVisible (lookSliders[i]);
        addAndMakeVisible (lookLabels[i]);
    }
    const char* motionNames[] { "RESPONSE STRENGTH", "ATTACK (ms)", "RELEASE (ms)" };
    styleSlider (motionSliders[0], 0.0, 2.0, 0.01);
    styleSlider (motionSliders[1], 10.0, 500.0, 1.0);
    styleSlider (motionSliders[2], 50.0, 2000.0, 1.0);
    for (size_t i = 0; i < 3; ++i)
    {
        motionLabels[i].setText (motionNames[i], juce::dontSendNotification);
        motionSliders[i].onValueChange = [this]
        {
            if (updating) return;
            settings.reactive.strength = (float) motionSliders[0].getValue();
            settings.reactive.attackMs = (float) motionSliders[1].getValue();
            settings.reactive.releaseMs = (float) motionSliders[2].getValue();
            push();
        };
        addChildComponent (motionSliders[i]);
        addChildComponent (motionLabels[i]);
    }
    for (size_t i = 0; i < rangeOn.size(); ++i)
    {
        const auto& c = lpcvis::tuningControls()[lpcvis::reactiveTargets[i].control];
        rangeOn[i].setButtonText (juce::String (c.name).toUpperCase());
        rangeOn[i].setColour (juce::ToggleButton::textColourId, cream);
        rangeOn[i].setColour (juce::ToggleButton::tickColourId, lilac);
        styleSlider (rangeLow[i], c.low, c.high, 0.01);
        styleSlider (rangeHigh[i], c.low, c.high, 0.01);
        const auto update = [this, i]
        {
            if (updating) return;
            auto& r = settings.reactive.ranges[i];
            r.enabled = rangeOn[i].getToggleState();
            r.low = (float) rangeLow[i].getValue();
            r.high = (float) rangeHigh[i].getValue();
            push();
        };
        rangeOn[i].onClick = update;
        rangeLow[i].onValueChange = update;
        rangeHigh[i].onValueChange = update;
        addChildComponent (rangeOn[i]);
        addChildComponent (rangeLow[i]);
        addChildComponent (rangeHigh[i]);
    }
    for (auto* label : { &lookLabels[0] })
        juce::ignoreUnused (label);
    for (auto& label : lookLabels) { label.setColour (juce::Label::textColourId, cream); label.setFont (look.legend (13.f)); }
    for (auto& label : motionLabels) { label.setColour (juce::Label::textColourId, cream); label.setFont (look.legend (13.f)); }
    showTab (false);
}

void VisualLabPanel::setSettings (const lpcvis::VisualSettings& s)
{
    const juce::ScopedValueSetter<bool> guard (updating, true);
    settings = s;
    for (size_t i = 0; i < lookSliders.size(); ++i)
        lookSliders[i].setValue (settings.values.*lpcvis::tuningControls()[i].value, juce::dontSendNotification);
    motionSliders[0].setValue (settings.reactive.strength, juce::dontSendNotification);
    motionSliders[1].setValue (settings.reactive.attackMs, juce::dontSendNotification);
    motionSliders[2].setValue (settings.reactive.releaseMs, juce::dontSendNotification);
    for (size_t i = 0; i < rangeOn.size(); ++i)
    {
        rangeOn[i].setToggleState (settings.reactive.ranges[i].enabled, juce::dontSendNotification);
        rangeLow[i].setValue (settings.reactive.ranges[i].low, juce::dontSendNotification);
        rangeHigh[i].setValue (settings.reactive.ranges[i].high, juce::dontSendNotification);
    }
    for (size_t i = 0; i < paletteButtons.size(); ++i)
        paletteButtons[i].setToggleState ((int) i == settings.palette, juce::dontSendNotification);
    for (size_t i = 0; i < sourceButtons.size(); ++i)
        sourceButtons[i].setToggleState ((int) i == (int) settings.reactive.source, juce::dontSendNotification);
    repaint();
}

void VisualLabPanel::push()
{
    if (onChange) onChange (settings);
}

void VisualLabPanel::showTab (bool reactiveTab)
{
    reactive = reactiveTab;
    lookTab.setToggleState (! reactive, juce::dontSendNotification);
    reactTab.setToggleState (reactive, juce::dontSendNotification);
    for (auto& b : paletteButtons) b.setVisible (! reactive);
    for (auto& s : lookSliders) s.setVisible (! reactive);
    for (auto& l : lookLabels) l.setVisible (! reactive);
    for (auto& b : sourceButtons) b.setVisible (reactive);
    for (auto& s : motionSliders) s.setVisible (reactive);
    for (auto& l : motionLabels) l.setVisible (reactive);
    for (size_t i = 0; i < rangeOn.size(); ++i)
    {
        rangeOn[i].setVisible (reactive);
        rangeLow[i].setVisible (reactive);
        rangeHigh[i].setVisible (reactive);
    }
    repaint();
}

void VisualLabPanel::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xf20b0c0f));
    g.fillRoundedRectangle (r, 6.f);
    g.setColour (lilac);
    g.drawRoundedRectangle (r.reduced (0.5f), 6.f, 1.f);
    g.setColour (lilacText);
    g.setFont (look.legend (18.f).withExtraKerningFactor (0.24f));
    g.drawText ("VISUAL LAB", juce::Rectangle<int> (16, 10, 200, 26), juce::Justification::centredLeft);
    g.setColour (juce::Colour (0xff8a847c));
    g.setFont (look.mono (10.5f));
    g.drawText (reactive ? "SOURCE" : "PALETTE", juce::Rectangle<int> (16, 50, 100, 26), juce::Justification::centredLeft);
    if (reactive)
    {
        g.drawText ("TARGET", juce::Rectangle<int> (16, 182, 200, 16), juce::Justification::centredLeft);
        g.drawText ("MIN", juce::Rectangle<int> (236, 182, 160, 16), juce::Justification::centredLeft);
        g.drawText ("MAX", juce::Rectangle<int> (412, 182, 160, 16), juce::Justification::centredLeft);
    }
    g.drawText ("Saved on this computer only. Not in presets or automation.",
                juce::Rectangle<int> (16, getHeight() - 30, 360, 20), juce::Justification::centredLeft);
}

void VisualLabPanel::resized()
{
    lookTab.setBounds (180, 12, 80, 24);
    reactTab.setBounds (266, 12, 96, 24);
    closeButton.setBounds (getWidth() - 86, 12, 70, 24);
    for (size_t i = 0; i < paletteButtons.size(); ++i)
        paletteButtons[i].setBounds (110 + (int) i * 130, 50, 122, 26);
    for (size_t i = 0; i < sourceButtons.size(); ++i)
        sourceButtons[i].setBounds (110 + (int) i * 96, 50, 88, 26);
    for (size_t i = 0; i < lookSliders.size(); ++i)
    {
        const int y = 88 + (int) i * 30;
        lookLabels[i].setBounds (12, y, 220, 26);
        lookSliders[i].setBounds (232, y, getWidth() - 248, 26);
    }
    for (size_t i = 0; i < motionSliders.size(); ++i)
    {
        const int y = 88 + (int) i * 30;
        motionLabels[i].setBounds (12, y, 220, 26);
        motionSliders[i].setBounds (232, y, getWidth() - 248, 26);
    }
    for (size_t i = 0; i < rangeOn.size(); ++i)
    {
        const int y = 202 + (int) i * 32;
        rangeOn[i].setBounds (12, y, 220, 26);
        rangeLow[i].setBounds (232, y, 170, 26);
        rangeHigh[i].setBounds (408, y, getWidth() - 424, 26);
    }
    copyButton.setBounds (getWidth() - 236, getHeight() - 36, 110, 26);
    resetButton.setBounds (getWidth() - 118, getHeight() - 36, 102, 26);
}

//==============================================================================
void LPCVoiceLabEditor::setupFader (LedFader& slider, const juce::String& id, const juce::String& caption, bool main)
{
    slider.setComponentID (id);
    slider.setName (processor.apvts.getParameter (id)->getName (64));
    slider.setTitle (slider.getName());
    slider.getProperties().set ("style", "led");
    slider.getProperties().set ("caption", caption);
    slider.getProperties().set ("captionH", main ? 18 : 28);
    slider.getProperties().set ("segs", 16);
    slider.getProperties().set ("segH", main ? 5 : 4);
    slider.getProperties().set ("colW", main ? 34 : 26);
    slider.setSliderStyle (juce::Slider::LinearVertical);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, main ? 92 : 64, 16);
    slider.setColour (juce::Slider::textBoxTextColourId, purple);
    slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setMouseDragSensitivity (220);
}

LPCVoiceLabEditor::LPCVoiceLabEditor (LPCVoiceLabProcessor& p)
    : juce::AudioProcessorEditor (&p), processor (p), scope (p.analysisTap), meters (p, skin), visualLab (skin)
{
    setOpaque (true);
    setLookAndFeel (&skin);
    aluminium = juce::ImageCache::getFromMemory (BinaryData::brushedaluminium_jpg, BinaryData::brushedaluminium_jpgSize);

    for (size_t i = 0; i < controls.size(); ++i)
    {
        auto& slider = controls[i];
        const auto spec = faders[i];
        setupFader (slider, spec.id, spec.caption, i < (size_t) kMainFaders);
        slider.setDescription (spec.unit);
        addChildComponent (slider);
        attachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, spec.id, slider);
        if (juce::StringRef (spec.id) == juce::StringRef ("quality"))
        {
            slider.textFromValueFunction = [] (double value) { return juce::String (juce::roundToInt (5.0 + 95.0 * value * value)); };
            slider.valueFromTextFunction = [] (const juce::String& input)
            {
                return std::sqrt (juce::jlimit (0.0, 1.0, (input.getDoubleValue() - 5.0) / 95.0));
            };
        }
        else
        {
            slider.textFromValueFunction = [spec] (double value)
            {
                return withUnit (value * spec.scale, spec.decimals, spec.unit, spec.sign);
            };
            slider.valueFromTextFunction = [spec] (const juce::String& input) { return parseNumber (input) / spec.scale; };
        }
        slider.updateText();
    }

    for (size_t i = 0; i < tuningControls.size(); ++i)
    {
        auto& slider = tuningControls[i];
        const auto& spec = tuningSlots[i];
        setupFader (slider, spec.id, spec.caption, false);
        slider.setDescription (unitFor (spec.id));
        addChildComponent (slider);
        // The attachment also sets double-click to the parameter default.
        tuningAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, spec.id, slider);
        plainReadout (slider, unitFor (spec.id));
        slider.updateText();
    }

    for (size_t i = 0; i < wahControls.size(); ++i)
    {
        auto& slider = wahControls[i];
        const auto& spec = LPCVoiceLabProcessor::nuWahFloat[i];
        const bool main = std::find (wahMain.begin(), wahMain.end(), (int) i) != wahMain.end();
        setupFader (slider, spec.id, wahCaptions[i], main);
        slider.setDescription (spec.unit);
        addChildComponent (slider);
        wahAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, spec.id, slider);
        plainReadout (slider, spec.unit);
        slider.updateText();
    }
    {
        juce::ToggleButton* switches[] { &manualToggle, &reverseToggle, &naturalToggle };
        for (size_t i = 0; i < 3; ++i)
        {
            switches[i]->setComponentID (LPCVoiceLabProcessor::nuWahSwitch[i].first);
            switches[i]->getProperties().set ("style", "switch");
            addChildComponent (*switches[i]);
            wahSwitchAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>
                (processor.apvts, LPCVoiceLabProcessor::nuWahSwitch[i].first, *switches[i]);
        }
    }

    for (size_t i = 0; i < artControls.size(); ++i)
    {
        const auto engine = i < 12 ? Mode::talkBox : Mode::nuVo;
        const auto& spec = LPCVoiceLabProcessor::articulation[i % 12];
        const auto id = LPCVoiceLabProcessor::artId (engine, spec.key);
        auto& slider = artControls[i];
        setupFader (slider, id, artCaptions[i % 12], false);
        slider.setDescription (spec.unit);
        addChildComponent (slider);
        artAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, id, slider);
        plainReadout (slider, spec.unit);
        slider.updateText();
    }
    for (size_t e = 0; e < 2; ++e)
    {
        const auto id = LPCVoiceLabProcessor::artId (e == 0 ? Mode::talkBox : Mode::nuVo, "src");
        artSource[e] = std::make_unique<ChoiceBox> (skin);
        auto& box = *artSource[e];
        box.setComponentID (id);
        box.setTitle (processor.apvts.getParameter (id)->getName (64));
        box.caption = "FRIC SOURCE";
        box.addItemList ({ "MIC", "WHITE", "PINK", "HYBRID" }, 1);
        box.shortNames = { "MIC", "WHT", "PNK", "HYB" };
        addChildComponent (box);
        artSourceAttachments[e] = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processor.apvts, id, box);
    }

    orderChoice = std::make_unique<ChoiceBox> (skin);
    orderChoice->setName ("Order");
    orderChoice->setComponentID ("order");
    orderChoice->caption = "ORDER";
    orderChoice->addItem ("NORMAL", 1);
    orderChoice->addItem ("HIGH", 2);
    orderChoice->shortNames = { "NORMAL", "HIGH" };
    addChildComponent (*orderChoice);
    orderAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processor.apvts, "order", *orderChoice);

    unvoicedToggle.setComponentID ("unvoiced");
    retroToggle.setComponentID ("retro");
    bypassToggle.setComponentID ("bypass");
    for (auto* t : { &unvoicedToggle, &retroToggle })
    {
        t->getProperties().set ("style", "switch");
        addChildComponent (*t);
    }
    bypassToggle.getProperties().set ("style", "footswitch");
    bypassToggle.setTitle ("Bypass");
    addAndMakeVisible (bypassToggle);
    unvoicedAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (processor.apvts, "unvoiced", unvoicedToggle);
    retroAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (processor.apvts, "retro", retroToggle);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (processor.apvts, "bypass", bypassToggle);

    // Header: engine selector.
    for (auto* button : { &talkBoxButton, &nuVoButton, &nuWahButton })
    {
        button->getProperties().set ("style", "engine");
        button->setClickingTogglesState (true);
        button->setRadioGroupId (1, juce::dontSendNotification);
        addAndMakeVisible (*button);
    }
    talkBoxButton.setComponentID ("engine_talkbox");
    nuVoButton.setComponentID ("engine_nuvo");
    nuWahButton.setComponentID ("engine_nuwah");
    talkBoxButton.setTitle ("TalkBox engine");
    nuVoButton.setTitle ("NuVo engine");
    nuVoButton.setDescription ("Full-rate LPC engine");
    nuWahButton.setTitle ("NuWah engine");
    nuWahButton.setDescription ("Experimental instrument-driven vowel filter");
    talkBoxButton.onClick = [this] { processor.setVoiceMode (Mode::talkBox); refreshVoiceModeDisplay(); };
    nuVoButton.onClick = [this] { processor.setVoiceMode (Mode::nuVo); refreshVoiceModeDisplay(); };
    nuWahButton.onClick = [this] { processor.setVoiceMode (Mode::nuWah); refreshVoiceModeDisplay(); };
    processor.voiceModeChanged.addChangeListener (this);

    // Header: preset screen, MORE / LESS.
    presetChoice.setName ("Preset");
    presetChoice.setComponentID ("preset");
    presetChoice.getProperties().set ("style", "screen");
    presetChoice.setTextWhenNothingSelected ("-- MANUAL --");
    presetChoice.setMouseCursor (juce::MouseCursor::PointingHandCursor);
    addAndMakeVisible (presetChoice);
    presetChoice.onChange = [this]
    {
        const int id = presetChoice.getSelectedId();
        if (id >= 1 && id <= 3)
            applyFactoryPreset (id - 1);
        else if (id >= 100 && id < 100 + userPresets.size())
            loadPresetFromFile (userPresets.getReference (id - 100));
    };
    for (auto* b : { &prevPreset, &nextPreset })
    {
        b->getProperties().set ("style", "arrow");
        addAndMakeVisible (*b);
    }
    prevPreset.setTitle ("Previous preset");
    nextPreset.setTitle ("Next preset");
    prevPreset.onClick = [this] { stepPreset (-1); };
    nextPreset.onClick = [this] { stepPreset (1); };

    moreButton.setComponentID ("more");
    moreButton.getProperties().set ("style", "more");
    moreButton.setTitle ("Show more controls");
    moreButton.onClick = [this] { setExpanded (! expanded); };
    addAndMakeVisible (moreButton);

    programButton.setComponentID ("program");
    programButton.getProperties().set ("style", "footswitch");
    programButton.setTitle ("Next factory program");
    programButton.onClick = [this] { presetChoice.setSelectedId ((presetIndex + 1) % 3 + 1); };
    addAndMakeVisible (programButton);

    // Expanded: presets strip.
    const char* bankNames[] { "TalkBox", "NuVo", "NuWah" };
    const char* bankIds[] { "bank_talkbox", "bank_nuvo", "bank_nuwah" };
    for (int i = 0; i < 3; ++i)
    {
        auto& b = bankTabs[(size_t) i];
        b.setButtonText (bankNames[i]);
        b.setComponentID (bankIds[i]);
        b.getProperties().set ("style", "bank");
        b.onClick = [this, i] { browseBank = i; refreshTiles(); };
        addChildComponent (b);
    }
    for (int i = 0; i < 6; ++i)
    {
        auto& t = tiles[(size_t) i];
        t.setComponentID ("tile_" + juce::String (i));
        t.getProperties().set ("style", "tile");
        t.getProperties().set ("no", juce::String::formatted ("%02d", i + 1));
        t.onClick = [this, i] { pickTile (i); };
        addChildComponent (t);
    }
    for (auto* b : { &savePreset, &openPreset })
    {
        b->getProperties().set ("style", "outline");
        addChildComponent (*b);
    }
    savePreset.setComponentID ("preset_save");
    openPreset.setComponentID ("preset_load");
    savePreset.onClick = [this] { savePresetDialog(); };
    openPreset.onClick = [this] { openPresetDialog(); };

    // Expanded: advanced tabs. "adv" and "art" keep their 0.6.1 IDs.
    toneTab.setComponentID ("tab_tone");
    advButton.setComponentID ("adv");
    advButton.setTitle ("Tuning");
    artButton.setComponentID ("art");
    artButton.setTitle ("Articulation");
    for (auto* b : { &toneTab, &advButton, &artButton })
    {
        b->getProperties().set ("style", "tab");
        addChildComponent (*b);
    }
    toneTab.onClick = [this] { openTab (Tab::tone); };
    advButton.onClick = [this] { openTab (Tab::tuning); };
    artButton.onClick = [this] { openTab (Tab::articulation); };

    resetTone.setComponentID ("tone_reset");
    resetTuning.setComponentID ("tuning_reset");
    resetWah.setComponentID ("wah_reset");
    resetArticulation.setComponentID ("art_reset");
    resetTone.setTitle ("Reset tone controls");
    resetTuning.setTitle ("Reset tuning of the selected engine");
    resetWah.setTitle ("Reset NuWah tuning");
    resetArticulation.setTitle ("Reset articulation of the selected engine");
    for (auto* b : { &resetTone, &resetTuning, &resetWah, &resetArticulation })
    {
        b->getProperties().set ("style", "outline");
        addChildComponent (*b);
    }
    resetTone.onClick = [this] { resetParameters ({ "fricative", "lowend", "grit", "bandwidth", "order", "unvoiced", "retro" }); };
    resetTuning.onClick = [this] { processor.resetTuning (processor.getVoiceMode()); };
    resetWah.onClick = [this]
    {
        resetParameters ({ "nuwah_attack", "nuwah_release", "nuwah_smoothing", "nuwah_size",
                           "nuwah_manual", "nuwah_reverse", "nuwah_natural" });
    };
    resetArticulation.onClick = [this] { processor.resetArticulation (processor.getVoiceMode()); };

    artNote.setComponentID ("art_note");
    artNote.setText ("Articulation applies to TalkBox and NuVo. Switch engine to edit it.", juce::dontSendNotification);
    artNote.setFont (skin.legend (17.f));
    artNote.setColour (juce::Label::textColourId, greyInk);
    addChildComponent (artNote);

    presetMessage.setJustificationType (juce::Justification::centredLeft);
    presetMessage.setColour (juce::Label::textColourId, greyInk);
    presetMessage.setFont (skin.mono (11.5f));
    addAndMakeVisible (presetMessage);

    // Visualiser, meters, hidden VISUAL LAB.
    scope.setFonts (skin.legend (13.f), skin.mono (11.f));
    scope.onFrame = [this] (double seconds) { reactiveFrame (seconds); };
    addAndMakeVisible (scope);
    addChildComponent (meters);
    logo.onUnlock = [this] { setVisualLabOpen (true); };
    addAndMakeVisible (logo);
    visualLab.onChange = [this] (const lpcvis::VisualSettings& s) { setVisualSettings (s, true); };
    visualLab.onClose = [this] { setVisualLabOpen (false); };
    addChildComponent (visualLab);

    lpcvis::preferences::load (visuals);
    setVisualSettings (visuals);

    lastMode = processor.getVoiceMode();
    browseBank = (int) lastMode;
    refreshPresetList();
    setSize (kWidth, kSimpleHeight);
    refreshVoiceModeDisplay();
    lastBypass = processor.apvts.getRawParameterValue ("bypass")->load() >= 0.5f;
    skin.setDimmed (lastBypass);
    startTimerHz (10);
}

LPCVoiceLabEditor::~LPCVoiceLabEditor()
{
    processor.voiceModeChanged.removeChangeListener (this);
    stopTimer();
    if (visualsDirty) lpcvis::preferences::save (lpcvis::preferences::toText (visuals));
    setLookAndFeel (nullptr);
}

//==============================================================================
void LPCVoiceLabEditor::setVisualSettings (const lpcvis::VisualSettings& s, bool save)
{
    visuals = s;
    visuals.palette = juce::jlimit (0, (int) lpcvis::palettes().size() - 1, visuals.palette);
    scope.setPalette (lpcvis::palettes()[(size_t) visuals.palette]);
    if (visualLab.isVisible()) visualLab.setSettings (visuals);
    lastLedOpacity = lastVuOpacity = -1.f;
    reactiveFrame (0.0);
    if (save) visualsDirty = true;
    repaint();
}

// Called once per visualiser frame with measured energy: drives the five
// reactive targets between their limits. Rendering only.
void LPCVoiceLabEditor::reactiveFrame (double seconds)
{
    const auto& r = visuals.reactive;
    const float energy = follower.advance (scope.measuredEnergy (r.source), seconds, r.attackMs, r.releaseMs);
    const auto live = lpcvis::effectiveTuning (visuals.values, r, energy);
    const auto& led = r.ranges[3];
    const auto& vu = r.ranges[4];
    const float ledOpacity = led.enabled ? (led.high > 0.f ? live.ledBloom / led.high : 0.f) : 1.f;
    const float vuOpacity = vu.enabled ? (vu.high > 0.f ? live.vuBloom / vu.high : 0.f) : 1.f;
    applyVisuals (live, ledOpacity, vuOpacity);
}

void LPCVoiceLabEditor::applyVisuals (const lpcvis::VisualTuning& live, float ledOpacity, float vuOpacity)
{
    const auto& r = visuals.reactive;
    const auto& pal = lpcvis::palettes()[(size_t) visuals.palette];
    // Cached glow sprites render at the range maximum and are faded, so audio
    // motion never re-renders them (as RMX VIS-05).
    const float ledIntensity = r.ranges[3].enabled ? r.ranges[3].high : live.ledBloom;
    const float vuIntensity = r.ranges[4].enabled ? r.ranges[4].high : live.vuBloom;
    scope.setTuning (live);
    scope.setLedGlow (ledIntensity, live.ledRadius, ledOpacity);
    meters.setGlow (vuIntensity, live.vuRadius, vuOpacity, live.vuSegment);
    const float quantised = std::round (ledOpacity * 50.f) / 50.f;
    const bool ledChanged = quantised != lastLedOpacity || live.ledSegment != lastLive.ledSegment
                         || live.ledRadius != lastLive.ledRadius || ledIntensity != lastLive.ledBloom;
    skin.setLedState (pal, live.ledSegment, ledIntensity, live.ledRadius, quantised);
    lastLive = live;
    lastLive.ledBloom = ledIntensity;
    if (ledChanged)
    {
        lastLedOpacity = quantised;
        repaintLeds();
    }
    lastVuOpacity = vuOpacity;
}

void LPCVoiceLabEditor::repaintLeds()
{
    for (auto* c : getChildren())
        if (c->isVisible() && dynamic_cast<LedFader*> (c) != nullptr)
            c->repaint();
}

void LPCVoiceLabEditor::setVisualLabOpen (bool open)
{
    if (open)
    {
        visualLab.setSettings (visuals);
        visualLab.setBounds (180, 64, 600, 430);
        visualLab.toFront (false);
    }
    visualLab.setVisible (open);
}

//==============================================================================
juce::File LPCVoiceLabEditor::presetFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("solidtakes").getChildFile ("LPC Voice Lab").getChildFile ("Presets");
}

void LPCVoiceLabEditor::refreshPresetList()
{
    const auto folder = presetFolder();
    userPresets.clear();
    userModes.clear();
    if (folder.isDirectory())
        folder.findChildFiles (userPresets, juce::File::findFiles, false, "*.lpcpreset");
    userPresets.sort();
    for (const auto& file : userPresets)
    {
        Mode mode = Mode::talkBox;
        if (file.getSize() < 1 << 20)
            if (auto xml = juce::XmlDocument::parse (file))
            {
                const auto m = xml->getStringAttribute ("voiceMode");
                mode = m == "NuVo" ? Mode::nuVo : m == "NuWah" ? Mode::nuWah : Mode::talkBox;
            }
        userModes.add (mode);
    }

    presetChoice.clear (juce::dontSendNotification);
    presetChoice.addSectionHeading (juce::CharPointer_UTF8 ("FACTORY \xc2\xb7 TALKBOX"));
    presetChoice.addItem ("01 CLASSIC", 1);
    presetChoice.addItem ("02 RETRO", 2);
    presetChoice.addItem ("03 ARTICULATE", 3);
    if (! userPresets.isEmpty())
    {
        presetChoice.addSeparator();
        presetChoice.addSectionHeading ("USER PATCHES");
        for (int i = 0; i < userPresets.size(); ++i)
            presetChoice.addItem (userPresets.getReference (i).getFileNameWithoutExtension().toUpperCase(), i + 100);
    }
    if (presetIndex >= 0)
        presetChoice.setSelectedId (presetIndex + 1, juce::dontSendNotification);
    refreshTiles();
}

void LPCVoiceLabEditor::refreshTiles()
{
    const char* factory[] { "CLASSIC", "RETRO", "ARTICULATE" };
    juce::Array<int> mine;
    for (int i = 0; i < userPresets.size(); ++i)
        if ((int) userModes[i] == browseBank) mine.add (i);
    int user = 0;
    for (int i = 0; i < 6; ++i)
    {
        auto& t = tileContent[(size_t) i];
        t = {};
        if (browseBank == 0 && i < 3)
        {
            t.name = factory[i];
            t.kind = "FACTORY";
            t.factory = i;
        }
        else
        {
            t.kind = "USER";
            if (user < mine.size())
            {
                t.file = userPresets.getReference (mine[user++]);
                t.name = t.file.getFileNameWithoutExtension().toUpperCase().substring (0, 13);
            }
            else
                t.name = "EMPTY";
        }
        auto& b = tiles[(size_t) i];
        b.setButtonText (t.name);
        b.getProperties().set ("kind", t.kind);
        b.getProperties().set ("empty", t.factory < 0 && t.file == juce::File());
        b.setTitle (t.kind + " preset " + t.name);
        const bool on = (t.factory >= 0 && t.factory == presetIndex)
                     || (t.file != juce::File() && t.file == currentPresetFile);
        b.setToggleState (on, juce::dontSendNotification);
        b.repaint();
    }
    for (int i = 0; i < 3; ++i)
        bankTabs[(size_t) i].setToggleState (i == browseBank, juce::dontSendNotification);
}

void LPCVoiceLabEditor::pickTile (int i)
{
    const auto& t = tileContent[(size_t) i];
    if (t.factory >= 0)
        presetChoice.setSelectedId (t.factory + 1);
    else if (t.file != juce::File())
        loadPresetFromFile (t.file);
    else
        presetMessage.setText (juce::CharPointer_UTF8 ("EMPTY SLOT \xc2\xb7 SAVE stores the current sound as a user preset"),
                               juce::dontSendNotification);
}

void LPCVoiceLabEditor::stepPreset (int delta)
{
    juce::Array<int> ids { 1, 2, 3 };
    for (int i = 0; i < userPresets.size(); ++i) ids.add (100 + i);
    const int current = ids.indexOf (presetChoice.getSelectedId());
    const int next = current < 0 ? (delta > 0 ? 0 : ids.size() - 1) : (current + delta + ids.size()) % ids.size();
    presetChoice.setSelectedId (ids[next]);
}

void LPCVoiceLabEditor::showPresetFile (const juce::File& file)
{
    const int index = userPresets.indexOf (file);
    if (index >= 0)
        presetChoice.setSelectedId (index + 100, juce::dontSendNotification);
    else
        presetChoice.setText (file.getFileNameWithoutExtension().toUpperCase(), juce::dontSendNotification);
}

void LPCVoiceLabEditor::showPresetError (const juce::String& message) const
{
    juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "LPC Voice Lab presets", message);
}

void LPCVoiceLabEditor::savePresetDialog()
{
    const auto folder = presetFolder();
    if (auto result = folder.createDirectory(); result.failed())
    {
        showPresetError ("Cannot create preset directory: " + result.getErrorMessage());
        return;
    }
    presetChooser = std::make_unique<juce::FileChooser> (
        "Save LPC Voice Lab patch", folder.getChildFile ("My Patch.lpcpreset"), "*.lpcpreset");
    juce::Component::SafePointer<LPCVoiceLabEditor> self (this);
    presetChooser->launchAsync (juce::FileBrowserComponent::saveMode
                               | juce::FileBrowserComponent::canSelectFiles
                               | juce::FileBrowserComponent::warnAboutOverwriting,
        [self] (const juce::FileChooser& chooser)
        {
            if (self != nullptr && chooser.getResult() != juce::File())
                self->savePresetToFile (chooser.getResult());
        });
}

void LPCVoiceLabEditor::openPresetDialog()
{
    presetChooser = std::make_unique<juce::FileChooser> ("Open LPC Voice Lab patch", presetFolder(), "*.lpcpreset");
    juce::Component::SafePointer<LPCVoiceLabEditor> self (this);
    presetChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [self] (const juce::FileChooser& chooser)
        {
            if (self != nullptr && chooser.getResult() != juce::File())
                self->loadPresetFromFile (chooser.getResult());
        });
}

void LPCVoiceLabEditor::savePresetToFile (juce::File target)
{
    if (! target.hasFileExtension (".lpcpreset"))
        target = target.withFileExtension (".lpcpreset");

    auto xml = processor.captureStateXml();
    if (xml == nullptr)
    {
        showPresetError ("Could not capture current parameter state.");
        return;
    }
    xml->setAttribute ("lpcVoiceLabPresetVersion", 1);
    xml->setAttribute ("presetName", target.getFileNameWithoutExtension());

    // Write to a temporary sibling and replace on success, avoiding half
    // written/invalid presets after a failed write.
    juce::TemporaryFile temporary (target);
    if (! temporary.getFile().replaceWithText (xml->toString())
        || ! temporary.overwriteTargetFileWithTemporary())
    {
        showPresetError ("Could not save preset: " + target.getFullPathName());
        return;
    }
    presetIndex = -1;
    currentPresetFile = target;
    refreshPresetList();
    showPresetFile (target);
    presetMessage.setText (juce::String (juce::CharPointer_UTF8 ("SAVED \xc2\xb7 ")) + target.getFileName(), juce::dontSendNotification);
}

void LPCVoiceLabEditor::loadPresetFromFile (const juce::File& file)
{
    if (! file.existsAsFile() || ! file.hasFileExtension (".lpcpreset"))
    {
        showPresetError ("Please choose a saved .lpcpreset file.");
        return;
    }
    auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr
        || ! xml->hasTagName (processor.apvts.state.getType().toString())
        || xml->getIntAttribute ("lpcVoiceLabPresetVersion", 0) != 1)
    {
        showPresetError ("This file is not a compatible LPC Voice Lab preset.");
        return;
    }
    if (! processor.restoreStateXml (*xml))
    {
        showPresetError ("The preset contains invalid parameter data.");
        return;
    }
    // Updates every saved parameter and the engine; the DAW's own state
    // mechanism stays separate and unchanged.
    presetIndex = -1;
    currentPresetFile = file;
    showPresetFile (file);
    presetMessage.setText (juce::String (juce::CharPointer_UTF8 ("LOADED \xc2\xb7 ")) + file.getFileName(), juce::dontSendNotification);
    refreshVoiceModeDisplay();
    refreshTiles();
    repaint();
}

void LPCVoiceLabEditor::applyFactoryPreset (int index)
{
    presetIndex = index;
    currentPresetFile = juce::File();
    processor.applyFactoryPreset (index);
    presetMessage.setText (juce::CharPointer_UTF8 ("FACTORY PRESET \xc2\xb7 GAIN TRIMS PRESERVED"), juce::dontSendNotification);
    refreshVoiceModeDisplay();
    refreshTiles();
    repaint();
}

void LPCVoiceLabEditor::resetParameters (const juce::StringArray& ids)
{
    for (const auto& id : ids)
        if (auto* parameter = processor.apvts.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->getDefaultValue());
            parameter->endChangeGesture();
        }
}

//==============================================================================
void LPCVoiceLabEditor::setExpanded (bool open)
{
    if (expanded == open) return;
    expanded = open;
    moreButton.setButtonText (expanded ? "LESS" : "MORE");
    moreButton.setToggleState (expanded, juce::dontSendNotification);
    moreButton.setTitle (expanded ? "Show fewer controls" : "Show more controls");
    setSize (kWidth, expanded ? kExpandedHeight : kSimpleHeight);
    refreshVoiceModeDisplay();
}

void LPCVoiceLabEditor::openTab (Tab next)
{
    tab = next;
    if (! expanded)
    {
        expanded = true;
        moreButton.setButtonText ("LESS");
        moreButton.setToggleState (true, juce::dontSendNotification);
        setSize (kWidth, kExpandedHeight);
    }
    refreshVoiceModeDisplay();
}

void LPCVoiceLabEditor::refreshVoiceModeDisplay()
{
    const auto mode = processor.getVoiceMode();
    const bool isNuVo = mode == Mode::nuVo;
    const bool isWah = mode == Mode::nuWah;
    talkBoxButton.setToggleState (! isNuVo && ! isWah, juce::dontSendNotification);
    nuVoButton.setToggleState (isNuVo, juce::dontSendNotification);
    nuWahButton.setToggleState (isWah, juce::dontSendNotification);
    if (mode != lastMode)
    {
        lastMode = mode;
        browseBank = (int) mode;
        refreshTiles();
    }
    scope.setEngineName (isWah ? "NUWAH" : isNuVo ? "NUVO" : "TALKBOX");

    const bool tone = expanded && tab == Tab::tone;
    const bool tuning = expanded && tab == Tab::tuning;
    const bool art = expanded && tab == Tab::articulation;

    for (size_t i = 0; i < controls.size(); ++i)
        controls[i].setVisible (i < (size_t) kMainFaders ? ! isWah : tone);
    for (size_t i = 0; i < wahControls.size(); ++i)
    {
        const bool main = std::find (wahMain.begin(), wahMain.end(), (int) i) != wahMain.end();
        wahControls[i].setVisible (isWah && (main || tuning));
    }
    for (auto* c : std::initializer_list<juce::Component*> { orderChoice.get(), &unvoicedToggle, &retroToggle })
        c->setVisible (tone);
    for (auto* c : std::initializer_list<juce::Component*> { &manualToggle, &reverseToggle, &naturalToggle })
        c->setVisible (tuning && isWah);
    for (size_t i = 0; i < tuningControls.size(); ++i)
        tuningControls[i].setVisible (tuning && ! isWah && tuningSlots[i].nuVo == isNuVo);
    for (size_t i = 0; i < artControls.size(); ++i)
        artControls[i].setVisible (art && ! isWah && (i >= 12) == isNuVo);
    artSource[0]->setVisible (art && ! isWah && ! isNuVo);
    artSource[1]->setVisible (art && isNuVo);
    artNote.setVisible (art && isWah);

    for (auto* c : std::initializer_list<juce::Component*> { &toneTab, &advButton, &artButton, &meters, &savePreset, &openPreset })
        c->setVisible (expanded);
    for (auto& b : bankTabs) b.setVisible (expanded);
    for (auto& t : tiles) t.setVisible (expanded);
    toneTab.setToggleState (tone, juce::dontSendNotification);
    advButton.setToggleState (tuning, juce::dontSendNotification);
    artButton.setToggleState (art, juce::dontSendNotification);
    resetTone.setVisible (tone);
    resetTuning.setVisible (tuning && ! isWah);
    resetWah.setVisible (tuning && isWah);
    resetArticulation.setVisible (art && ! isWah);

    // Main faders: 16 segments in simple mode, 12 when expanded.
    const int segs = expanded ? 12 : 16;
    // The slider caches its layout in its own resized(), so it must re-run when the
    // segment count changes even if its bounds were already set for the new size.
    for (size_t i = 0; i < (size_t) kMainFaders; ++i) controls[i].getProperties().set ("segs", segs);
    for (const int i : wahMain) wahControls[(size_t) i].getProperties().set ("segs", segs);
    resized();
    for (size_t i = 0; i < (size_t) kMainFaders; ++i) controls[i].resized();
    for (const int i : wahMain) wahControls[(size_t) i].resized();
    repaint();
}

void LPCVoiceLabEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshVoiceModeDisplay();
}

void LPCVoiceLabEditor::timerCallback()
{
    const bool bypassed = processor.apvts.getRawParameterValue ("bypass")->load() >= 0.5f;
    if (bypassed != lastBypass)
    {
        lastBypass = bypassed;
        skin.setDimmed (bypassed);
        repaintLeds();
        presetChoice.repaint();
    }
    if (visualsDirty)
    {
        visualsDirty = false;
        lpcvis::preferences::save (lpcvis::preferences::toText (visuals));
    }
}

//==============================================================================
void LPCVoiceLabEditor::rebuildBackground (float scale)
{
    const int w = getWidth(), h = getHeight();
    background = juce::Image (juce::Image::RGB, juce::roundToInt ((float) w * scale), juce::roundToInt ((float) h * scale), false);
    backgroundScale = scale;
    juce::Graphics g (background);
    g.addTransform (juce::AffineTransform::scale (scale));
    const juce::Rectangle<float> all (0.f, 0.f, (float) w, (float) h);

    // Brushed aluminium photograph, cropped to fill.
    if (aluminium.isValid())
    {
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (aluminium, all, juce::RectanglePlacement::fillDestination);
    }
    else
    {
        g.setColour (juce::Colour (0xffc4c7cb));
        g.fillAll();
    }
    // Machined edge.
    g.setColour (juce::Colours::white.withAlpha (0.35f));
    g.drawRect (all, 1.f);
    g.setColour (juce::Colours::black.withAlpha (0.18f));
    g.drawRect (all.reduced (1.f), 1.f);

    // Wordmark: LPC (cream, shadowed for legibility) + VOICE LAB (purple).
    {
        const auto lpc = skin.legend (30.f).withExtraKerningFactor (0.08f);
        g.setFont (lpc);
        g.setColour (juce::Colours::black.withAlpha (0.30f));
        g.drawText ("LPC", juce::Rectangle<float> (32.f, 22.5f, 70.f, 40.f), juce::Justification::centredLeft);
        g.setColour (cream);
        g.drawText ("LPC", juce::Rectangle<float> (32.f, 21.f, 70.f, 40.f), juce::Justification::centredLeft);
        g.setColour (purple);
        g.setFont (skin.legend (15.f).withExtraKerningFactor (0.32f));
        g.drawText ("VOICE LAB", juce::Rectangle<float> (88.f, 28.f, 110.f, 30.f), juce::Justification::centredLeft);
    }
    // Engine selector pill.
    {
        const juce::Rectangle<float> pill (212.f, 20.f, 306.f, 44.f);
        g.setColour (navy);
        g.fillRoundedRectangle (pill, 5.f);
        g.setColour (steel);
        g.drawRoundedRectangle (pill.reduced (0.5f), 5.f, 1.f);
    }
    // Preset screen: dark green glass, purple 2 px bezel.
    {
        const juce::Rectangle<float> glass (582.f, 22.f, 238.f, 40.f);
        g.setColour (screen);
        g.fillRoundedRectangle (glass, 4.f);
        g.setColour (juce::Colours::white.withAlpha (0.04f));
        g.fillRoundedRectangle (glass.reduced (3.f).withHeight (12.f), 2.f);
        g.setColour (purple);
        g.drawRoundedRectangle (glass.reduced (1.f), 4.f, 2.f);
    }

    if (expanded)
    {
        const auto panel = [&g] (juce::Rectangle<float> r)
        {
            g.setColour (juce::Colours::white.withAlpha (0.28f));
            g.fillRoundedRectangle (r, 6.f);
            g.setColour (steel);
            g.drawRoundedRectangle (r.reduced (0.5f), 6.f, 1.f);
        };
        panel ({ 32.f, 560.f, 896.f, 80.f });
        panel ({ 32.f, 652.f, 896.f, 252.f });
        g.setColour (juce::Colour (0xff9a9ea6));
        g.drawHorizontalLine (690, 33.f, 927.f);
        g.setColour (purple);
        g.setFont (skin.legend (14.5f).withExtraKerningFactor (0.18f));
        g.drawText ("PRESETS", juce::Rectangle<float> (46.f, 566.f, 92.f, 18.f), juce::Justification::centredLeft);
    }

    g.setColour (greyInk);
    g.setFont (skin.mono (10.5f));
    g.drawText ("ALPHA 0.7.0", juce::Rectangle<float> (728.f, (float) h - 22.f, 200.f, 16.f), juce::Justification::centredRight);
}

void LPCVoiceLabEditor::paint (juce::Graphics& g)
{
    const float scale = juce::jlimit (1.f, 4.f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (! background.isValid() || background.getHeight() != juce::roundToInt ((float) getHeight() * scale)
        || std::abs (scale - backgroundScale) > 0.01f)
        rebuildBackground (scale);
    g.drawImageTransformed (background, juce::AffineTransform::scale (1.f / backgroundScale));

    if (expanded)
    {
        const auto mode = processor.getVoiceMode();
        const juce::String name = mode == Mode::nuWah ? "NUWAH" : mode == Mode::nuVo ? "NUVO" : "TALKBOX";
        g.setColour (greyInk);
        g.setFont (skin.mono (11.5f));
        g.drawText (tab == Tab::tone ? juce::String (juce::CharPointer_UTF8 ("SHARED \xc2\xb7 ALL ENGINES")) : "EDITING " + name,
                    juce::Rectangle<int> (560, 660, 260, 24), juce::Justification::centredRight);
    }
}

void LPCVoiceLabEditor::layoutAdvanced (const std::vector<juce::Component*>& items)
{
    constexpr int pitch = 66, w = 62, top = 704, h = 152;
    const int total = (int) items.size() * pitch - 4;
    const int x0 = juce::jmax (44, 480 - total / 2);
    for (size_t i = 0; i < items.size(); ++i)
        items[i]->setBounds (x0 + (int) i * pitch, top, w, h);
}

void LPCVoiceLabEditor::resized()
{
    background = {};
    logo.setBounds (28, 18, 172, 46);
    talkBoxButton.setBounds (216, 24, 108, 36);
    nuVoButton.setBounds (326, 24, 88, 36);
    nuWahButton.setBounds (416, 24, 98, 36);
    prevPreset.setBounds (586, 26, 28, 32);
    nextPreset.setBounds (788, 26, 28, 32);
    presetChoice.setBounds (614, 24, 174, 36);
    moreButton.setBounds (836, 22, 92, 40);

    const int plot = expanded ? 200 : 170;
    scope.setPlotHeight (plot);
    scope.setBounds (32, 76, 896, lpcvis::VoiceScope::totalHeightFor (plot));
    const int faderTop = scope.getBottom() + 12;
    const int mainH = 18 + 4 + (expanded ? 12 : 16) * 7 - 2 + 8 + 4 + 16;
    std::vector<juce::Component*> main;
    for (size_t i = 0; i < (size_t) kMainFaders; ++i) main.push_back (&controls[i]);
    std::vector<juce::Component*> wahRow;
    for (const int i : wahMain) wahRow.push_back (&wahControls[(size_t) i]);
    for (size_t i = 0; i < 6; ++i)
    {
        main[i]->setBounds (32 + (int) i * 102, faderTop, 92, mainH);
        wahRow[i]->setBounds (32 + (int) i * 102, faderTop, 92, mainH);
    }

    if (expanded)
    {
        programButton.setBounds (656, faderTop + 22, 54, 104);
        bypassToggle.setBounds (712, faderTop + 22, 54, 104);
        meters.setBounds (776, faderTop + 26, 152, 66);
    }
    else
    {
        programButton.setBounds (742, faderTop + 44, 88, 120);
        bypassToggle.setBounds (840, faderTop + 44, 88, 120);
        meters.setBounds ({});
    }
    presetMessage.setBounds (32, getHeight() - 24, 680, 18);

    // Presets strip.
    for (int i = 0; i < 3; ++i) bankTabs[(size_t) i].setBounds (44, 586 + i * 17, 92, 16);
    for (int i = 0; i < 6; ++i) tiles[(size_t) i].setBounds (144 + i * 118, 572, 112, 56);
    savePreset.setBounds (856, 572, 62, 25);
    openPreset.setBounds (856, 603, 62, 25);

    // Advanced panel.
    toneTab.setBounds (42, 652, 74, 38);
    advButton.setBounds (118, 652, 90, 38);
    artButton.setBounds (210, 652, 136, 38);
    for (auto* b : { &resetTone, &resetTuning, &resetWah, &resetArticulation })
        b->setBounds (842, 658, 74, 26);
    artNote.setBounds (52, 712, 760, 40);

    const auto mode = processor.getVoiceMode();
    if (tab == Tab::tone)
        layoutAdvanced ({ orderChoice.get(), &unvoicedToggle, &retroToggle,
                          &controls[6], &controls[7], &controls[8], &controls[9] });
    else if (tab == Tab::tuning && mode == Mode::nuWah)
        layoutAdvanced ({ &wahControls[1], &wahControls[2], &wahControls[5], &wahControls[7],
                          &manualToggle, &reverseToggle, &naturalToggle });
    else if (tab == Tab::tuning)
    {
        const bool isNuVo = mode == Mode::nuVo;
        std::vector<juce::Component*> items (isNuVo ? 9 : 8, nullptr);
        for (size_t i = 0; i < tuningControls.size(); ++i)
            if (tuningSlots[i].nuVo == isNuVo) items[(size_t) tuningSlots[i].slot] = &tuningControls[i];
        layoutAdvanced (items);
    }
    else if (mode != Mode::nuWah)
    {
        const size_t base = mode == Mode::nuVo ? 12 : 0;
        std::vector<juce::Component*> items;
        for (size_t i = 0; i < 12; ++i) items.push_back (&artControls[base + i]);
        items.push_back (artSource[mode == Mode::nuVo ? 1 : 0].get());
        layoutAdvanced (items);
    }
    if (visualLab.isVisible()) visualLab.setBounds (180, 64, 600, 430);
}

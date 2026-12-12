#include "PluginEditor.h"

#include "BinaryData.h"

#include <cmath>

// Alpha 0.7.1 GUI. Lighting and frame follow the owner-approved black + cyan
// mockup; the in-screen layout follows the approved compact design (main view
// = visualiser + four 8-segment readouts; MORE opens an aluminium drawer with
// one black bay). Parameter IDs, ranges, attachments and the preset file
// format are unchanged from Alpha 0.6.1.

namespace
{
    using Mode = LPCVoiceLabProcessor::VoiceMode;

    const juce::Colour chassis    { 0xff050607 };
    const juce::Colour cell       { 0xff020304 };
    const juce::Colour cellEdge   { 0xff1a1f24 };
    const juce::Colour pillEdge   { 0xff23282d };
    const juce::Colour labelInk      { 0xff8e99a3 };
    const juce::Colour lilacLabel { 0xffb49bff };
    const juce::Colour lilac      { 0xff9b6bff };
    const juce::Colour lilacText  { 0xffcbb6ff };
    const juce::Colour navySel    { 0xff1b1640 };
    const juce::Colour bright     { 0xffe8fbff };
    const juce::Colour body       { 0xffdfe6ea };
    const juce::Colour outlineEdge{ 0xff3a4249 };
    const juce::Colour outlineInk { 0xffb9c3cb };
    const juce::Colour optionBg   { 0xff0b0f12 };
    const juce::Colour optionEdge { 0xff1f262c };
    const juce::Colour optionSel  { 0xff04161c };
    const juce::Colour optionInk  { 0xff6b757e };
    const juce::Colour ghost      { 0xff0a1c22 };
    const juce::Colour ledDark    { 0xff1c2a30 };
    const juce::Colour stepInk    { 0xff3e5560 };
    const juce::Colour arrowInk   { 0xff7fe9ff };
    const juce::Colour cream      { 0xffece6dc };

    struct Fader { const char* id; const char* caption; const char* unit; double scale; int decimals; bool sign; };

    // Six main readouts (Wet and Dry hidden), then the four TONE faders. IDs unchanged.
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
    constexpr std::array<int, 4> shownMain { 0, 1, 2, 5 };

    // TUNING: id, caption, NuVo?, display slot.
    struct TuningSlot { const char* id; const char* caption; bool nuVo; int slot; };
    constexpr std::array<TuningSlot, 17> tuningSlots {{
        { "nuvo_width", "FORMANT WIDTH", true, 0 }, { "nuvo_nasal", "NASAL REDUCE", true, 1 },
        { "nuvo_tilt", "SPECTRAL TILT", true, 2 }, { "nuvo_shift", "FORMANT SHIFT", true, 3 },
        { "nuvo_resonance", "RESONANCE", true, 4 }, { "nuvo_presence", "PRESENCE", true, 5 },
        { "nuvo_fricative", "NUVO FRICATIVE", true, 8 },
        { "nuvo_response", "LPC RESPONSE", true, 6 }, { "nuvo_smoothing", "LPC SMOOTHING", true, 7 },
        { "tb_width", "FORMANT WIDTH", false, 0 }, { "tb_nasal", "NASAL REDUCE", false, 1 },
        { "tb_tilt", "SPECTRAL TILT", false, 2 }, { "tb_shift", "FORMANT SHIFT", false, 3 },
        { "tb_resonance", "RESONANCE", false, 4 }, { "tb_presence", "PRESENCE", false, 5 },
        { "tb_response", "LPC RESPONSE", false, 6 }, { "tb_smoothing", "LPC SMOOTHING", false, 7 } }};

    constexpr std::array<const char*, 12> artCaptions {
        "R RESONANCE", "TRILL DEPTH", "TRILL SENS", "PLOSIVE PUNCH", "PLOSIVE BODY", "PLOSIVE SNAP",
        "PLOSIVE DECAY", "NOISE COLOUR", "NOISE BLEND", "MID FRICATIVE", "HIGH SIBILANCE", "ART SENSITIVITY" };

    // NuWah: Sens, Sweep, Mouth, Resonance (+ hidden Wet, Dry) are readouts;
    // Attack, Release, Smoothing, Size are the NUWAH ENVELOPE faders.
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

    // Readout formatting shared by the tuning, articulation and NuWah controls.
    void plainReadout (juce::Slider& slider, const juce::String& unit)
    {
        const bool sign = unit.startsWith ("dB") || unit == "st";
        slider.textFromValueFunction = [unit, sign] (double v)
        {
            return withUnit (v, std::abs (v) >= 100.0 ? 0 : 1, unit, sign);
        };
        slider.valueFromTextFunction = [] (const juce::String& input) { return parseNumber (input); };
    }

    float textWidth (const juce::Font& f, const juce::String& t) { return juce::GlyphArrangement::getStringWidth (f, t); }

    void glowText (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, juce::Justification j, juce::Colour c)
    {
        g.setColour (c.withAlpha (0.22f));
        for (const auto& o : { juce::Point<float> (-1.f, 0.f), { 1.f, 0.f }, { 0.f, -1.f }, { 0.f, 1.f } })
            g.drawText (text, area.translated (o.x, o.y), j, false);
        g.setColour (c);
        g.drawText (text, area, j, false);
    }

    void drawLed (juce::Graphics& g, juce::Rectangle<float> led, juce::Colour c, bool lit)
    {
        if (lit)
        {
            g.setColour (c.withAlpha (0.25f));
            g.fillEllipse (led.expanded (4.f));
            g.setColour (c.withAlpha (0.45f));
            g.fillEllipse (led.expanded (1.5f));
        }
        g.setColour (lit ? c : ledDark);
        g.fillEllipse (led);
    }

    // Renders a component's look into a cached image at physical pixel scale.
    template <typename Fn>
    void drawCached (juce::Graphics& g, juce::Component& c, juce::Image& cache, juce::String& key,
                     const juce::String& state, Fn&& render)
    {
        const float scale = juce::jlimit (1.f, 4.f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const auto fullKey = state + "|" + juce::String (c.getWidth()) + "x" + juce::String (c.getHeight()) + "@" + juce::String (scale, 2);
        if (! cache.isValid() || fullKey != key)
        {
            cache = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt ((float) c.getWidth() * scale)),
                                 juce::jmax (1, juce::roundToInt ((float) c.getHeight() * scale)), true);
            juce::Graphics ig (cache);
            ig.addTransform (juce::AffineTransform::scale (scale));
            render (ig);
            key = fullKey;
        }
        g.drawImageTransformed (cache, juce::AffineTransform::scale (1.f / scale));
    }
}

//==============================================================================
namespace sevenseg
{
    namespace
    {
        // Segment outlines in a 22 x 36 cell, before the 6 degree italic.
        const std::array<juce::Path, 7>& segments()
        {
            static const std::array<juce::Path, 7> paths = []
            {
                const std::vector<std::vector<float>> pts {
                    { 5, 1, 16, 1, 14, 3.6f, 7, 3.6f },                         // a
                    { 17, 2, 17, 16.5f, 14.6f, 15, 14.6f, 4.4f },               // b
                    { 17, 19.5f, 17, 34, 14.6f, 31.6f, 14.6f, 21 },             // c
                    { 7, 32.4f, 14, 32.4f, 16, 35, 5, 35 },                     // d
                    { 4, 19.5f, 6.4f, 21, 6.4f, 31.6f, 4, 34 },                 // e
                    { 4, 2, 6.4f, 4.4f, 6.4f, 15, 4, 16.5f },                   // f
                    { 5, 18, 7, 16.6f, 14, 16.6f, 16, 18, 14, 19.4f, 7, 19.4f } // g
                };
                std::array<juce::Path, 7> out;
                const auto italic = juce::AffineTransform::shear (-0.1051f, 0.f).translated (1.f, 0.f);
                for (size_t s = 0; s < 7; ++s)
                {
                    juce::Path p;
                    p.startNewSubPath (pts[s][0], pts[s][1]);
                    for (size_t i = 2; i < pts[s].size(); i += 2) p.lineTo (pts[s][i], pts[s][i + 1]);
                    p.closeSubPath();
                    p.applyTransform (italic);
                    out[s] = p;
                }
                return out;
            }();
            return paths;
        }

        const char* litFor (juce::juce_wchar ch)
        {
            switch (ch)
            {
                case '0': return "abcdef"; case '1': return "bc"; case '2': return "abdeg"; case '3': return "abcdg";
                case '4': return "bcfg"; case '5': return "acdfg"; case '6': return "acdefg"; case '7': return "abc";
                case '8': return "abcdefg"; case '9': return "abcdfg"; case '-': return "g";
                default: return "";
            }
        }
    }

    juce::String digitsOf (const juce::String& readout)
    {
        return readout.trim().upToFirstOccurrenceOf (" ", false, false).removeCharacters ("+");
    }

    void draw (juce::Graphics& g, juce::Rectangle<float> area, const juce::String& text, int cells,
               juce::Colour on, juce::Colour off, bool glow)
    {
        struct Cell { juce::juce_wchar ch = ' '; bool dot = false; };
        std::vector<Cell> list;
        for (auto p = text.getCharPointer(); ! p.isEmpty(); ++p)
        {
            const auto ch = *p;
            if (ch == '.' && ! list.empty()) { list.back().dot = true; continue; }
            list.push_back ({ ch, false });
        }
        while ((int) list.size() > cells) list.erase (list.begin());
        while ((int) list.size() < cells) list.insert (list.begin(), Cell {});

        const float h = area.getHeight();
        const float w = juce::jmin (area.getWidth() / (float) cells, h * 22.f / 36.f);
        const float x0 = area.getRight() - w * (float) cells;
        juce::Path lit, unlit;
        for (int i = 0; i < cells; ++i)
        {
            const auto t = juce::AffineTransform::scale (w / 22.f, h / 36.f).translated (x0 + w * (float) i, area.getY());
            const juce::String segs (litFor (list[(size_t) i].ch));
            for (int s = 0; s < 7; ++s)
                (segs.containsChar ((juce::juce_wchar) ('a' + s)) ? lit : unlit).addPath (segments()[(size_t) s], t);
            juce::Path dot;
            dot.addEllipse (19.6f - 1.4f - 3.6f, 34.f - 1.4f, 2.8f, 2.8f);
            (list[(size_t) i].dot ? lit : unlit).addPath (dot, t);
        }
        g.setColour (off);
        g.fillPath (unlit);
        if (glow && ! lit.isEmpty())
            juce::DropShadow (on.withAlpha (0.55f), juce::jmax (3, juce::roundToInt (h * 0.16f)), {}).drawForPath (g, lit);
        g.setColour (on);
        g.fillPath (lit);
    }
}

//==============================================================================
RetroLook::RetroLook()
{
    oswald = juce::Typeface::createSystemTypefaceFor (BinaryData::OswaldRegular_ttf, BinaryData::OswaldRegular_ttfSize);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff0b0f12));
    setColour (juce::PopupMenu::textColourId, body);
    setColour (juce::PopupMenu::headerTextColourId, lilacText);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, navySel);
    setColour (juce::PopupMenu::highlightedTextColourId, bright);
    setColour (juce::ComboBox::textColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TextButton::textColourOffId, labelInk);
    setColour (juce::TextButton::textColourOnId, labelInk);
    setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0b0f12));
    setColour (juce::TextEditor::textColourId, bright);
    setColour (juce::TextEditor::highlightColourId, navySel);
    setColour (juce::AlertWindow::backgroundColourId, juce::Colour (0xff0b0f12));
    setColour (juce::AlertWindow::textColourId, body);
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
    auto& glow = glows[{ juce::roundToInt (first.getWidth() * 4.f), juce::roundToInt (first.getHeight() * 4.f),
                         juce::roundToInt (step.x * 4.f), juce::roundToInt (step.y * 4.f) }];
    glow.setTuning (ledIntensity, ledRadius, pal->ledBloom);
    glow.setOpacity (ledOpacity);
    glow.draw (g, first, count, step);
}

int RetroLook::segmentedWidth (const juce::String& caption, const juce::StringArray& options)
{
    float w = caption.isEmpty() ? 0.f : textWidth (legend (12.5f).withExtraKerningFactor (0.14f), caption) + 8.f;
    for (const auto& o : options)
        w += juce::jmax (30.f, textWidth (mono (11.f), o) + 16.f) + 2.f;
    return juce::roundToInt (w);
}

int RetroLook::segmentAt (juce::Rectangle<int> bounds, const juce::String& caption, const juce::StringArray& options, float x)
{
    float cx = (float) bounds.getX() + (caption.isEmpty() ? 0.f : textWidth (legend (12.5f).withExtraKerningFactor (0.14f), caption) + 8.f);
    for (int i = 0; i < options.size(); ++i)
    {
        const float w = juce::jmax (30.f, textWidth (mono (11.f), options[i]) + 16.f);
        if (x >= cx - 1.f && x < cx + w + 1.f) return i;
        cx += w + 2.f;
    }
    return -1;
}

void RetroLook::drawSegmented (juce::Graphics& g, juce::Rectangle<int> bounds, const juce::String& caption,
                               const juce::StringArray& options, int selected, int hovered)
{
    auto r = bounds.toFloat();
    const auto capFont = legend (12.5f).withExtraKerningFactor (0.14f);
    if (caption.isNotEmpty())
    {
        const float cw = textWidth (capFont, caption);
        g.setColour (labelInk);
        g.setFont (capFont);
        g.drawText (caption, r.removeFromLeft (cw + 8.f), juce::Justification::centredLeft, false);
    }
    const float h = juce::jmin (22.f, r.getHeight());
    for (int i = 0; i < options.size(); ++i)
    {
        const float w = juce::jmax (30.f, textWidth (mono (11.f), options[i]) + 16.f);
        const auto opt = r.removeFromLeft (w).withSizeKeepingCentre (w, h);
        r.removeFromLeft (2.f);
        const bool sel = i == selected;
        g.setColour (sel ? optionSel : optionBg);
        g.fillRoundedRectangle (opt, 2.f);
        g.setColour (sel ? lilac : i == hovered ? outlineEdge : optionEdge);
        g.drawRoundedRectangle (opt.reduced (0.5f), 2.f, 1.f);
        g.setFont (mono (11.f));
        if (sel) glowText (g, options[i], opt, juce::Justification::centred, pal->ledOn);
        else { g.setColour (optionInk); g.drawText (options[i], opt, juce::Justification::centred, false); }
    }
}

juce::Slider::SliderLayout RetroLook::getSliderLayout (juce::Slider& slider)
{
    if (styleOf (slider) != "thin")
        return juce::LookAndFeel_V4::getSliderLayout (slider);
    const int columnH = slider.getProperties().getWithDefault ("columnH", 102);
    juce::Slider::SliderLayout layout;
    const juce::Rectangle<int> col (slider.getWidth() / 2 - 9, 0, 18, columnH);
    layout.sliderBounds = col.reduced (3);
    return layout;
}

void RetroLook::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float minPos,
                                  float maxPos, juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (styleOf (slider) != "thin")
    {
        juce::LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, minPos, maxPos, style, slider);
        return;
    }
    constexpr int segs = 16;
    constexpr float gap = 2.f;
    const bool selected = slider.getProperties().getWithDefault ("selected", false);
    const juce::Rectangle<float> stack ((float) x, (float) y, (float) w, (float) h);
    const auto outer = stack.expanded (3.f);
    g.setColour (optionBg);
    g.fillRoundedRectangle (outer, 2.f);
    g.setColour (selected ? lilac : slider.isMouseOverOrDragging() ? outlineEdge : optionEdge);
    g.drawRoundedRectangle (outer.reduced (0.5f), 2.f, 1.f);

    const float segH = ((float) h - gap * (segs - 1)) / (float) segs;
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
    for (int i = 0; i < segs; ++i)
    {
        g.setColour (i < lit ? (i >= segs - 3 ? hotOn : on) : pal->ledOff);
        g.fillRoundedRectangle (segAt (i), 1.f);
    }

    // Name, rotated to read upward, under the column.
    const int columnH = slider.getProperties().getWithDefault ("columnH", 102);
    const auto area = juce::Rectangle<float> (0.f, (float) columnH + 6.f, (float) slider.getWidth(),
                                              (float) slider.getHeight() - (float) columnH - 6.f);
    juce::Graphics::ScopedSaveState state (g);
    g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, area.getCentreX(), area.getCentreY()));
    const auto rotated = juce::Rectangle<float> (area.getHeight(), area.getWidth()).withCentre (area.getCentre());
    g.setColour (selected ? bright : labelInk);
    g.setFont (legend (12.f).withExtraKerningFactor (0.12f));
    g.drawText (slider.getProperties().getWithDefault ("caption", slider.getName()).toString(), rotated,
                juce::Justification::centredLeft, true);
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
        else if (hovered) { g.setColour (juce::Colours::white.withAlpha (0.05f)); g.fillRoundedRectangle (r, 3.f); }
    }
    else if (style == "chip")
    {
        g.setColour (cell);
        g.fillRoundedRectangle (r.reduced (0.5f), 4.f);
        g.setColour (on && button.isEnabled() ? lilac.withAlpha (0.8f) : hovered && button.isEnabled() ? outlineEdge : pillEdge);
        g.drawRoundedRectangle (r.reduced (0.5f), 4.f, 1.f);
    }
    else if (style == "outline" || style == "more")
    {
        const bool lit = style == "more" && on;
        if (lit) { g.setColour (navySel); g.fillRoundedRectangle (r.reduced (0.5f), 4.f); }
        else if (hovered || pressed) { g.setColour (juce::Colours::white.withAlpha (pressed ? 0.10f : 0.05f)); g.fillRoundedRectangle (r.reduced (0.5f), 3.f); }
        g.setColour (lit || hovered ? lilac : outlineEdge);
        g.drawRoundedRectangle (r.reduced (0.5f), style == "more" ? 4.f : 3.f, 1.f);
    }
    else if (style == "bank")
    {
        if (on || hovered)
        {
            g.setColour (on ? lilac : outlineEdge);
            g.fillRect (r.removeFromBottom (2.f));
        }
    }
    else if (style == "tile")
    {
        g.setColour (on ? optionSel : optionBg);
        g.fillRoundedRectangle (r.reduced (0.5f), 3.f);
        g.setColour (on ? lilac : hovered ? outlineEdge : optionEdge);
        g.drawRoundedRectangle (r.reduced (0.5f), 3.f, 1.f);
    }
    else if (style == "arrow")
    {
        if (hovered) { g.setColour (arrowInk.withAlpha (0.10f)); g.fillRoundedRectangle (r.reduced (2.f), 3.f); }
    }
    else if (style == "ledbtn")
    {
        g.setColour (cell);
        g.fillRoundedRectangle (r.reduced (0.5f), 4.f);
        g.setColour (hovered ? outlineEdge : cellEdge);
        g.drawRoundedRectangle (r.reduced (0.5f), 4.f, 1.f);
        g.setFont (legend (12.5f).withExtraKerningFactor (0.16f));
        const auto text = button.getButtonText();
        const float tw = textWidth (g.getCurrentFont(), text);
        const float x0 = r.getCentreX() - (tw + 16.f) * 0.5f;
        drawLed (g, juce::Rectangle<float> (x0, r.getCentreY() - 4.f, 8.f, 8.f), lilacLabel, ! pressed);
        g.setColour (labelInk);
        g.drawText (text, juce::Rectangle<float> (x0 + 16.f, r.getY(), tw + 4.f, r.getHeight()), juce::Justification::centredLeft, false);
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
    if (style == "ledbtn") return;   // drawn with the background
    if (style == "chip")
    {
        g.setFont (legend (11.5f).withExtraKerningFactor (0.16f));
        if (on && button.isEnabled()) glowText (g, button.getButtonText(), r, juce::Justification::centred, pal->ledOn);
        else
        {
            g.setColour (labelInk.withAlpha (button.isEnabled() ? (hovered ? 1.f : 0.8f) : 0.3f));
            g.drawText (button.getButtonText(), r, juce::Justification::centred, false);
        }
        return;
    }
    if (style == "engine")
    {
        auto content = r.reduced (12.f, 0.f);
        const auto led = content.removeFromLeft (6.f).withSizeKeepingCentre (6.f, 6.f);
        drawLed (g, led, pal->ledOn, on);
        content.removeFromLeft (8.f);
        g.setColour (on ? bright : labelInk);
        g.setFont (legend (14.f).withExtraKerningFactor (0.14f));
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
        g.setColour (arrowInk.withAlpha (hovered ? 1.f : 0.75f));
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
        g.setFont (mono (12.5f));
        const auto line = inner.removeFromBottom (16.f);
        const bool empty = props["empty"];
        if (on) glowText (g, button.getButtonText(), line, juce::Justification::centredLeft, pal->ledOn);
        else
        {
            g.setColour (empty ? juce::Colour (0xff5d666e) : juce::Colour (0xffc9cdd2));
            g.drawText (button.getButtonText(), line, juce::Justification::centredLeft);
        }
        return;
    }
    juce::Colour ink = outlineInk;
    float size = 12.5f, kerning = 0.14f;
    if (style == "bank") { ink = on ? bright : labelInk; size = 13.5f; }
    else if (style == "more") { ink = on ? bright : outlineInk; size = 13.5f; kerning = 0.16f; }
    else if (style == "lab") { ink = on ? bright : juce::Colour (0xffb9b4c9); size = 13.5f; kerning = 0.10f; }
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
    g.drawText (text, r, juce::Justification::centred);
}

void RetroLook::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool hovered, bool pressed)
{
    const auto style = styleOf (button);
    if (style == "ledbtn")
    {
        // BYPASS: the cyan LED shows the effect is engaged.
        const auto r = button.getLocalBounds().toFloat();
        g.setColour (cell);
        g.fillRoundedRectangle (r.reduced (0.5f), 4.f);
        g.setColour (hovered ? outlineEdge : cellEdge);
        g.drawRoundedRectangle (r.reduced (0.5f), 4.f, 1.f);
        g.setFont (legend (12.5f).withExtraKerningFactor (0.16f));
        const auto text = button.getButtonText();
        const float tw = textWidth (g.getCurrentFont(), text);
        const float x0 = r.getCentreX() - (tw + 16.f) * 0.5f;
        drawLed (g, juce::Rectangle<float> (x0, r.getCentreY() - 4.f, 8.f, 8.f), pal->ledOn, ! button.getToggleState());
        g.setColour (labelInk);
        g.drawText (text, juce::Rectangle<float> (x0 + 16.f, r.getY(), tw + 4.f, r.getHeight()), juce::Justification::centredLeft, false);
        return;
    }
    if (style == "seg")
    {
        const juce::StringArray options { "OFF", "ON" };
        int hover = -1;
        if (hovered)
            hover = segmentAt (button.getLocalBounds(), button.getButtonText(), options, (float) button.getMouseXYRelative().x);
        drawSegmented (g, button.getLocalBounds(), button.getButtonText(), options, button.getToggleState() ? 1 : 0, hover);
        return;
    }
    juce::LookAndFeel_V4::drawToggleButton (g, button, hovered, pressed);
}

void RetroLook::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    if (styleOf (box) != "screen") return;
    // Cyan preset screen text; the glass is drawn by the editor.
    auto text = box.getText().isNotEmpty() ? box.getText() : box.getTextWhenNothingSelected();
    if (dimmed) text = "- BYPASS -";
    const juce::Rectangle<float> area (0.f, 0.f, (float) width, (float) height);
    g.setFont (mono (19.f).withExtraKerningFactor (0.08f));
    g.setColour (pal->ledOn.withAlpha (0.16f));
    for (const auto& o : { juce::Point<float> (-1.5f, 0.f), { 1.5f, 0.f }, { 0.f, -1.5f }, { 0.f, 1.5f } })
        g.drawFittedText (text, area.translated (o.x, o.y).toNearestInt(), juce::Justification::centred, 1, 0.7f);
    g.setColour (pal->ledOn.withAlpha (0.35f));
    g.drawFittedText (text, area.expanded (0.5f).toNearestInt(), juce::Justification::centred, 1, 0.7f);
    g.setColour (pal->ledOn);
    g.drawFittedText (text, area.toNearestInt(), juce::Justification::centred, 1, 0.7f);
}

void RetroLook::positionComboBoxText (juce::ComboBox& box, juce::Label& lbl)
{
    // Both custom boxes draw their own text; the internal labelInk stays hidden.
    if (styleOf (box) == "screen" || dynamic_cast<ChoiceBox*> (&box) != nullptr)
    {
        lbl.setBounds ({});
        return;
    }
    juce::LookAndFeel_V4::positionComboBoxText (box, lbl);
}

//==============================================================================
juce::Rectangle<float> SegReadout::stepperArea (bool right) const
{
    const float cx = (float) getWidth() * 0.5f;
    return { right ? cx + 50.f : cx - 50.f - 22.f, 28.f, 22.f, 34.f };
}

void SegReadout::paint (juce::Graphics& g)
{
    const auto text = look.isDimmed() ? juce::String ("----") : sevenseg::digitsOf (getTextFromValue (getValue()));
    const auto mouse = isMouseOver() ? getMouseXYRelative().toFloat() : juce::Point<float> (-100.f, -100.f);
    const int hover = stepperArea (false).contains (mouse) ? 1 : stepperArea (true).contains (mouse) ? 2 : isMouseOver() ? 3 : 0;
    const auto& pal = look.palette();
    const auto state = text + "|" + caption + "|" + unit + "|" + juce::String (hover) + "|" + pal.ledOn.toString();
    drawCached (g, *this, cache, cacheKey, state, [&] (juce::Graphics& ig)
    {
        const auto r = getLocalBounds().toFloat();
        ig.setColour (cell);
        ig.fillRoundedRectangle (r.reduced (0.5f), 4.f);
        ig.setColour (hover != 0 ? outlineEdge : cellEdge);
        ig.drawRoundedRectangle (r.reduced (0.5f), 4.f, 1.f);
        ig.setColour (labelInk);
        ig.setFont (look.legend (12.5f).withExtraKerningFactor (0.18f));
        ig.drawText (caption, juce::Rectangle<float> (0.f, 6.f, r.getWidth(), 16.f), juce::Justification::centred, false);
        sevenseg::draw (ig, juce::Rectangle<float> (r.getCentreX() - 46.f, 27.f, 92.f, 36.f), text, 4, pal.ledOn, ghost, true);
        for (int side = 0; side < 2; ++side)
        {
            const auto a = stepperArea (side == 1);
            juce::Path p;
            const float dir = side == 1 ? 1.f : -1.f, c = a.getCentreX();
            p.addTriangle (c - dir * 4.f, a.getCentreY() - 5.f, c - dir * 4.f, a.getCentreY() + 5.f, c + dir * 4.f, a.getCentreY());
            ig.setColour (hover == side + 1 ? arrowInk : stepInk);
            ig.fillPath (p);
        }
        ig.setColour (lilacLabel);
        ig.setFont (look.mono (11.f));
        ig.drawText (unit, juce::Rectangle<float> (0.f, 68.f, r.getWidth(), 14.f), juce::Justification::centred, false);
    });
}

void SegReadout::stepBy (int direction)
{
    const auto text = getTextFromValue (getValue());
    const double shown = parseNumber (text.upToFirstOccurrenceOf (" ", false, false));
    const double target = getValueFromText (juce::String (shown + direction * step, 3));
    setValue (juce::jlimit (getMinimum(), getMaximum(), target), juce::sendNotificationSync);
}

void SegReadout::mouseDown (const juce::MouseEvent& e)
{
    stepping = stepperArea (false).contains (e.position) || stepperArea (true).contains (e.position);
    if (stepping)
    {
        stepBy (stepperArea (true).contains (e.position) ? 1 : -1);
        return;
    }
    juce::Slider::mouseDown (e);
}

void SegReadout::mouseDrag (const juce::MouseEvent& e)
{
    if (! stepping) juce::Slider::mouseDrag (e);
}

void SegReadout::mouseUp (const juce::MouseEvent& e)
{
    if (! stepping) juce::Slider::mouseUp (e);
    stepping = false;
}

//==============================================================================
juce::StringArray ChoiceBox::labels() const
{
    juce::StringArray out;
    for (int i = 0; i < getNumItems(); ++i)
        out.add (i < shortNames.size() ? shortNames[i] : getItemText (i));
    return out;
}

int ChoiceBox::preferredWidth() { return look.segmentedWidth (caption, labels()); }

void ChoiceBox::paint (juce::Graphics& g)
{
    int hover = -1;
    if (isMouseOver()) hover = look.segmentAt (getLocalBounds(), caption, labels(), (float) getMouseXYRelative().x);
    look.drawSegmented (g, getLocalBounds(), caption, labels(), getSelectedItemIndex(), hover);
}

void ChoiceBox::mouseDown (const juce::MouseEvent& e)
{
    const int index = look.segmentAt (getLocalBounds(), caption, labels(), e.position.x);
    if (index >= 0 && index < getNumItems())
        setSelectedItemIndex (index, juce::sendNotificationSync);
    repaint();
}

//==============================================================================
void SelectedReadout::show (juce::Slider* s)
{
    slider = s;
    shownText = {};
    refresh();
    repaint();
}

void SelectedReadout::refresh()
{
    const auto text = slider != nullptr ? slider->getTextFromValue (slider->getValue()) : juce::String();
    if (text != shownText) { shownText = text; repaint(); }
}

void SelectedReadout::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (6.f, 0.f);
    g.setColour (labelInk);
    g.setFont (look.legend (11.5f).withExtraKerningFactor (0.2f));
    g.drawText ("SELECTED", r.removeFromLeft (76.f), juce::Justification::centredLeft, false);
    if (slider == nullptr) return;
    g.setColour (body);
    g.setFont (look.legend (17.f).withExtraKerningFactor (0.12f));
    g.drawText (slider->getProperties().getWithDefault ("caption", slider->getName()).toString(),
                r.removeFromLeft (320.f), juce::Justification::centredLeft, false);
    const auto unitArea = r.removeFromRight (52.f);
    g.setColour (lilacLabel);
    g.setFont (look.mono (12.f));
    g.drawText (shownText.fromFirstOccurrenceOf (" ", false, false), unitArea.withTrimmedLeft (8.f), juce::Justification::centredLeft, false);
    const auto digits = look.isDimmed() ? juce::String ("-----") : sevenseg::digitsOf (shownText);
    sevenseg::draw (g, r.removeFromRight (5.f * 20.f).withSizeKeepingCentre (100.f, 30.f), digits, 5,
                    look.palette().ledOn, ghost, true);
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
void LPCVoiceLabEditor::setupFader (LedFader& slider, const juce::String& id, const juce::String& caption)
{
    slider.setComponentID (id);
    slider.setName (processor.apvts.getParameter (id)->getName (64));
    slider.setTitle (slider.getName());
    slider.getProperties().set ("style", "thin");
    slider.getProperties().set ("caption", caption);
    slider.getProperties().set ("columnH", 102);
    slider.setSliderStyle (juce::Slider::LinearVertical);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.onPick = [this] (LedFader& f) { pick (f); };
    slider.onValueChange = [this, &slider] { if (selectedReadout.current() == &slider) selectedReadout.refresh(); };
}

void LPCVoiceLabEditor::setupReadout (SegReadout& r, const juce::String& id, const juce::String& caption,
                                      const juce::String& unit, double step)
{
    r.setComponentID (id);
    r.setName (processor.apvts.getParameter (id)->getName (64));
    r.setTitle (r.getName());
    r.caption = caption;
    r.unit = unit;
    r.step = step;
    r.setDescription ("Drag up or down, scroll, or use the arrows. Double-click for the default.");
}

LPCVoiceLabEditor::LPCVoiceLabEditor (LPCVoiceLabProcessor& p)
    : juce::AudioProcessorEditor (&p), processor (p), selectedReadout (skin), scope (p.analysisTap), visualLab (skin)
{
    setOpaque (true);
    setLookAndFeel (&skin);
    aluminium = juce::ImageCache::getFromMemory (BinaryData::brushedaluminium_jpg, BinaryData::brushedaluminium_jpgSize);

    // Main readouts (MIC IN, CARRIER, QUALITY, OUTPUT; WET / DRY hidden).
    for (size_t i = 0; i < readouts.size(); ++i)
    {
        const auto spec = faders[i];
        readouts[i] = std::make_unique<SegReadout> (skin);
        auto& r = *readouts[i];
        setupReadout (r, spec.id, spec.caption, spec.unit, spec.decimals > 0 ? 0.5 : 1.0);
        addChildComponent (r);
        readoutAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, spec.id, r);
        if (juce::StringRef (spec.id) == juce::StringRef ("quality"))
        {
            r.textFromValueFunction = [] (double value) { return juce::String (juce::roundToInt (5.0 + 95.0 * value * value)); };
            r.valueFromTextFunction = [] (const juce::String& input)
            {
                return std::sqrt (juce::jlimit (0.0, 1.0, (input.getDoubleValue() - 5.0) / 95.0));
            };
        }
        else
        {
            r.textFromValueFunction = [spec] (double value) { return withUnit (value * spec.scale, spec.decimals, spec.unit, spec.sign); };
            r.valueFromTextFunction = [spec] (const juce::String& input) { return parseNumber (input) / spec.scale; };
        }
        r.updateText();
    }

    // TONE faders (shared by every engine).
    for (size_t i = 0; i < toneControls.size(); ++i)
    {
        const auto spec = faders[i + 6];
        auto& slider = toneControls[i];
        setupFader (slider, spec.id, spec.caption);
        addChildComponent (slider);
        toneAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, spec.id, slider);
        slider.textFromValueFunction = [spec] (double value) { return withUnit (value * spec.scale, spec.decimals, spec.unit, spec.sign); };
        slider.valueFromTextFunction = [spec] (const juce::String& input) { return parseNumber (input) / spec.scale; };
        slider.updateText();
    }

    for (size_t i = 0; i < tuningControls.size(); ++i)
    {
        auto& slider = tuningControls[i];
        const auto& spec = tuningSlots[i];
        setupFader (slider, spec.id, spec.caption);
        addChildComponent (slider);
        // The attachment also sets double-click to the parameter default.
        tuningAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, spec.id, slider);
        plainReadout (slider, unitFor (spec.id));
        slider.updateText();
    }

    for (size_t k = 0; k < wahMain.size(); ++k)
    {
        const auto i = (size_t) wahMain[k];
        const auto& spec = LPCVoiceLabProcessor::nuWahFloat[i];
        wahReadouts[k] = std::make_unique<SegReadout> (skin);
        auto& r = *wahReadouts[k];
        setupReadout (r, spec.id, wahCaptions[i], spec.unit, juce::String (spec.unit) == "dB" ? 0.5 : 1.0);
        addChildComponent (r);
        wahAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, spec.id, r);
        plainReadout (r, spec.unit);
        r.updateText();
    }
    for (size_t k = 0; k < wahTuning.size(); ++k)
    {
        const auto i = (size_t) wahTuning[k];
        const auto& spec = LPCVoiceLabProcessor::nuWahFloat[i];
        auto& slider = wahFaders[k];
        setupFader (slider, spec.id, wahCaptions[i]);
        addChildComponent (slider);
        wahAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, spec.id, slider);
        plainReadout (slider, spec.unit);
        slider.updateText();
    }

    const juce::StringArray offOn { "OFF", "ON" };
    const auto segSwitch = [this, offOn] (SegToggle& t, const juce::String& id)
    {
        t.setComponentID (id);
        t.getProperties().set ("style", "seg");
        t.setRepaintsOnMouseActivity (true);
        t.optionAt = [this, &t, offOn] (float x) { return skin.segmentAt (t.getLocalBounds(), t.getButtonText(), offOn, x); };
        addChildComponent (t);
    };
    {
        SegToggle* switches[] { &manualToggle, &reverseToggle, &naturalToggle };
        for (size_t i = 0; i < 3; ++i)
        {
            segSwitch (*switches[i], LPCVoiceLabProcessor::nuWahSwitch[i].first);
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
        setupFader (slider, id, artCaptions[i % 12]);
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
        box.setRepaintsOnMouseActivity (true);
        addChildComponent (box);
        artSourceAttachments[e] = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processor.apvts, id, box);
    }

    orderChoice = std::make_unique<ChoiceBox> (skin);
    orderChoice->setName ("Order");
    orderChoice->setComponentID ("order");
    orderChoice->caption = "ORDER";
    orderChoice->addItem ("NORMAL", 1);
    orderChoice->addItem ("HIGH", 2);
    orderChoice->setRepaintsOnMouseActivity (true);
    addChildComponent (*orderChoice);
    orderAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processor.apvts, "order", *orderChoice);

    segSwitch (unvoicedToggle, "unvoiced");
    segSwitch (retroToggle, "retro");
    bypassToggle.setComponentID ("bypass");
    bypassToggle.getProperties().set ("style", "ledbtn");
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
    programButton.getProperties().set ("style", "ledbtn");
    programButton.setTitle ("Next factory program");
    programButton.onClick = [this] { presetChoice.setSelectedId ((presetIndex + 1) % 3 + 1); };
    addAndMakeVisible (programButton);

    // Drawer: presets.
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
    for (auto* b : { &savePreset, &openPreset, &resetAllButton })
    {
        b->getProperties().set ("style", "outline");
        addChildComponent (*b);
    }
    savePreset.setComponentID ("preset_save");
    openPreset.setComponentID ("preset_load");
    resetAllButton.setComponentID ("reset_all");
    resetAllButton.setTitle ("Reset tone, tuning and articulation of the selected engine");
    savePreset.onClick = [this] { savePresetDialog(); };
    openPreset.onClick = [this] { openPresetDialog(); };
    resetAllButton.onClick = [this] { resetAll(); };

    resetTone.setComponentID ("tone_reset");
    resetTuning.setComponentID ("tuning_reset");
    resetWah.setComponentID ("wah_reset");
    resetArticulation.setComponentID ("art_reset");
    for (auto* b : { &resetTone, &resetTuning, &resetWah, &resetArticulation })
        addChildComponent (*b);   // never shown: RESET ALL runs them
    resetTone.onClick = [this] { resetParameters ({ "fricative", "lowend", "grit", "bandwidth", "order", "unvoiced", "retro" }); };
    resetTuning.onClick = [this] { processor.resetTuning (processor.getVoiceMode()); };
    resetWah.onClick = [this]
    {
        resetParameters ({ "nuwah_attack", "nuwah_release", "nuwah_smoothing", "nuwah_size",
                           "nuwah_manual", "nuwah_reverse", "nuwah_natural" });
    };
    resetArticulation.onClick = [this] { processor.resetArticulation (processor.getVoiceMode()); };

    addChildComponent (selectedReadout);
    presetMessage.setJustificationType (juce::Justification::centredLeft);
    presetMessage.setColour (juce::Label::textColourId, juce::Colour (0xff5b6670));
    presetMessage.setFont (skin.mono (10.5f));
    presetMessage.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (presetMessage);

    // Visualiser, hidden VISUAL LAB.
    scope.setFonts (skin.legend (13.f), skin.mono (11.f));
    scope.onFrame = [this] (double seconds) { reactiveFrame (seconds); };
    addAndMakeVisible (scope);
    logo.onUnlock = [this] { setVisualLabOpen (true); };
    addAndMakeVisible (logo);
    visualLab.onChange = [this] (const lpcvis::VisualSettings& s)
    {
        auto next = s;   // ECO / GLARE belong to the header switches
        next.eco = visuals.eco;
        next.glare = visuals.glare;
        setVisualSettings (next, true);
    };

    // Header: ECO (economy graphics) and GLARE (glass glare); local display
    // preferences saved with the visuals, never parameters.
    ecoButton.setComponentID ("eco");
    ecoButton.setTitle ("Economy graphics");
    ecoButton.setDescription ("Lighter drawing: no glare or bloom, steady glow, 20 frames per second");
    glareButton.setComponentID ("glare");
    glareButton.setTitle ("Screen glare");
    for (auto* b : { &ecoButton, &glareButton })
    {
        b->getProperties().set ("style", "chip");
        addAndMakeVisible (*b);
    }
    ecoButton.onClick = [this] { auto s = visuals; s.eco = ! s.eco; setVisualSettings (s, true); };
    glareButton.onClick = [this] { auto s = visuals; s.glare = ! s.glare; setVisualSettings (s, true); };
    visualLab.onClose = [this] { setVisualLabOpen (false); };
    addChildComponent (visualLab);

    lpcvis::preferences::load (visuals);
    setVisualSettings (visuals);

    lastMode = processor.getVoiceMode();
    browseBank = (int) lastMode;
    refreshPresetList();
    selectedReadout.show (&toneControls[0]);
    toneControls[0].getProperties().set ("selected", true);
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
    applyLook();
    lastLedOpacity = -1.f;
    background = {};
    reactiveFrame (0.0);
    if (save) visualsDirty = true;
    repaint();
}

void LPCVoiceLabEditor::applyLook()
{
    scope.setEco (visuals.eco);
    ecoButton.setToggleState (visuals.eco, juce::dontSendNotification);
    glareButton.setToggleState (visuals.glare, juce::dontSendNotification);
    glareButton.setEnabled (! visuals.eco);
    glareButton.setTooltip (visuals.eco ? "Glare is off in ECO" : juce::String());
    shownSpill = -1.f;
}

// Called once per visualiser frame with measured energy: drives the reactive
// targets between their limits and the glow the screens spill onto the
// aluminium. Rendering only.
void LPCVoiceLabEditor::reactiveFrame (double seconds)
{
    const auto& r = visuals.reactive;
    const float energy = follower.advance (scope.measuredEnergy (r.source), seconds, r.attackMs, r.releaseMs);
    const auto live = lpcvis::effectiveTuning (visuals.values, r, energy);
    const auto& led = r.ranges[3];
    const float ledOpacity = led.enabled ? (led.high > 0.f ? live.ledBloom / led.high : 0.f) : 1.f;
    // ECO: glow sprites and the spill onto the metal hold still, so audio
    // motion repaints only the visualiser.
    applyVisuals (live, visuals.eco ? 1.f : ledOpacity);

    spill = juce::jlimit (0.f, 1.f, (visuals.eco ? 0.6f : 0.6f + 0.4f * energy) * juce::jmin (1.f, visuals.values.ledBloom));
    if (expanded && std::abs (spill - shownSpill) > 0.03f)
    {
        shownSpill = spill;
        repaintFrame();
    }
}

void LPCVoiceLabEditor::applyVisuals (const lpcvis::VisualTuning& live, float ledOpacity)
{
    const auto& r = visuals.reactive;
    const auto& pal = lpcvis::palettes()[(size_t) visuals.palette];
    // Cached glow sprites render at the range maximum and are faded, so audio
    // motion never re-renders them (as RMX VIS-05).
    const float ledIntensity = r.ranges[3].enabled ? r.ranges[3].high : live.ledBloom;
    scope.setTuning (live);
    scope.setLedGlow (ledIntensity, live.ledRadius, ledOpacity);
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

void LPCVoiceLabEditor::pick (juce::Slider& s)
{
    if (auto* previous = selectedReadout.current(); previous != nullptr && previous != &s)
    {
        previous->getProperties().set ("selected", false);
        previous->repaint();
    }
    s.getProperties().set ("selected", true);
    s.repaint();
    selectedReadout.show (&s);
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
                t.name = t.file.getFileNameWithoutExtension().toUpperCase().substring (0, 16);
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
    {
        bankTabs[(size_t) i].setToggleState (i == browseBank, juce::dontSendNotification);
        bankTabs[(size_t) i].repaint();
    }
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

void LPCVoiceLabEditor::resetAll()
{
    // Everything in the bay for the selected engine; the other engines'
    // tuning and articulation are left alone.
    resetTone.onClick();
    if (processor.getVoiceMode() == Mode::nuWah)
        resetWah.onClick();
    else
    {
        resetTuning.onClick();
        resetArticulation.onClick();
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
    shownSpill = -1.f;
    setSize (kWidth, expanded ? kExpandedHeight : kSimpleHeight);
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

    // Main readouts. Wet and Dry stay hidden parameters.
    for (const int i : shownMain) readouts[(size_t) i]->setVisible (! isWah);
    readouts[3]->setVisible (false);
    readouts[4]->setVisible (false);
    for (size_t k = 0; k < wahReadouts.size(); ++k) wahReadouts[k]->setVisible (isWah && k < 4);

    // Drawer: every fader of the selected engine at once.
    const bool lpcBay = expanded && ! isWah;
    for (auto& f : toneControls) f.setVisible (expanded);
    for (size_t i = 0; i < tuningControls.size(); ++i)
        tuningControls[i].setVisible (lpcBay && tuningSlots[i].nuVo == isNuVo);
    for (size_t i = 0; i < artControls.size(); ++i)
        artControls[i].setVisible (lpcBay && (i >= 12) == isNuVo);
    for (auto& f : wahFaders) f.setVisible (expanded && isWah);
    artSource[0]->setVisible (lpcBay && ! isNuVo);
    artSource[1]->setVisible (lpcBay && isNuVo);
    for (auto* c : std::initializer_list<juce::Component*> { orderChoice.get(), &unvoicedToggle, &retroToggle })
        c->setVisible (lpcBay);
    for (auto* c : std::initializer_list<juce::Component*> { &manualToggle, &reverseToggle, &naturalToggle })
        c->setVisible (expanded && isWah);
    for (auto* c : std::initializer_list<juce::Component*> { &savePreset, &openPreset, &resetAllButton, &selectedReadout })
        c->setVisible (expanded);
    for (auto& b : bankTabs) b.setVisible (expanded);
    for (auto& t : tiles) t.setVisible (expanded);

    // Keep the SELECTED readout on a fader that is still shown.
    if (auto* sel = selectedReadout.current(); sel == nullptr || (expanded && ! sel->isVisible()))
        pick (toneControls[0]);

    resized();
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
        selectedReadout.repaint();
        for (auto& r : readouts) r->repaint();
        for (auto& r : wahReadouts) r->repaint();
    }
    if (selectedReadout.isVisible()) selectedReadout.refresh();
    if (visualsDirty)
    {
        visualsDirty = false;
        lpcvis::preferences::save (lpcvis::preferences::toText (visuals));
    }
}

//==============================================================================
juce::Rectangle<int> LPCVoiceLabEditor::bayBounds() const noexcept
{
    return { 12, kMainExpanded + 11, kWidth - 24, 414 };
}

void LPCVoiceLabEditor::repaintFrame()
{
    const auto b = bayBounds();
    const int top = mainHeight();
    repaint (0, top, getWidth(), b.getY() - top);
    repaint (0, b.getBottom(), getWidth(), getHeight() - b.getBottom());
    repaint (0, b.getY(), b.getX(), b.getHeight());
    repaint (b.getRight(), b.getY(), getWidth() - b.getRight(), b.getHeight());
}

namespace
{
    // CSS-style linear gradient across a rectangle at an angle (0 = upward,
    // 90 = to the right).
    juce::ColourGradient cssGradient (juce::Rectangle<float> r, float degrees,
                                      std::initializer_list<std::pair<double, juce::Colour>> stops)
    {
        const float a = juce::degreesToRadians (degrees);
        const juce::Point<float> dir (std::sin (a), -std::cos (a));
        const float len = std::abs (r.getWidth() * std::sin (a)) + std::abs (r.getHeight() * std::cos (a));
        const auto c = r.getCentre();
        juce::ColourGradient grad (stops.begin()->second, c - dir * (len * 0.5f), std::prev (stops.end())->second,
                                   c + dir * (len * 0.5f), false);
        for (const auto& s : stops)
            if (s.first > 0.0 && s.first < 1.0) grad.addColour (s.first, s.second);
        return grad;
    }
}

void LPCVoiceLabEditor::rebuildBackground (float scale)
{
    const int w = getWidth(), h = getHeight(), mh = mainHeight();
    const auto make = [&] (bool transparent)
    {
        return juce::Image (transparent ? juce::Image::ARGB : juce::Image::RGB,
                            juce::roundToInt ((float) w * scale), juce::roundToInt ((float) h * scale), true);
    };
    background = make (false);
    glare = showGlare() ? make (true) : juce::Image();
    spillImage = make (true);
    backgroundScale = scale;
    const auto& pal = lpcvis::palettes()[(size_t) visuals.palette];
    const auto bay = bayBounds().toFloat();

    {
        juce::Graphics g (background);
        g.addTransform (juce::AffineTransform::scale (scale));
        g.fillAll (chassis);

        // Wordmark: LPC + VOICE LAB (light purple).
        g.setColour (body);
        g.setFont (skin.legend (26.f).withExtraKerningFactor (0.08f));
        g.drawText ("LPC", juce::Rectangle<float> (32.f, 16.f, 60.f, 40.f), juce::Justification::centredLeft);
        g.setColour (lilacLabel);
        g.setFont (skin.legend (14.f).withExtraKerningFactor (0.32f));
        g.drawText ("VOICE LAB", juce::Rectangle<float> (88.f, 22.f, 110.f, 30.f), juce::Justification::centredLeft);
        // Engine pill and preset screen glass.
        g.setColour (pillEdge);
        g.drawRoundedRectangle (juce::Rectangle<float> (206.f, 18.f, 292.f, 36.f).reduced (0.5f), 5.f, 1.f);
        const juce::Rectangle<float> glass (604.f, 18.f, 228.f, 36.f);
        g.setColour (cell);
        g.fillRoundedRectangle (glass, 4.f);
        g.setColour (pillEdge);
        g.drawRoundedRectangle (glass.reduced (0.5f), 4.f, 1.f);

        g.setColour (juce::Colour (0xff3e4650));
        g.setFont (skin.mono (10.f));
        g.drawText ("ALPHA 0.7.2", juce::Rectangle<float> (728.f, (float) mh - 18.f, 200.f, 14.f), juce::Justification::centredRight);

        if (expanded)
        {
            // Aluminium drawer: photo, bright lip, shadow under the screen.
            const juce::Rectangle<float> drawer (0.f, (float) mh, (float) w, (float) (h - mh));
            juce::Graphics::ScopedSaveState drawerClip (g);
            g.reduceClipRegion (drawer.toNearestInt());
            if (aluminium.isValid())
            {
                g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                g.drawImage (aluminium, drawer, juce::RectanglePlacement::fillDestination);
            }
            else
            {
                g.setColour (juce::Colour (0xffc4c7cb));
                g.fillRect (drawer);
            }
            g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.55f), 0.f, (float) mh + 1.f,
                                                     juce::Colours::transparentBlack, 0.f, (float) mh + 13.f, false));
            g.fillRect (drawer.withHeight (13.f));
            g.setColour (juce::Colour (0xffe9ebee));
            g.fillRect (0.f, (float) mh, (float) w, 1.f);
            g.setColour (juce::Colours::black.withAlpha (0.25f));
            g.drawRect (drawer, 1.f);

            // Black bay set into the metal: dark top lip, bright lower bevel.
            g.setColour (chassis);
            g.fillRoundedRectangle (bay, 6.f);
            {
                juce::Graphics::ScopedSaveState clip (g);
                juce::Path inside;
                inside.addRoundedRectangle (bay, 6.f);
                g.reduceClipRegion (inside);
                g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.8f), 0.f, bay.getY(),
                                                         juce::Colours::transparentBlack, 0.f, bay.getY() + 10.f, false));
                g.fillRect (bay.withHeight (10.f));
            }
            g.setColour (juce::Colour (0xff3c4046));
            g.drawRoundedRectangle (bay.reduced (0.5f), 6.f, 1.f);
            g.setColour (juce::Colour (0xff2a2d31));
            g.fillRect (bay.getX() + 6.f, bay.getY(), bay.getWidth() - 12.f, 1.f);
            g.setColour (juce::Colour (0xfff2f4f6));
            g.fillRect (bay.getX() + 6.f, bay.getBottom() - 1.f, bay.getWidth() - 12.f, 1.f);

            g.setColour (labelInk);
            g.setFont (skin.legend (11.5f).withExtraKerningFactor (0.2f));
            g.drawText ("PRESETS", juce::Rectangle<float> (bay.getX() + 12.f, bay.getY() + 12.f, 80.f, 26.f), juce::Justification::centredLeft);
            g.setColour (cellEdge);
            g.fillRect (bay.getX() + 12.f, bay.getY() + 140.f, bay.getWidth() - 24.f, 1.f);
        }
    }

    if (expanded)
    {
        // Screen glow spilling onto the metal (faded with the reactive energy).
        juce::Graphics g (spillImage);
        g.addTransform (juce::AffineTransform::scale (scale));
        const auto ib = bay.toNearestInt();
        juce::DropShadow (pal.ledOn.withAlpha (0.42f), 23, {}).drawForRectangle (g, ib);
        juce::DropShadow (lilac.withAlpha (0.12f), 44, {}).drawForRectangle (g, ib);
        g.setGradientFill (juce::ColourGradient (pal.ledOn.withAlpha (0.30f), 0.f, (float) mh,
                                                 pal.ledOn.withAlpha (0.f), 0.f, (float) mh + 70.f, false));
        g.fillRect (0.f, (float) mh, (float) w, 70.f);
        spillImage.clear ((bay.reduced (2.f) * scale).toNearestInt());
        spillImage.clear (juce::Rectangle<float> (0.f, 0.f, (float) w, (float) mh).operator* (scale).toNearestInt());
    }

    if (glare.isValid())
    {
        // Glass glare: a hard-edged diagonal sheen across each screen.
        juce::Graphics g (glare);
        g.addTransform (juce::AffineTransform::scale (scale));
        const juce::Rectangle<float> screen (0.f, 0.f, (float) w, (float) mh);
        g.setGradientFill (cssGradient (screen, 120.f, { { 0.0, juce::Colours::white.withAlpha (0.06f) },
                                                          { 0.34, juce::Colours::white.withAlpha (0.018f) },
                                                          { 0.345, juce::Colours::white.withAlpha (0.f) },
                                                          { 1.0, juce::Colours::white.withAlpha (0.f) } }));
        g.fillRect (screen);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.035f), screen.getCentreX(), 0.f,
                                                 juce::Colours::white.withAlpha (0.f), screen.getCentreX(), (float) mh * 0.4f, true));
        g.fillRect (screen.withHeight ((float) mh * 0.4f));
        if (expanded)
        {
            juce::Path inside;
            inside.addRoundedRectangle (bay, 6.f);
            g.setGradientFill (cssGradient (bay, 118.f, { { 0.0, juce::Colours::white.withAlpha (0.06f) },
                                                          { 0.26, juce::Colours::white.withAlpha (0.015f) },
                                                          { 0.265, juce::Colours::white.withAlpha (0.f) },
                                                          { 1.0, juce::Colours::white.withAlpha (0.f) } }));
            g.fillPath (inside);
        }
    }
}

void LPCVoiceLabEditor::paint (juce::Graphics& g)
{
    const float scale = juce::jlimit (1.f, 4.f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (! background.isValid() || background.getHeight() != juce::roundToInt ((float) getHeight() * scale)
        || std::abs (scale - backgroundScale) > 0.01f)
        rebuildBackground (scale);
    const auto toLogical = juce::AffineTransform::scale (1.f / backgroundScale);
    g.drawImageTransformed (background, toLogical);

    if (! expanded) return;
    const auto b = bayBounds();
    const int top = mainHeight();
    const juce::Rectangle<int> strips[] { { 0, top, getWidth(), b.getY() - top },
                                          { 0, b.getBottom(), getWidth(), getHeight() - b.getBottom() },
                                          { 0, b.getY(), b.getX(), b.getHeight() },
                                          { b.getRight(), b.getY(), getWidth() - b.getRight(), b.getHeight() } };
    for (const auto& strip : strips)
        if (g.clipRegionIntersects (strip))
        {
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (strip);
            g.setOpacity (spill);
            g.drawImageTransformed (spillImage, toLogical);
        }

    // Fader group titles and dividers (they follow the engine).
    if (g.clipRegionIntersects (b))
        for (size_t i = 0; i < groups.size(); ++i)
        {
            const auto& gr = groups[i];
            g.setColour (lilacLabel);
            g.setFont (skin.legend (11.5f).withExtraKerningFactor (0.2f));
            g.drawText (gr.title, gr.area.withWidth (juce::jmax (gr.area.getWidth(), 200)), juce::Justification::centredLeft, false);
            if (i + 1 < groups.size())
            {
                g.setColour (cellEdge);
                g.fillRect (gr.area.getRight() + 13, gr.area.getY(), 1, 212);
            }
        }
}

void LPCVoiceLabEditor::paintOverChildren (juce::Graphics& g)
{
    if (glare.isValid())
        g.drawImageTransformed (glare, juce::AffineTransform::scale (1.f / backgroundScale));
}

void LPCVoiceLabEditor::resized()
{
    background = {};
    const int mh = mainHeight();
    logo.setBounds (28, 14, 168, 44);
    talkBoxButton.setBounds (209, 21, 104, 30);
    nuVoButton.setBounds (316, 21, 84, 30);
    nuWahButton.setBounds (403, 21, 92, 30);
    prevPreset.setBounds (608, 22, 24, 28);
    presetChoice.setBounds (632, 18, 172, 36);
    nextPreset.setBounds (804, 22, 24, 28);
    moreButton.setBounds (844, 18, 84, 36);
    ecoButton.setBounds (508, 18, 42, 36);
    glareButton.setBounds (554, 18, 46, 36);

    const int stripY = mh - 20 - 92;
    const int scopeH = stripY - 12 - 68;
    scope.setPlotHeight (scopeH - lpcvis::VoiceScope::totalHeightFor (0));
    scope.setBounds (32, 68, 896, scopeH);
    for (size_t k = 0; k < shownMain.size(); ++k)
    {
        const juce::Rectangle<int> area (32 + (int) k * 200, stripY, 192, 92);
        readouts[(size_t) shownMain[k]]->setBounds (area);
        wahReadouts[k]->setBounds (area);
    }
    readouts[3]->setBounds (readouts[2]->getBounds());
    readouts[4]->setBounds (readouts[2]->getBounds());
    wahReadouts[4]->setBounds (wahReadouts[2]->getBounds());
    wahReadouts[5]->setBounds (wahReadouts[2]->getBounds());
    programButton.setBounds (832, stripY, 96, 43);
    bypassToggle.setBounds (832, stripY + 49, 96, 43);
    presetMessage.setBounds (32, mh - 18, 560, 14);

    // Drawer bay.
    const auto bay = bayBounds();
    const int x0 = bay.getX() + 12, right = bay.getRight() - 12, by = bay.getY();
    for (int i = 0; i < 3; ++i) bankTabs[(size_t) i].setBounds (x0 + 78 + i * 86, by + 12, 82, 26);
    openPreset.setBounds (right - 68, by + 12, 68, 26);
    savePreset.setBounds (right - 142, by + 12, 68, 26);
    const int tileW = (right - x0 - 5 * 6) / 6;
    for (int i = 0; i < 6; ++i) tiles[(size_t) i].setBounds (x0 + i * (tileW + 6), by + 48, tileW, 50);

    const auto mode = processor.getVoiceMode();
    const bool isWah = mode == Mode::nuWah, isNuVo = mode == Mode::nuVo;
    {
        int x = x0;
        const auto place = [&] (juce::Component& c, int width)
        {
            c.setBounds (x, by + 108, width, 22);
            x += width + 16;
        };
        const juce::StringArray offOn { "OFF", "ON" };
        if (isWah)
            for (auto* t : { &manualToggle, &reverseToggle, &naturalToggle })
                place (*t, skin.segmentedWidth (t->getButtonText(), offOn));
        else
        {
            place (*orderChoice, orderChoice->preferredWidth());
            for (auto* t : { &unvoicedToggle, &retroToggle })
                place (*t, skin.segmentedWidth (t->getButtonText(), offOn));
            auto& src = *artSource[isNuVo ? 1 : 0];
            place (src, src.preferredWidth());
            artSource[isNuVo ? 0 : 1]->setBounds (src.getBounds());
        }
        resetAllButton.setBounds (right - 92, by + 108, 92, 22);
    }
    selectedReadout.setBounds (x0, by + 150, right - x0, 32);

    groups.clear();
    {
        int x = x0;
        const auto group = [&] (const juce::String& title, const std::vector<juce::Component*>& items)
        {
            const int start = x;
            for (auto* c : items)
            {
                if (c != nullptr) c->setBounds (x, by + 212, 30, 192);
                x += 31;
            }
            groups.push_back ({ title, { start, by + 192, x - start, 14 } });
            x += 28;
        };
        const juce::String engine = isNuVo ? "NUVO" : "TALKBOX";
        const juce::String dot (juce::CharPointer_UTF8 (" \xc2\xb7 "));
        group ("TONE", { &toneControls[0], &toneControls[1], &toneControls[2], &toneControls[3] });
        if (isWah)
            group ("NUWAH ENVELOPE", { &wahFaders[0], &wahFaders[1], &wahFaders[2], &wahFaders[3] });
        else
        {
            std::vector<juce::Component*> items (isNuVo ? 9 : 8, nullptr);
            for (size_t i = 0; i < tuningControls.size(); ++i)
                if (tuningSlots[i].nuVo == isNuVo) items[(size_t) tuningSlots[i].slot] = &tuningControls[i];
            group ("TUNING" + dot + engine, items);
            std::vector<juce::Component*> art;
            for (size_t i = 0; i < 12; ++i) art.push_back (&artControls[(isNuVo ? 12 : 0) + i]);
            group ("ARTICULATION" + dot + engine, art);
        }
    }
    if (visualLab.isVisible()) visualLab.setBounds (180, 64, 600, 430);
}

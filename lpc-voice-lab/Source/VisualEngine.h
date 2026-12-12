#pragma once

// Alpha 0.7.0 visual engine, ported from RMX Lab v0.6.0.6 (VIS-05).
//
// What came across from RMX, adapted rather than copied wholesale:
//   - bloom::gaussian / blur / colourise   (RMX Bloom.h, the two-layer Gaussian
//     used by its LED readouts and meters), now coloured by palette role
//   - VisualBloom                          (RMX VisualBloom.h, the cached
//     quarter-size trace glow), now taking the bloom colour per trace
//   - EnergyFollower / effectiveTuning     (RMX Reactive.h)
//   - VisualTuning / ReactiveSettings      (RMX VisualTuning.h, VIS-05 factory
//     values as the starting point)
//   - HiddenUnlock                         (RMX HiddenUnlock.h)
//   - preferences                          (RMX VisualPreferences.h, own file)
// New here: Palette (colour roles instead of hardcoded RMX red) and LedGlow
// (a cached Gaussian sprite per LED segment size, used by the faders, the
// envelope bins and the level meters).
//
// Everything in this file is rendering only. None of it is a parameter, none
// of it is written into plug-in state or presets, and none of it runs on the
// audio thread.

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

namespace lpcvis
{
//==============================================================================
// Palette roles. Every colour the visual engine uses comes from here.
struct TraceColours { juce::Colour core, bloom; };

struct Palette
{
    const char* name;
    juce::Colour background, border, grid, gridLabel, text;
    TraceColours output, carrier, voice;     // primary, secondary, tertiary traces
    juce::Colour peak;                       // transient / formant highlight
    juce::Colour ledOn, ledHot, ledOff, ledBloom;
};

inline const std::array<Palette, 3>& palettes()
{
    using C = juce::Colour;
    static const std::array<Palette, 3> list {{
        // Alpha 0.7.1 default: cyan output, silver carrier, purple voice.
        { "BLACK CYAN",
          C (0xff020304), C (0xff1a1f24), C (0xff12171b), C (0xff5b6670), C (0xffdfe6ea),
          { C (0xffd6f8ff), C (0xff2fe0ff) }, { C (0xfff2f4f6), C (0xff8d9aa6) }, { C (0xffe6dbff), C (0xff9b6bff) },
          C (0xffcbb6ff),
          C (0xff2fe0ff), C (0xffd6f8ff), C (0xff06202a), C (0xff2fe0ff) },
        { "BLACK GREEN",
          C (0xff020304), C (0xff1a1f24), C (0xff12171b), C (0xff5b6670), C (0xffdfe6ea),
          { C (0xffd8ffe9), C (0xff2bff88) }, { C (0xffcdf6ff), C (0xff2fd4ff) }, { C (0xffe6dbff), C (0xff9b6bff) },
          C (0xffcbb6ff),
          C (0xff39ff8f), C (0xffd6ffe8), C (0xff0f2418), C (0xff2bff88) },
        // RMX Lab VIS-05 colours, kept for side-by-side comparison renders.
        { "RMX RED",
          C (0xff080305), C (0xff5a3a3a), C (0xff2a0c12), C (0xff8a4a4a), C (0xffff4832),
          { C (0xffff4832), C (0xffff1a22) }, { C (0xffff842d), C (0xffef1709) }, { C (0xfff00c29), C (0xff751624) },
          C (0xffff842d),
          C (0xffff3018), C (0xffffd2a8), C (0xff361611), C (0xffef1709) } }};
    return list;
}

//==============================================================================
// Visual tuning (rendering only). Initialisers are the RMX VIS-05 factory
// values, the owner-approved starting point.
struct VisualTuning
{
    float visualAmplitude = 1.f, visualBrightness = 1.f;
    float visualBloom = 0.f, visualRadius = 1.25f, gridBrightness = 1.55f;
    float ledSegment = 1.f, ledBloom = 1.f, ledRadius = 1.f;
    float vuSegment = 1.f, vuBloom = 0.f, vuRadius = 1.f;
};

struct TuningControl { const char* id; const char* name; float VisualTuning::* value; float low, high; };

inline const std::array<TuningControl, 11>& tuningControls()
{
    static const std::array<TuningControl, 11> list {{
        { "tune-visual-amplitude",  "Visualizer amplitude",       &VisualTuning::visualAmplitude, .5f, 5.f },
        { "tune-visual-brightness", "Visualizer brightness",      &VisualTuning::visualBrightness, .5f, 3.f },
        { "tune-visual-bloom",      "Visualizer bloom intensity", &VisualTuning::visualBloom, 0.f, 3.f },
        { "tune-visual-radius",     "Visualizer bloom radius",    &VisualTuning::visualRadius, .5f, 3.f },
        { "tune-grid-brightness",   "Background grid brightness", &VisualTuning::gridBrightness, 0.f, 3.f },
        { "tune-led-segment",       "LED segment intensity",      &VisualTuning::ledSegment, .5f, 3.f },
        { "tune-led-bloom",         "LED bloom intensity",        &VisualTuning::ledBloom, 0.f, 3.f },
        { "tune-led-radius",        "LED bloom radius",           &VisualTuning::ledRadius, .5f, 3.f },
        { "tune-vu-segment",        "Meter segment intensity",    &VisualTuning::vuSegment, .5f, 3.f },
        { "tune-vu-bloom",          "Meter bloom intensity",      &VisualTuning::vuBloom, 0.f, 3.f },
        { "tune-vu-radius",         "Meter bloom radius",         &VisualTuning::vuRadius, .5f, 3.f } }};
    return list;
}

struct ReactiveTarget { const char* id; size_t control; };
inline constexpr std::array<ReactiveTarget, 5> reactiveTargets {{
    { "react-visual-amplitude", 0 }, { "react-visual-brightness", 1 }, { "react-visual-bloom", 2 },
    { "react-led-bloom", 6 }, { "react-vu-bloom", 9 } }};

struct ReactiveRange { bool enabled; float low, high; };

// Measured sources for the reactive modulation.
enum class EnergySource { output, voice, carrier, combined };
inline const char* sourceName (EnergySource s)
{
    return s == EnergySource::output ? "OUTPUT" : s == EnergySource::voice ? "VOICE"
         : s == EnergySource::carrier ? "CARRIER" : "ALL";
}

struct ReactiveSettings
{
    EnergySource source = EnergySource::output;
    float strength = 1.45f, attackMs = 80.f, releaseMs = 500.f;
    std::array<ReactiveRange, 5> ranges {{ { true, .7f, 2.7f }, { true, .9f, 1.55f }, { true, .4f, 1.35f },
                                           { true, .9f, 1.6f }, { true, 0.f, 2.8f } }};
};

struct VisualSettings
{
    VisualTuning values;
    ReactiveSettings reactive;
    int palette = 0;
    bool glare = true;   // glass glare over the screens
    bool eco = false;    // economy graphics: no glare or bloom, static glow, 20 Hz
};

// One-pole follower with separate attack and release, independent of frame rate.
class EnergyFollower
{
public:
    float advance (float target, double seconds, float attackMs, float releaseMs) noexcept
    {
        target = std::isfinite (target) ? std::clamp (target, 0.f, 1.f) : 0.f;
        const double tau = std::max (1.f, target > level ? attackMs : releaseMs) * .001;
        level += static_cast<float> (1. - std::exp (-std::clamp (seconds, 0., .25) / tau)) * (target - level);
        if (std::abs (target - level) < .002f) level = target;
        return level;
    }
    float value() const noexcept { return level; }
    void reset() noexcept { level = 0.f; }

private:
    float level = 0.f;
};

// The result always lies between the two limits of each enabled target.
inline VisualTuning effectiveTuning (const VisualTuning& fixed, const ReactiveSettings& reactive, float energy)
{
    auto result = fixed;
    const float amount = std::clamp (energy * reactive.strength, 0.f, 1.f);
    for (size_t i = 0; i < reactiveTargets.size(); ++i)
    {
        const auto& range = reactive.ranges[i];
        if (! range.enabled) continue;
        const float value = range.low + (range.high - range.low) * amount;
        result.*tuningControls()[reactiveTargets[i].control].value = std::round (value * 100.f) / 100.f;
    }
    return result;
}

inline juce::String describe (const VisualSettings& s)
{
    juce::String text { "LPC Voice Lab VISUAL LAB\n" };
    text << "Palette: " << palettes()[(size_t) s.palette].name << "\n";
    for (const auto& control : tuningControls())
        text << control.name << ": " << juce::String { s.values.*control.value, 2 } << "x\n";
    text << "Reactive source: " << sourceName (s.reactive.source) << "\n"
         << "Response strength: " << juce::String { s.reactive.strength, 2 } << "x\n"
         << "Attack: " << juce::roundToInt (s.reactive.attackMs) << " ms\n"
         << "Release: " << juce::roundToInt (s.reactive.releaseMs) << " ms\n";
    for (size_t i = 0; i < reactiveTargets.size(); ++i)
    {
        const auto& r = s.reactive.ranges[i];
        text << tuningControls()[reactiveTargets[i].control].name << " reactive: " << (r.enabled ? "ON" : "off")
             << ", min " << juce::String { r.low, 2 } << "x, max " << juce::String { r.high, 2 } << "x\n";
    }
    return text;
}

// Lit segment intensity: 1 returns the palette colour exactly, above 1 moves
// toward the palette's hot colour, below 1 dims.
inline juce::Colour segmentColour (juce::Colour colour, juce::Colour hot, float intensity)
{
    if (intensity == 1.f) return colour;
    if (intensity < 1.f) return colour.withMultipliedBrightness (intensity);
    return colour.interpolatedWith (hot, juce::jmin (1.f, (intensity - 1.f) * .40f));
}

//==============================================================================
namespace bloom
{
struct Field { int width = 0, height = 0; std::vector<float> inner, outer; };

inline int resolutionFor (float radius) noexcept { return radius > 1.f ? 1 : 2; }

inline std::vector<float> gaussian (const std::vector<float>& source, int width, int height, float sigma)
{
    const auto radius = static_cast<int> (std::ceil (sigma * 3.f));
    std::vector<float> weights ((size_t) (2 * radius + 1));
    float total = 0.f;
    for (int i = -radius; i <= radius; ++i)
        total += weights[(size_t) (i + radius)] = std::exp (-(float) (i * i) / (2.f * sigma * sigma));
    for (auto& w : weights) w /= total;
    std::vector<float> horizontal (source.size()), result (source.size());
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            for (int i = std::max (-radius, -x); i <= std::min (radius, width - 1 - x); ++i)
                horizontal[(size_t) (y * width + x)] += source[(size_t) (y * width + x + i)] * weights[(size_t) (i + radius)];
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            for (int i = std::max (-radius, -y); i <= std::min (radius, height - 1 - y); ++i)
                result[(size_t) (y * width + x)] += horizontal[(size_t) ((y + i) * width + x)] * weights[(size_t) (i + radius)];
    return result;
}

inline Field blur (const juce::Image& silhouette, float innerSigma, float outerSigma)
{
    const int width = silhouette.getWidth(), height = silhouette.getHeight();
    const juce::Image::BitmapData alpha (silhouette, juce::Image::BitmapData::readOnly);
    std::vector<float> source ((size_t) (width * height));
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            source[(size_t) (y * width + x)] = *alpha.getPixelPointer (x, y) * (1.f / 255.f);
    return { width, height, gaussian (source, width, height, innerSigma), gaussian (source, width, height, outerSigma) };
}

// Two-layer light: a tight hot halo (near bloom) over a wide soft glow.
inline juce::Image colourise (const Field& field, float intensity, juce::Colour halo, juce::Colour hot)
{
    juce::Image image (juce::Image::ARGB, field.width, field.height, true, juce::SoftwareImageType {});
    juce::Image::BitmapData output (image, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < field.height; ++y)
        for (int x = 0; x < field.width; ++x)
        {
            const auto i = (size_t) (y * field.width + x);
            const auto wide = halo.withAlpha (juce::jmin (1.f, field.outer[i] * .93f * intensity));
            const auto near = hot.withAlpha (juce::jmin (1.f, field.inner[i] * 1.11f * intensity));
            output.setPixelColour (x, y, wide.overlaidWith (near));
        }
    return image;
}
} // namespace bloom

//==============================================================================
// Cached Gaussian glow behind a run of lit LED segments (generalised from RMX
// MeterBloom). One segment is blurred once; a run of n segments is the sum of
// shifted copies (Gaussian blur is linear), cached per n. Painting only blits.
// draw() takes the first segment of the run (top-most for a vertical stack,
// left-most for a horizontal one) and the step to the next.
class LedGlow
{
public:
    void setTuning (float newIntensity, float newRadius, juce::Colour newColour)
    {
        if (newRadius != radius) segment = {};
        if (newRadius != radius || newIntensity != intensity || newColour != colour) runs.clear();
        intensity = newIntensity; radius = newRadius; colour = newColour;
    }
    void setOpacity (float value) noexcept { opacity = value; }
    bool enabled() const noexcept { return intensity > 0.f; }
    int reach() const noexcept { return enabled() ? (int) std::ceil (3.f * outerSigma()) + 2 : 0; }

    void draw (juce::Graphics& g, juce::Rectangle<float> first, int count, juce::Point<float> step)
    {
        if (! enabled() || count <= 0 || opacity <= 0.f) return;
        const int w = juce::roundToInt (first.getWidth()), h = juce::roundToInt (first.getHeight());
        const int sx = juce::roundToInt (step.x), sy = juce::roundToInt (step.y);
        if (w != width || h != height || sx != stepX || sy != stepY)
        {
            width = w; height = h; stepX = sx; stepY = sy;
            segment = {};
            runs.clear();
        }
        if ((int) runs.size() < count) runs.resize ((size_t) count);
        auto& image = runs[(size_t) count - 1];
        if (image.isNull()) image = render (count);
        const int pad = reach();
        juce::Graphics::ScopedSaveState saved { g };
        if (opacity < 1.f) g.setOpacity (opacity);
        g.drawImageTransformed (image, juce::AffineTransform::scale (1.f / (float) bloom::resolutionFor (radius))
                                           .translated (first.getX() - (float) pad, first.getY() - (float) pad));
    }

private:
    float innerSigma() const noexcept { return (1.12f + (float) juce::jmin (width, height) * .014f) * radius; }
    float outerSigma() const noexcept { return (2.70f + (float) juce::jmin (width, height) * .037f) * radius; }

    juce::Image render (int count)
    {
        const int scale = bloom::resolutionFor (radius);
        if (segment.width == 0)
        {
            const int pad = reach();
            juce::Image silhouette (juce::Image::SingleChannel, scale * (width + 2 * pad), scale * (height + 2 * pad),
                                    true, juce::SoftwareImageType {});
            {
                juce::Graphics s (silhouette);
                s.setColour (juce::Colours::white);
                s.fillRect (scale * pad, scale * pad, scale * width, scale * height);
            }
            segment = bloom::blur (silhouette, (float) scale * innerSigma(), (float) scale * outerSigma());
        }
        const int dx = stepX * scale, dy = stepY * scale;
        bloom::Field run;
        run.width = segment.width + (count - 1) * dx;
        run.height = segment.height + (count - 1) * dy;
        run.inner.assign ((size_t) (run.width * run.height), 0.f);
        run.outer.assign ((size_t) (run.width * run.height), 0.f);
        for (int i = 0; i < count; ++i)
            for (int y = 0; y < segment.height; ++y)
                for (int x = 0; x < segment.width; ++x)
                {
                    const auto from = (size_t) (y * segment.width + x);
                    const auto to = (size_t) ((y + i * dy) * run.width + x + i * dx);
                    run.inner[to] += segment.inner[from];
                    run.outer[to] += segment.outer[from];
                }
        return bloom::colourise (run, intensity, colour, colour.brighter (0.35f));
    }

    float intensity = 0.f, radius = 1.f, opacity = 1.f;
    juce::Colour colour;
    int width = 0, height = 0, stepX = 0, stepY = 0;
    bloom::Field segment;
    std::vector<juce::Image> runs;
};

//==============================================================================
// Glow for the moving traces. Traces are drawn into a quarter-size mask and
// softened with three running-sum box blurs (cost independent of radius). The
// mask is rebuilt only when the traces change; an intensity change recolours.
class VisualBloom
{
public:
    static constexpr int downscale = 4;

    template <class PaintMask>
    void draw (juce::Graphics& g, int width, int height, float radius, float intensity, juce::Colour colour,
               bool stale, PaintMask paintMask)
    {
        const int w = width / downscale + 1, h = height / downscale + 1;
        const bool resized = mask.getWidth() != w || mask.getHeight() != h;
        if (stale || resized || radius != cachedRadius)
        {
            if (resized)
            {
                mask = juce::Image { juce::Image::SingleChannel, w, h, true, juce::SoftwareImageType {} };
                glow = juce::Image { juce::Image::ARGB, w, h, true, juce::SoftwareImageType {} };
            }
            mask.clear (mask.getBounds());
            {
                juce::Graphics m { mask };
                m.addTransform (juce::AffineTransform::scale (1.f / downscale));
                paintMask (m);
            }
            blur (1.6f * radius);
            cachedRadius = radius;
            cachedIntensity = -1.f;
            ++builds;
        }
        if (intensity != cachedIntensity || colour != cachedColour)
        {
            paintGlow (intensity, colour);
            cachedIntensity = intensity;
            cachedColour = colour;
        }
        juce::Graphics::ScopedSaveState saved { g };
        g.setOpacity (1.f);
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
        g.drawImageTransformed (glow, juce::AffineTransform::scale ((float) downscale));
    }

    int buildCount() const noexcept { return builds; }

private:
    void blur (float radius)
    {
        const int w = mask.getWidth(), h = mask.getHeight();
        field.resize ((size_t) (w * h));
        {
            const juce::Image::BitmapData pixels { mask, juce::Image::BitmapData::readOnly };
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    field[(size_t) (y * w + x)] = *pixels.getPixelPointer (x, y) / 255.f;
        }
        for (int pass = 0; pass < 3; ++pass)
        {
            for (int y = 0; y < h; ++y) box (field.data() + y * w, w, 1, radius);
            for (int x = 0; x < w; ++x) box (field.data() + x, h, w, radius);
        }
    }

    void box (float* data, int length, int stride, float radius)
    {
        const int whole = (int) radius;
        const float part = radius - (float) whole;
        sums.resize ((size_t) length + 1);
        sums[0] = 0.f;
        for (int i = 0; i < length; ++i) sums[(size_t) i + 1] = sums[(size_t) i] + data[i * stride];
        const auto at = [&] (int i) { return i < 0 || i >= length ? 0.f : sums[(size_t) i + 1] - sums[(size_t) i]; };
        line.resize ((size_t) length);
        const float norm = 1.f / ((float) (2 * whole + 1) + 2.f * part);
        for (int i = 0; i < length; ++i)
            line[(size_t) i] = (sums[(size_t) std::min (length, i + whole + 1)] - sums[(size_t) std::max (0, i - whole)]
                                + part * (at (i - whole - 1) + at (i + whole + 1))) * norm;
        for (int i = 0; i < length; ++i) data[i * stride] = line[(size_t) i];
    }

    void paintGlow (float intensity, juce::Colour colour)
    {
        juce::Image::BitmapData pixels { glow, juce::Image::BitmapData::writeOnly };
        const float gain = 1.9f * intensity;
        for (int y = 0; y < glow.getHeight(); ++y)
            for (int x = 0; x < glow.getWidth(); ++x)
            {
                // Soft ceiling: dense regions keep their colour instead of going solid.
                const float energy = field[(size_t) (y * glow.getWidth() + x)] * gain;
                pixels.setPixelColour (x, y, colour.withAlpha (.85f * (1.f - std::exp (-energy))));
            }
    }

    juce::Image mask, glow;
    std::vector<float> field, sums, line;
    float cachedRadius = -1.f, cachedIntensity = -1.f;
    juce::Colour cachedColour;
    int builds = 0;
};

//==============================================================================
// An invisible area over the wordmark. Ten clicks within five seconds open the
// VISUAL LAB. It draws nothing.
class HiddenUnlock final : public juce::Component
{
public:
    static constexpr int clicksNeeded = 10;
    static constexpr juce::int64 windowMs = 5000;
    std::function<void()> onUnlock;

    HiddenUnlock()
    {
        setComponentID ("logo");
        setTitle ("LPC Voice Lab");
        setMouseClickGrabsKeyboardFocus (false);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isLeftButtonDown()) return;
        registerClick (e.eventTime.toMilliseconds());
    }

    void registerClick (juce::int64 now)
    {
        times[next] = now;
        next = (next + 1) % times.size();
        count = juce::jmin (count + 1, clicksNeeded);
        if (count == clicksNeeded && now - times[next] <= windowMs)
        {
            count = 0;
            if (onUnlock) onUnlock();
        }
    }

private:
    std::array<juce::int64, clicksNeeded> times {};
    size_t next = 0;
    int count = 0;
};

//==============================================================================
// Saved per computer user, never in plug-in state, presets or automation.
//   Windows: %APPDATA%\solidtakes\LPC Voice Lab\visual-preferences.xml
//   macOS:   ~/Library/Application Support/solidtakes/LPC Voice Lab/visual-preferences.xml
// LPCVL_VISUAL_PREFS overrides the path ("off" disables), for testing.
namespace preferences
{
inline juce::File file()
{
    const auto chosen = juce::SystemStats::getEnvironmentVariable ("LPCVL_VISUAL_PREFS", {});
    if (chosen == "off") return {};
    if (chosen.isNotEmpty()) return juce::File { chosen };
    auto folder = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    folder = folder.getChildFile ("Application Support");
   #endif
    return folder.getChildFile ("solidtakes").getChildFile ("LPC Voice Lab").getChildFile ("visual-preferences.xml");
}

inline juce::String toText (const VisualSettings& s)
{
    juce::XmlElement xml { "LPCVL_VISUALS" };
    xml.setAttribute ("version", 1);
    xml.setAttribute ("palette", s.palette);
    xml.setAttribute ("glare", s.glare ? 1 : 0);
    xml.setAttribute ("eco", s.eco ? 1 : 0);
    for (const auto& control : tuningControls()) xml.setAttribute (control.id, (double) (s.values.*control.value));
    xml.setAttribute ("source", (int) s.reactive.source);
    xml.setAttribute ("strength", (double) s.reactive.strength);
    xml.setAttribute ("attack", (double) s.reactive.attackMs);
    xml.setAttribute ("release", (double) s.reactive.releaseMs);
    for (size_t i = 0; i < reactiveTargets.size(); ++i)
    {
        const juce::String id { reactiveTargets[i].id };
        xml.setAttribute (id + "-on", s.reactive.ranges[i].enabled ? 1 : 0);
        xml.setAttribute (id + "-min", (double) s.reactive.ranges[i].low);
        xml.setAttribute (id + "-max", (double) s.reactive.ranges[i].high);
    }
    return xml.toString();
}

// Anything missing or invalid keeps its factory value; numbers are limited to
// the slider ranges. A file that is not ours changes nothing.
inline bool fromText (const juce::String& text, VisualSettings& out)
{
    const auto xml = juce::parseXML (text);
    if (xml == nullptr || ! xml->hasTagName ("LPCVL_VISUALS")) return false;
    const auto read = [&] (const juce::String& name, float fallback, float low, float high)
    {
        const auto value = (float) xml->getDoubleAttribute (name, fallback);
        return std::isfinite (value) ? juce::jlimit (low, high, value) : fallback;
    };
    VisualSettings loaded;
    loaded.palette = juce::jlimit (0, (int) palettes().size() - 1, xml->getIntAttribute ("palette", 0));
    loaded.glare = xml->getIntAttribute ("glare", 1) != 0;
    loaded.eco = xml->getIntAttribute ("eco", 0) != 0;
    for (const auto& control : tuningControls())
        loaded.values.*control.value = read (control.id, loaded.values.*control.value, control.low, control.high);
    loaded.reactive.source = (EnergySource) juce::jlimit (0, 3, xml->getIntAttribute ("source", 0));
    loaded.reactive.strength = read ("strength", loaded.reactive.strength, 0.f, 2.f);
    loaded.reactive.attackMs = read ("attack", loaded.reactive.attackMs, 10.f, 500.f);
    loaded.reactive.releaseMs = read ("release", loaded.reactive.releaseMs, 50.f, 2000.f);
    for (size_t i = 0; i < reactiveTargets.size(); ++i)
    {
        const auto& control = tuningControls()[reactiveTargets[i].control];
        const juce::String id { reactiveTargets[i].id };
        auto& range = loaded.reactive.ranges[i];
        range.enabled = xml->getIntAttribute (id + "-on", range.enabled ? 1 : 0) != 0;
        range.low = read (id + "-min", range.low, control.low, control.high);
        range.high = read (id + "-max", range.high, control.low, control.high);
    }
    out = loaded;
    return true;
}

inline void load (VisualSettings& settings)
{
    const auto source = file();
    if (source != juce::File {} && source.existsAsFile() && source.getSize() < 65536)
        fromText (source.loadFileAsString(), settings);
}

inline bool save (const juce::String& text)
{
    const auto target = file();
    if (target == juce::File {}) return true;
    return target.getParentDirectory().createDirectory().wasOk() && target.replaceWithText (text);
}
} // namespace preferences
} // namespace lpcvis

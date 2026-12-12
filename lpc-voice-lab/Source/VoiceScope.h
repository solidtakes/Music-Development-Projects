#pragma once

// Alpha 0.7.0 visualiser: measured spectrum / waterfall of voice, carrier and
// output, F1-F3 formant markers and 28 illuminated LPC-envelope bins.
//
// Rendering follows the RMX Lab VIS-05 engine: near-black display, dim grid,
// sharp trace cores over a cached Gaussian-style bloom, smooth decay, and
// audio-reactive amplitude / brightness / bloom driven by measured energy.
// All analysis runs here on the message thread, fed by the lock-free
// AnalysisTap; nothing here touches the audio or its parameters.

#include "AnalysisTap.h"
#include "VisualEngine.h"

#include <complex>

namespace lpcvis
{
//==============================================================================
// Small in-place radix-2 FFT, so the plug-in needs no extra JUCE module.
class Fft
{
public:
    explicit Fft (int order) : size (1 << order), twiddle ((size_t) size / 2), reversed ((size_t) size)
    {
        for (int i = 0; i < size / 2; ++i)
            twiddle[(size_t) i] = std::polar (1.0f, -juce::MathConstants<float>::twoPi * (float) i / (float) size);
        for (int i = 0; i < size; ++i)
        {
            int r = 0;
            for (int b = 1, v = i; b < size; b <<= 1, v >>= 1) r = (r << 1) | (v & 1);
            reversed[(size_t) i] = r;
        }
    }
    int getSize() const noexcept { return size; }

    void perform (std::complex<float>* data) const noexcept
    {
        for (int i = 0; i < size; ++i)
            if (i < reversed[(size_t) i]) std::swap (data[i], data[reversed[(size_t) i]]);
        for (int len = 2; len <= size; len <<= 1)
        {
            const int half = len / 2, stride = size / len;
            for (int start = 0; start < size; start += len)
                for (int k = 0; k < half; ++k)
                {
                    const auto t = twiddle[(size_t) (k * stride)] * data[start + k + half];
                    data[start + k + half] = data[start + k] - t;
                    data[start + k] += t;
                }
        }
    }

private:
    int size;
    std::vector<std::complex<float>> twiddle;
    std::vector<int> reversed;
};

//==============================================================================
// Small flat button drawn in the display's own style.
class ScopeButton final : public juce::Button
{
public:
    ScopeButton (const juce::String& name, const juce::String& id) : juce::Button (name)
    {
        setComponentID (id);
        setMouseClickGrabsKeyboardFocus (false);
    }
    juce::Colour dot;          // trace colour; transparent for the view buttons
    const Palette* palette = nullptr;

    void paintButton (juce::Graphics& g, bool hover, bool) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        const bool on = getToggleState();
        const bool isTrace = ! dot.isTransparent();
        if (! isTrace && on)
        {
            g.setColour (juce::Colour (0xff2f2766));
            g.fillRoundedRectangle (r, 3.f);
        }
        g.setColour (! isTrace && on ? juce::Colour (0xff9b6bff) : hover ? juce::Colour (0xff4a4d55) : juce::Colour (0xff2e3033));
        g.drawRoundedRectangle (r, 3.f, 1.f);
        auto label = r.reduced (8.f, 0.f);
        if (isTrace)
        {
            const auto d = label.removeFromLeft (8.f).withSizeKeepingCentre (8.f, 8.f);
            if (on)
            {
                g.setColour (dot.withAlpha (0.35f));
                g.fillEllipse (d.expanded (3.f));
            }
            g.setColour (on ? dot : juce::Colour (0xff2a2c2f));
            g.fillEllipse (d);
            label.removeFromLeft (6.f);
        }
        g.setColour (on ? (isTrace ? juce::Colour (0xffece6dc) : juce::Colour (0xffe2d4ff)) : juce::Colour (0xff8a847c));
        g.setFont (font);
        g.drawText (getButtonText(), label, isTrace ? juce::Justification::centredLeft : juce::Justification::centred);
    }
    juce::Font font { juce::FontOptions (12.f) };
};

//==============================================================================
// Antialiased polyline canvas for the waterfall (Xiaolin Wu lines blended
// straight into an ARGB image at the physical pixel scale). Thin history rows
// cost a fraction of Graphics::strokePath, which builds an edge table for
// every row; the look is the same 1-2 px lines.
class LineCanvas
{
public:
    // Covers `area` (logical) at `scale` physical pixels per logical pixel.
    void begin (juce::Rectangle<float> area, float scale)
    {
        origin = area.getPosition();
        pixelScale = scale;
        const int w = juce::jmax (1, (int) std::ceil (area.getWidth() * scale));
        const int h = juce::jmax (1, (int) std::ceil (area.getHeight() * scale));
        if (image.getWidth() != w || image.getHeight() != h)
            image = juce::Image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType {});
        else
            image.clear (image.getBounds());
        data = std::make_unique<juce::Image::BitmapData> (image, juce::Image::BitmapData::readWrite);
    }

    // Logical coordinates; width in logical pixels.
    void polyline (const juce::Point<float>* points, int count, juce::Colour colour, float width)
    {
        const float pw = width * pixelScale;
        // Up to 2.5 physical px is one strand (crisp hairline on Retina).
        const int strands = pw < 2.5f ? 1 : juce::roundToInt (pw);
        const float alpha = colour.getFloatAlpha() * juce::jmin (1.f, pw / (float) strands);
        if (alpha <= 0.002f) return;
        const auto c = colour.withAlpha (1.f).getPixelARGB();
        for (int i = 1; i < count; ++i)
        {
            const auto a = toPixel (points[i - 1]), b = toPixel (points[i]);
            for (int s = 0; s < strands; ++s)
            {
                const float offset = (float) s - (float) (strands - 1) * 0.5f;
                if (std::abs (b.x - a.x) >= std::abs (b.y - a.y))
                    line (a.x, a.y + offset, b.x, b.y + offset, c, alpha);
                else
                    line (a.x + offset, a.y, b.x + offset, b.y, c, alpha);
            }
        }
    }

    void end (juce::Graphics& g)
    {
        data.reset();
        g.drawImageTransformed (image, juce::AffineTransform::scale (1.f / pixelScale).translated (origin));
    }

private:
    juce::Point<float> toPixel (juce::Point<float> p) const noexcept { return (p - origin) * pixelScale; }

    void plot (int x, int y, juce::PixelARGB c, float coverage) noexcept
    {
        if (x < 0 || y < 0 || x >= data->width || y >= data->height || coverage <= 0.f) return;
        const auto a = (juce::uint8) juce::jlimit (0, 255, (int) (coverage * 255.f + 0.5f));
        juce::PixelARGB src (a, c.getRed(), c.getGreen(), c.getBlue());
        src.premultiply();
        reinterpret_cast<juce::PixelARGB*> (data->getPixelPointer (x, y))->blend (src);
    }

    void line (float x0, float y0, float x1, float y1, juce::PixelARGB c, float alpha) noexcept
    {
        const bool steep = std::abs (y1 - y0) > std::abs (x1 - x0);
        if (steep) { std::swap (x0, y0); std::swap (x1, y1); }
        if (x0 > x1) { std::swap (x0, x1); std::swap (y0, y1); }
        const float dx = x1 - x0, gradient = dx < 1e-4f ? 1.f : (y1 - y0) / dx;
        const auto put = [&] (int major, int minor, float cov)
        {
            if (steep) plot (minor, major, c, cov * alpha);
            else plot (major, minor, c, cov * alpha);
        };
        const int xs = (int) std::floor (x0 + 0.5f), xe = (int) std::floor (x1 + 0.5f);
        float y = y0 + gradient * ((float) xs - x0);
        for (int x = xs; x <= xe; ++x, y += gradient)
        {
            const float fy = std::floor (y), f = y - fy;
            const float edge = (x == xs || x == xe) ? 0.5f : 1.f;   // shared end points
            put (x, (int) fy, (1.f - f) * edge);
            put (x, (int) fy + 1, f * edge);
        }
    }

    juce::Image image;
    std::unique_ptr<juce::Image::BitmapData> data;
    juce::Point<float> origin;
    float pixelScale = 1.f;
};

//==============================================================================
class VoiceScope final : public juce::Component, private juce::Timer
{
public:
    static constexpr int bins = 28, binSegments = 8, waterfallRows = 36, waterfallBands = 96;
    enum Trace { output = 0, carrier = 1, voice = 2 };

    explicit VoiceScope (AnalysisTap& t) : tap (t), fft (12)
    {
        setComponentID ("visualiser");
        setTitle ("Visualiser");
        setDescription ("Measured spectrum of the voice, carrier and output, and the LPC envelope");
        const char* viewNames[] { "SPECTRUM", "WATERFALL" };
        for (int i = 0; i < 2; ++i)
        {
            auto& b = viewButtons[(size_t) i];
            b = std::make_unique<ScopeButton> (viewNames[i], i == 0 ? "view_spectrum" : "view_waterfall");
            b->onClick = [this, i] { setWaterfall (i == 1); };
            addAndMakeVisible (*b);
        }
        const char* traceNames[] { "OUTPUT", "CARRIER", "VOICE" };
        const char* traceIds[] { "trace_output", "trace_carrier", "trace_voice" };
        for (int i = 0; i < 3; ++i)
        {
            auto& b = traceButtons[(size_t) i];
            b = std::make_unique<ScopeButton> (traceNames[i], traceIds[i]);
            b->setClickingTogglesState (true);
            b->setToggleState (true, juce::dontSendNotification);
            b->onClick = [this] { stale = true; repaint(); };
            addAndMakeVisible (*b);
        }
        setWaterfall (false);
        setPalette (palettes()[0]);
        for (auto& ch : ring) ch.fill (0.f);
        for (auto& trace : display) trace.fill (0.f);
        for (auto& history : waterfall) for (auto& row : history) row.fill (0.f);
        binLevel.fill (0.f);
        formants.fill (0.f);
    }

    ~VoiceScope() override
    {
        stopTimer();
        tap.active.store (false, std::memory_order_relaxed);
    }

    // Layout: header 24, plot, bins 48, status line. Plot height set by the editor.
    void setPlotHeight (int h) { plotHeight = h; resized(); repaint(); }
    static int totalHeightFor (int plot) noexcept { return 10 + 24 + 6 + plot + 10 + 48 + 6 + 12 + 8; }

    void setPalette (const Palette& p)
    {
        palette = &p;
        for (auto& b : viewButtons) b->palette = &p;
        traceButtons[0]->dot = p.output.bloom;
        traceButtons[1]->dot = p.carrier.bloom;
        traceButtons[2]->dot = p.voice.bloom;
        for (auto& b : traceButtons) b->repaint();
        stale = true;
        repaint();
    }

    void setFonts (const juce::Font& legend, const juce::Font& mono)
    {
        legendFont = legend;
        monoFont = mono;
        for (auto& b : viewButtons) b->font = legend.withHeight (13.f).withExtraKerningFactor (0.10f);
        for (auto& b : traceButtons) b->font = legend.withHeight (13.f).withExtraKerningFactor (0.10f);
    }

    // Rendering only: amplitude, brightness, bloom, grid and LED values.
    void setTuning (const VisualTuning& v)
    {
        if (v.visualAmplitude != tuning.visualAmplitude) stale = true;
        if (tuning.visualBloom <= 0.f) stale = true;
        tuning = v;
        repaint();
    }

    void setEngineName (const juce::String& name) { engineName = name; repaint(); }

    // LED bins glow: the cached sprites are rendered at the intensity given and
    // faded with opacity, so reactive changes never re-render them.
    void setLedGlow (float intensity, float radius, float opacity)
    {
        ledIntensity = intensity; ledRadius = radius; ledOpacity = opacity;
    }

    bool isWaterfall() const noexcept { return waterfallView; }
    void setWaterfall (bool on)
    {
        waterfallView = on;
        viewButtons[0]->setToggleState (! on, juce::dontSendNotification);
        viewButtons[1]->setToggleState (on, juce::dontSendNotification);
        stale = true;
        repaint();
    }
    bool traceEnabled (Trace t) const noexcept { return traceButtons[(size_t) t]->getToggleState(); }

    // Economy graphics: no bloom pass, half the waterfall history, 20 Hz.
    void setEco (bool on)
    {
        if (eco == on) return;
        eco = on;
        stale = true;
        if (isTimerRunning()) startTimerHz (frameRate());
        repaint();
    }
    bool isEco() const noexcept { return eco; }
    int frameRate() const noexcept { return eco ? 20 : 30; }

    // 0 (-60 dBFS) .. 1 (-12 dBFS) measured over the last tick.
    float measuredEnergy (EnergySource source) const noexcept
    {
        switch (source)
        {
            case EnergySource::output:  return energy[output];
            case EnergySource::voice:   return energy[voice];
            case EnergySource::carrier: return energy[carrier];
            case EnergySource::combined: break;
        }
        return std::max ({ energy[0], energy[1], energy[2] });
    }

    std::function<void (double seconds)> onFrame;   // editor hooks reactive tuning here

    // Test / benchmark access: run one analysis step at the given time.
    void advance (double nowMs)
    {
        const double seconds = lastMs > 0. ? juce::jlimit (0.0, 0.25, (nowMs - lastMs) * .001) : 1.0 / 30.0;
        lastMs = nowMs;
        collect();
        analyse (seconds);
        if (onFrame) onFrame (seconds);
        ++frames;
        repaint();
    }
    void setAnalysisActiveForTest (bool on) { tap.active.store (on, std::memory_order_relaxed); }
    uint64_t frameCount() const noexcept { return frames; }
    std::array<float, 3> formantFrequencies() const noexcept { return formants; }
    const std::array<float, bins>& binLevels() const noexcept { return binLevel; }
    float waterfallPeak (Trace t) const noexcept
    {
        float peak = 0.f;
        for (const float v : waterfall[(size_t) t][(size_t) waterfallHead]) peak = std::max (peak, v);
        return peak;
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12, 10);
        auto header = area.removeFromTop (24);
        for (auto& b : viewButtons) { b->setBounds (header.removeFromLeft (b.get() == viewButtons[0].get() ? 84 : 92)); header.removeFromLeft (6); }
        for (int i = 0; i < 3; ++i)
        {
            auto& b = traceButtons[(size_t) (2 - i)];   // right to left: OUTPUT is right-most
            b->setBounds (header.removeFromRight (i == 0 ? 82 : 86));
            header.removeFromRight (6);
        }
        area.removeFromTop (6);
        plot = area.removeFromTop (plotHeight).toFloat();
        area.removeFromTop (10);
        binArea = area.removeFromTop (48).toFloat();
        area.removeFromTop (6);
        statusArea = area.removeFromTop (12).toFloat();
        mappedWidth = -1;
        stale = true;
    }

    void paint (juce::Graphics& g) override
    {
        const auto& p = *palette;
        const auto bounds = getLocalBounds().toFloat();
        g.setColour (p.background);
        g.fillRoundedRectangle (bounds, 6.f);
        g.setColour (p.border);
        g.drawRoundedRectangle (bounds.reduced (0.5f), 6.f, 1.f);

        ensureMapping();
        drawGrid (g);
        {
            juce::Graphics::ScopedSaveState clip { g };
            g.reduceClipRegion (plot.toNearestInt().withTrimmedTop (-2));
            if (waterfallView) drawWaterfall (g);
            else drawSpectrum (g);
        }
        drawBins (g);
        drawStatus (g);
        stale = false;
    }

    void visibilityChanged() override { updateTimer(); }
    void parentHierarchyChanged() override { updateTimer(); }

private:
    //==========================================================================
    void updateTimer()
    {
        const bool showing = isShowing();
        if (showing != tap.active.load (std::memory_order_relaxed))
        {
            tap.active.store (showing, std::memory_order_relaxed);
            tap.discard();
        }
        if (showing) startTimerHz (frameRate());
        else stopTimer();
    }
    void timerCallback() override
    {
        // A minimised or hidden host window sends no visibility change: idle
        // at 4 Hz (no analysis, no drawing, no audio copy) until it returns.
        const bool showing = isShowing();
        if (showing != tap.active.load (std::memory_order_relaxed))
        {
            tap.active.store (showing, std::memory_order_relaxed);
            tap.discard();
            startTimerHz (showing ? frameRate() : 4);
            lastMs = 0.0;
        }
        if (showing) advance (juce::Time::getMillisecondCounterHiRes());
    }

    void collect()
    {
        const double rate = tap.sampleRate.load (std::memory_order_relaxed);
        if (rate != sampleRate && rate >= 8000.0)
        {
            sampleRate = rate;
            mappedWidth = -1;
        }
        std::array<double, 3> sum {};
        int count = 0;
        tap.drain ([&] (const AnalysisTap::Frame& f)
        {
            for (size_t c = 0; c < 3; ++c)
            {
                const float v = std::isfinite (f[c]) ? juce::jlimit (-4.f, 4.f, f[c]) : 0.f;
                ring[c][(size_t) writePos] = v;
                sum[c] += (double) v * v;
            }
            writePos = (writePos + 1) & (ringSize - 1);
            ++count;
        });
        newSamples = count;
        for (size_t c = 0; c < 3; ++c)
        {
            const float rms = count > 0 ? (float) std::sqrt (sum[c] / count) : 0.f;
            const float db = juce::Decibels::gainToDecibels (rms, -100.f);
            const float target = juce::jlimit (0.f, 1.f, (db + 60.f) / 48.f);
            energy[c] = count > 0 ? target : energy[c] * 0.8f;
        }
    }

    // Maps display columns to FFT bins (log 50 Hz - 20 kHz).
    void ensureMapping()
    {
        const int columns = juce::jlimit (2, 1024, (int) plot.getWidth() / 2);
        if (columns == mappedWidth) return;
        mappedWidth = columns;
        columnBins.resize ((size_t) columns);
        const int n = fft.getSize();
        for (int c = 0; c < columns; ++c)
        {
            const double f0 = xToHz ((double) c / (columns - 1) - 0.5 / columns);
            const double f1 = xToHz ((double) c / (columns - 1) + 0.5 / columns);
            columnBins[(size_t) c] = { (float) (f0 * n / sampleRate), (float) (f1 * n / sampleRate),
                                       (float) (3.0 * std::log2 (juce::jmax (1.0, (f0 + f1) * 0.5) / 1000.0)) };
        }
        for (auto& trace : display) trace.fill (0.f);
    }
    static constexpr double minHz = 50.0, maxHz = 20000.0;
    static double xToHz (double x) { return minHz * std::pow (maxHz / minHz, juce::jlimit (0.0, 1.0, x)); }
    static float hzToX (double hz) { return (float) (std::log (hz / minHz) / std::log (maxHz / minHz)); }

    void analyse (double seconds)
    {
        ensureMapping();
        const int n = fft.getSize();
        const bool live = newSamples > 0;
        const float fall = (float) (seconds * 0.55);   // ~36 dB/s visual decay over a 66 dB scale
        for (size_t t = 0; t < 3; ++t)
        {
            const size_t channel = t == output ? AnalysisTap::output : t == carrier ? AnalysisTap::carrier : AnalysisTap::voice;
            auto& shown = display[t];
            if (live)
            {
                float windowSum = 0.f;
                for (int i = 0; i < n; ++i)
                {
                    const float w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) n);
                    windowSum += w;
                    buffer[(size_t) i] = { ring[channel][(size_t) ((writePos - n + i) & (ringSize - 1))] * w, 0.f };
                }
                fft.perform (buffer.data());
                const float norm = 2.f / windowSum;
                for (size_t c = 0; c < (size_t) mappedWidth; ++c)
                {
                    const auto& m = columnBins[c];
                    float mag = 0.f;
                    if (m.hi - m.lo < 1.f)
                    {
                        const float k = juce::jlimit (1.f, (float) n / 2 - 2.f, (m.lo + m.hi) * 0.5f);
                        const int k0 = (int) k;
                        const float fr = k - (float) k0;
                        mag = std::abs (buffer[(size_t) k0]) * (1.f - fr) + std::abs (buffer[(size_t) k0 + 1]) * fr;
                    }
                    else
                        for (int k = juce::jmax (1, (int) m.lo); k <= juce::jmin (n / 2 - 1, (int) m.hi); ++k)
                            mag = std::max (mag, std::abs (buffer[(size_t) k]));
                    const float db = juce::Decibels::gainToDecibels (mag * norm, -120.f) + m.tilt;
                    const float level = juce::jlimit (0.f, 1.f, (db + 66.f) / 66.f);
                    shown[c] = level >= shown[c] ? shown[c] + (level - shown[c]) * 0.75f : std::max (level, shown[c] - fall);
                }
            }
            else
                for (size_t c = 0; c < (size_t) mappedWidth; ++c) shown[c] = std::max (0.f, shown[c] - fall);
        }

        // Waterfall: one row every other frame, kept for each trace so the
        // OUTPUT / CARRIER / VOICE toggles work in both views.
        if (++waterfallTick >= 2)
        {
            waterfallTick = 0;
            waterfallHead = (waterfallHead + 1) % waterfallRows;
            for (size_t t = 0; t < 3; ++t)
            {
                auto& row = waterfall[t][(size_t) waterfallHead];
                for (int b = 0; b < waterfallBands; ++b)
                {
                    const int c = juce::jlimit (0, mappedWidth - 1, (int) std::round ((double) b / (waterfallBands - 1) * (mappedWidth - 1)));
                    row[(size_t) b] = display[t][(size_t) c];
                }
            }
        }

        analyseLpc (seconds, live);
        stale = true;
    }

    // LPC envelope of the voice: autocorrelation + Levinson-Durbin, order 18,
    // at ~24 kHz. F1-F3 are the first three envelope peaks between 150 Hz and
    // 4.5 kHz. Display only; the engines run their own analysis.
    void analyseLpc (double seconds, bool live)
    {
        constexpr int order = 18, length = 768;
        const int decimate = juce::jmax (1, (int) std::round (sampleRate / 24000.0));
        const double rate = sampleRate / decimate;
        float binFall = (float) (seconds * 1.6);
        bool voiced = false;
        std::array<double, order + 1> a {};
        double err = 0.0;
        if (live)
        {
            std::array<float, length> x {};
            const int start = writePos - length * decimate;
            for (int i = 0; i < length; ++i)
            {
                float acc = 0.f;
                for (int d = 0; d < decimate; ++d)
                    acc += ring[AnalysisTap::voice][(size_t) ((start + i * decimate + d) & (ringSize - 1))];
                x[(size_t) i] = acc / (float) decimate;
            }
            float previous = 0.f;
            double power = 0.0;
            for (int i = 0; i < length; ++i)
            {
                const float emphasised = x[(size_t) i] - 0.94f * previous;
                previous = x[(size_t) i];
                const float w = 0.54f - 0.46f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (length - 1));
                lpcFrame[(size_t) i] = emphasised * w;
                power += (double) x[(size_t) i] * x[(size_t) i];
            }
            const double rms = std::sqrt (power / length);
            if (rms > 0.0015)   // about -56 dBFS
            {
                std::array<double, order + 1> r {};
                for (int k = 0; k <= order; ++k)
                {
                    double s = 0.0;
                    for (int i = k; i < length; ++i) s += (double) lpcFrame[(size_t) i] * lpcFrame[(size_t) (i - k)];
                    const double lag = std::exp (-0.5 * std::pow (2.0 * juce::MathConstants<double>::pi * 60.0 * k / rate, 2.0));
                    r[(size_t) k] = s / length * lag;
                }
                r[0] *= 1.0001;
                a[0] = 1.0;
                err = r[0];
                std::array<double, order + 1> tmp {};
                for (int i = 1; i <= order && err > 1e-12; ++i)
                {
                    double acc = r[(size_t) i];
                    for (int j = 1; j < i; ++j) acc += a[(size_t) j] * r[(size_t) (i - j)];
                    const double k = -acc / err;
                    tmp = a;
                    for (int j = 1; j < i; ++j) a[(size_t) j] = tmp[(size_t) j] + k * tmp[(size_t) (i - j)];
                    a[(size_t) i] = k;
                    err *= (1.0 - k * k);
                }
                voiced = err > 1e-12;
            }
        }

        const auto envelopeDb = [&] (double hz)
        {
            const double w = juce::MathConstants<double>::twoPi * hz / rate;
            std::complex<double> sum = 1.0;
            for (int k = 1; k <= order; ++k) sum += a[(size_t) k] * std::polar (1.0, -w * k);
            return 10.0 * std::log10 (err + 1e-20) - 20.0 * std::log10 (std::abs (sum) + 1e-12);
        };

        for (int b = 0; b < bins; ++b)
        {
            const double hz = 80.0 * std::pow (12000.0 / 80.0, (double) b / (bins - 1));
            float target = 0.f;
            if (voiced && hz < rate * 0.48)
                target = juce::jlimit (0.f, 1.f, (float) ((envelopeDb (hz) + 72.0) / 52.0));
            auto& level = binLevel[(size_t) b];
            level = target >= level ? level + (target - level) * 0.8f : std::max (target, level - binFall);
        }

        std::array<float, 3> found {};
        int count = 0;
        if (voiced)
        {
            constexpr int points = 220;
            double prev2 = -1e9, prev1 = -1e9, lastHz = 0.0;
            for (int i = 0; i < points && count < 3; ++i)
            {
                const double hz = 150.0 * std::pow (4500.0 / 150.0, (double) i / (points - 1));
                const double v = envelopeDb (hz);
                if (i >= 2 && prev1 > prev2 && prev1 >= v)
                {
                    const double peakHz = 150.0 * std::pow (4500.0 / 150.0, (double) (i - 1) / (points - 1));
                    if (count == 0 || peakHz - lastHz > 180.0)
                    {
                        found[(size_t) count++] = (float) peakHz;
                        lastHz = peakHz;
                    }
                }
                prev2 = prev1;
                prev1 = v;
            }
        }
        for (size_t i = 0; i < 3; ++i)
        {
            if ((int) i < count)
                formants[i] = formants[i] > 0.f ? formants[i] + (found[i] - formants[i]) * 0.45f : found[i];
            formantAlpha[i] = juce::jlimit (0.f, 1.f, formantAlpha[i] + ((int) i < count ? 0.25f : -(float) seconds * 1.5f));
        }
    }

    //==========================================================================
    static juce::Colour brightened (juce::Colour colour, float amount)
    {
        if (amount == 1.f) return colour;
        const int peak = std::max ({ colour.getRed(), colour.getGreen(), colour.getBlue(), juce::uint8 { 1 } });
        const float gain = std::min (amount, 255.f / (float) peak);
        const auto scaled = [gain] (juce::uint8 v) { return (juce::uint8) juce::jlimit (0, 255, juce::roundToInt (v * gain)); };
        return juce::Colour { scaled (colour.getRed()), scaled (colour.getGreen()), scaled (colour.getBlue()), colour.getAlpha() };
    }
    static float widened (float amount) noexcept { return 1.f + .30f * std::max (0.f, amount - 1.f); }

    void drawGrid (juce::Graphics& g)
    {
        const auto& p = *palette;
        const float gb = tuning.gridBrightness;
        const auto line = brightened (p.grid, gb).withMultipliedAlpha (std::min (1.f, gb));
        const auto faint = brightened (p.grid.darker (0.3f), gb).withMultipliedAlpha (std::min (1.f, gb));
        g.setFont (monoFont.withHeight (10.f));
        const std::pair<double, const char*> marks[] { { 100, "100" }, { 200, "" }, { 500, "500" }, { 1000, "1k" },
                                                       { 2000, "2k" }, { 5000, "5k" }, { 10000, "10k" } };
        for (const auto& [hz, text] : marks)
        {
            const float x = plot.getX() + hzToX (hz) * plot.getWidth();
            g.setColour (*text ? line : faint);
            g.drawVerticalLine (juce::roundToInt (x), plot.getY(), plot.getBottom());
            if (*text)
            {
                g.setColour (p.gridLabel.withMultipliedAlpha (std::min (1.f, 0.55f + 0.3f * gb)));
                g.drawText (text, juce::Rectangle<float> (x + 3.f, plot.getBottom() - 13.f, 30.f, 12.f), juce::Justification::centredLeft);
            }
        }
        if (! waterfallView)
            for (const int db : { -12, -24, -36, -48 })
            {
                const float y = plot.getY() + (float) -db / 66.f * plot.getHeight();
                g.setColour (line);
                g.drawHorizontalLine (juce::roundToInt (y), plot.getX(), plot.getRight());
                g.setColour (p.gridLabel.withMultipliedAlpha (std::min (1.f, 0.55f + 0.3f * gb)));
                g.drawText (juce::String (db) + " dB", juce::Rectangle<float> (plot.getRight() - 50.f, y - 13.f, 48.f, 12.f),
                            juce::Justification::centredRight);
            }
    }

    juce::Path tracePath (size_t t) const
    {
        juce::Path path;
        const auto& shown = display[t];
        const float amp = tuning.visualAmplitude;
        const float step = plot.getWidth() / (float) (mappedWidth - 1);
        for (int c = 0; c < mappedWidth; ++c)
        {
            const float y = plot.getBottom() - juce::jmin (1.02f, shown[(size_t) c] * amp) * plot.getHeight();
            const juce::Point<float> pt { plot.getX() + (float) c * step, y };
            if (c == 0) path.startNewSubPath (pt);
            else path.lineTo (pt);
        }
        return path;
    }

    bool traceVisible (size_t t) const
    {
        if (! traceEnabled ((Trace) t)) return false;
        for (int c = 0; c < mappedWidth; ++c)
            if (display[t][(size_t) c] > 0.004f) return true;
        return false;
    }

    const TraceColours& coloursFor (size_t t) const
    {
        return t == output ? palette->output : t == carrier ? palette->carrier : palette->voice;
    }

    void drawSpectrum (juce::Graphics& g)
    {
        // Back to front: carrier, voice, output (primary on top).
        const size_t orderOfTraces[] { carrier, voice, output };
        std::array<juce::Path, 3> paths;
        for (const auto t : orderOfTraces)
            if (traceVisible (t)) paths[t] = tracePath (t);

        const float bright = tuning.visualBrightness;
        const float weight = widened (bright);
        if (tuning.visualBloom > 0.f && ! eco)
            for (const auto t : orderOfTraces)
            {
                if (paths[t].isEmpty()) continue;
                const float share = t == output ? 1.f : 0.6f;
                glows[t].draw (g, getWidth(), getHeight(), tuning.visualRadius, tuning.visualBloom * share,
                               coloursFor (t).bloom, stale, [&] (juce::Graphics& m)
                               {
                                   m.setColour (juce::Colours::white);
                                   m.strokePath (paths[t], juce::PathStrokeType (4.f));
                               });
            }
        for (const auto t : orderOfTraces)
        {
            if (paths[t].isEmpty()) continue;
            const auto& c = coloursFor (t);
            // Near bloom: a faint wide stroke under the sharp core.
            g.setColour (c.bloom.withAlpha (juce::jmin (0.5f, 0.16f * bright)));
            g.strokePath (paths[t], juce::PathStrokeType (3.2f * weight, juce::PathStrokeType::curved));
            g.setColour (brightened (c.core, bright));
            g.strokePath (paths[t], juce::PathStrokeType ((t == output ? 1.35f : 1.1f) * weight, juce::PathStrokeType::curved));
        }

        // Formant markers from the voice LPC envelope.
        g.setFont (monoFont.withHeight (11.f));
        for (size_t i = 0; i < 3; ++i)
        {
            if (formantAlpha[i] <= 0.01f || formants[i] <= 0.f) continue;
            const float x = plot.getX() + hzToX (formants[i]) * plot.getWidth();
            const float top = plot.getY() + 14.f;
            juce::Path dash;
            dash.startNewSubPath (x, top);
            dash.lineTo (x, plot.getBottom());
            juce::Path dashed;
            const float pattern[] { 2.f, 3.f };
            juce::PathStrokeType (1.f).createDashedStroke (dashed, dash, pattern, 2);
            g.setColour (palette->voice.bloom.withAlpha (0.55f * formantAlpha[i]));
            g.fillPath (dashed);
            g.setColour (palette->peak.withAlpha (formantAlpha[i]));
            g.drawText ("F" + juce::String ((int) i + 1), juce::Rectangle<float> (x + 4.f, top - 12.f, 24.f, 12.f),
                        juce::Justification::centredLeft);
        }
    }

    void drawWaterfall (juce::Graphics& g)
    {
        // RMX-style perspective history: newest row at the front (bottom),
        // older rows recede upward, narrower and dimmer. Each enabled trace has
        // its own history in its own colour; rows are drawn oldest first and,
        // within a row, carrier, voice, output, so newer rows always sit in
        // front and the output stays on top of its own row. Carrier and voice
        // keep the newer half of the history and no bloom pass.
        const size_t orderOfTraces[] { carrier, voice, output };
        const int shownRows = eco ? waterfallRows / 2 : waterfallRows;
        const auto rowsFor = [&] (size_t t) { return t == output ? shownRows : shownRows / 2; };
        const float amp = tuning.visualAmplitude;
        std::array<bool, 3> shown {};
        for (const auto t : orderOfTraces)
        {
            if (! traceEnabled ((Trace) t)) continue;
            float peak = 0.f;
            for (int age = 0; age < rowsFor (t); ++age)
                for (const float v : waterfall[t][(size_t) ((waterfallHead - age + waterfallRows) % waterfallRows)]) peak = std::max (peak, v);
            shown[t] = peak > 0.004f;
        }
        const auto rowPoints = [&] (size_t t, int age, std::array<juce::Point<float>, waterfallBands>& out)
        {
            const auto& row = waterfall[t][(size_t) ((waterfallHead - age + waterfallRows) % waterfallRows)];
            const float depth = (float) age / (shownRows - 1);
            const float perspective = 1.f - .36f * depth;
            for (int b = 0; b < waterfallBands; ++b)
            {
                const float band = (float) b / (waterfallBands - 1);
                const float level = row[(size_t) b];
                out[(size_t) b] = { plot.getCentreX() + (band - .5f) * plot.getWidth() * .96f * perspective,
                                    plot.getY() + plot.getHeight() * (.97f - .62f * depth - level * level * .55f * perspective * amp) };
            }
        };
        std::array<juce::Point<float>, waterfallBands> pts;

        const float bright = tuning.visualBrightness;
        const float fadeStep = eco ? 0.83f : 0.91f;
        if (tuning.visualBloom > 0.f && ! eco && shown[output])
            glows[output].draw (g, getWidth(), getHeight(), tuning.visualRadius, tuning.visualBloom, coloursFor (output).bloom, stale,
                                [&] (juce::Graphics& m)
                                {
                                    // The newest rows carry the glow; past ~14 rows it is below 25 %.
                                    for (int age = juce::jmin (shownRows, 14) - 1; age >= 0; --age)
                                    {
                                        rowPoints (output, age, pts);
                                        juce::Path path;
                                        path.preallocateSpace (waterfallBands * 3 + 3);
                                        path.startNewSubPath (pts[0]);
                                        for (size_t b = 1; b < pts.size(); ++b) path.lineTo (pts[b]);
                                        m.setColour (juce::Colours::white.withAlpha (std::pow (0.90f, (float) age)));
                                        m.strokePath (path, juce::PathStrokeType (age < 3 ? 4.f : 2.f));
                                    }
                                });

        const float scale = juce::jlimit (1.f, 4.f, g.getInternalContext().getPhysicalPixelScaleFactor());
        canvas.begin (plot.expanded (0.f, 40.f).withTrimmedBottom (38.f), scale);
        for (int age = shownRows - 1; age >= 0; --age)
            for (const auto t : orderOfTraces)
            {
                if (! shown[t] || age >= rowsFor (t)) continue;
                const auto& c = coloursFor (t);
                const float share = t == output ? 1.f : 0.75f;
                const float fade = 0.85f * std::pow (fadeStep, (float) age);
                const auto colour = brightened (age == 0 ? c.core : c.bloom.interpolatedWith (c.core, juce::jmax (0.f, 0.5f - age * 0.05f)), bright);
                rowPoints (t, age, pts);
                canvas.polyline (pts.data(), waterfallBands, colour.withAlpha (juce::jmin (1.f, (age == 0 ? 1.f : fade * bright) * share)),
                                 age == 0 ? (t == output ? 1.3f : 1.1f) * widened (bright) : 0.9f);
            }
        canvas.end (g);
    }

    void drawBins (juce::Graphics& g)
    {
        const auto& p = *palette;
        const float gap = 4.f, segGap = 2.f;
        const float w = (binArea.getWidth() - 4.f - gap * (bins - 1)) / bins;
        const float h = (binArea.getHeight() - segGap * (binSegments - 1)) / binSegments;
        binGlow.setTuning (ledIntensity, ledRadius, p.ledBloom);
        binGlow.setOpacity (ledOpacity);
        const auto on = segmentColour (p.ledOn, p.ledHot, tuning.ledSegment);
        for (int b = 0; b < bins; ++b)
        {
            const float x = binArea.getX() + 2.f + (float) b * (w + gap);
            const int lit = juce::jlimit (0, binSegments, juce::roundToInt (binLevel[(size_t) b] * binSegments));
            if (lit > 0)
            {
                const juce::Rectangle<float> top { x, binArea.getBottom() - h - (float) (lit - 1) * (h + segGap), w, h };
                binGlow.draw (g, top, lit, { 0.f, h + segGap });
            }
            for (int s = 0; s < binSegments; ++s)
            {
                const juce::Rectangle<float> seg { x, binArea.getBottom() - h - (float) s * (h + segGap), w, h };
                const bool isLit = s < lit;
                const bool peak = isLit && s == lit - 1 && s >= binSegments - 2;
                g.setColour (! isLit ? p.ledOff.withMultipliedBrightness (0.85f) : peak ? p.ledHot : on);
                g.fillRoundedRectangle (seg, 1.f);
            }
        }
    }

    void drawStatus (juce::Graphics& g)
    {
        g.setFont (monoFont.withHeight (10.5f));
        g.setColour (juce::Colour (0xff8a847c));
        g.drawText (juce::CharPointer_UTF8 ("LPC ENVELOPE \xc2\xb7 28 DISPLAY BINS \xc2\xb7 80 Hz\xe2\x80\x93" "12 kHz"),
                    statusArea, juce::Justification::centredLeft);
        juce::String right = engineName;
        if (formantAlpha[0] > 0.5f && formants[0] > 0.f)
        {
            for (size_t i = 0; i < 3; ++i)
                if (formants[i] > 0.f && formantAlpha[i] > 0.5f)
                    right += juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 F")) + juce::String ((int) i + 1)
                           + " " + juce::String (juce::roundToInt (formants[i]));
            right += " Hz";
        }
        else
            right += juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 NO VOICE"));
        g.drawText (right, statusArea, juce::Justification::centredRight);
    }

    //==========================================================================
    AnalysisTap& tap;
    Fft fft;
    static constexpr int ringSize = 16384;
    std::vector<std::array<float, ringSize>> ring = std::vector<std::array<float, ringSize>> (3);
    int writePos = 0, newSamples = 0;
    double sampleRate = 48000.0, lastMs = 0.0;
    std::vector<std::complex<float>> buffer = std::vector<std::complex<float>> (4096);
    std::array<float, 768> lpcFrame {};

    struct ColumnBins { float lo, hi, tilt; };
    std::vector<ColumnBins> columnBins;
    int mappedWidth = -1;
    std::array<std::array<float, 1024>, 3> display {};
    std::array<std::array<std::array<float, waterfallBands>, waterfallRows>, 3> waterfall {};
    int waterfallHead = 0, waterfallTick = 0;
    std::array<float, bins> binLevel {};
    std::array<float, 3> formants {}, formantAlpha {}, energy {};

    std::array<std::unique_ptr<ScopeButton>, 2> viewButtons;
    std::array<std::unique_ptr<ScopeButton>, 3> traceButtons;
    const Palette* palette = nullptr;
    juce::Font legendFont { juce::FontOptions (12.f) }, monoFont { juce::FontOptions (11.f) };
    VisualTuning tuning;
    std::array<VisualBloom, 3> glows;
    LineCanvas canvas;
    LedGlow binGlow;
    float ledIntensity = 1.f, ledRadius = 1.f, ledOpacity = 1.f;
    juce::String engineName { "TALKBOX" };
    juce::Rectangle<float> plot, binArea, statusArea;
    int plotHeight = 170;
    bool waterfallView = false, stale = true, eco = false;
    uint64_t frames = 0;
};
} // namespace lpcvis

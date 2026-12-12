/*
 * Preset / DAW state round trips for the optional voiceMode attribute.
 *
 *   - Alpha 0.4 presets and DAW chunks (no voiceMode) restore every parameter
 *     and select TalkBox, whatever mode was active before.
 *   - New presets written in either mode restore that mode and every parameter.
 *   - Unknown or malformed modes fall back to TalkBox; foreign XML is rejected.
 *   - All fourteen Alpha 0.4 parameter IDs are present, unchanged, in order.
 *   - A host session restore never reports nonParameterStateChanged; user
 *     mode changes and preset loads still do.
 *
 * Alpha 0.7.1 (black + cyan GUI): the editor is 960 x 600 (simple) or 960 x 977
 * (MORE opens the aluminium drawer). The drawer shows every fader of the
 * selected engine at once (TONE, TUNING, ARTICULATION; NuWah: TONE and its
 * envelope), so the TUNING / ARTICULATION tabs and the NuWah note are gone and
 * one RESET ALL replaces the per-section resets on screen. The per-section reset
 * buttons keep their IDs (hidden) so each reset is still tested on its own.
 * Assertions that opened a tab now open the drawer with MORE; what they protect
 * (IDs, attachments, per-engine panels, per-engine reset) is unchanged.
 */

#include "PluginEditor.h"
#include "PluginProcessor.h"
#include <functional>

#include <cstdio>
#include <map>
#include <string>

namespace
{

int failures = 0;

void check (bool ok, const std::string& what, const std::string& detail = {})
{
    std::printf ("%-52s %s%s%s\n", what.c_str(), ok ? "ok" : "FAIL",
                 detail.empty() ? "" : "   ", detail.c_str());
    if (! ok) ++failures;
}

using Mode = LPCVoiceLabProcessor::VoiceMode;
using Values = std::map<std::string, float>;

// A preset exactly as Alpha 0.4 wrote it: APVTS XML plus the preset header,
// no voiceMode attribute. Values sit on each parameter's snapping grid.
const char* kLegacyPreset = R"(<?xml version="1.0" encoding="UTF-8"?>
<PARAMS lpcVoiceLabPresetVersion="1" presetName="Alpha04 Legacy">
  <PARAM id="wet" value="0.3"/>
  <PARAM id="dry" value="0.25"/>
  <PARAM id="quality" value="0.65"/>
  <PARAM id="order" value="1.0"/>
  <PARAM id="unvoiced" value="1.0"/>
  <PARAM id="fricative" value="-6.5"/>
  <PARAM id="lowend" value="0.4"/>
  <PARAM id="micgain" value="3.5"/>
  <PARAM id="cargain" value="-2.0"/>
  <PARAM id="outgain" value="1.5"/>
  <PARAM id="bypass" value="0.0"/>
  <PARAM id="retro" value="1.0"/>
  <PARAM id="grit" value="0.4"/>
  <PARAM id="bandwidth" value="4800.0"/>
</PARAMS>
)";

const Values kLegacyValues {
    { "wet", 0.3f }, { "dry", 0.25f }, { "quality", 0.65f }, { "order", 1.0f },
    { "unvoiced", 1.0f }, { "fricative", -6.5f }, { "lowend", 0.4f },
    { "micgain", 3.5f }, { "cargain", -2.0f }, { "outgain", 1.5f },
    { "bypass", 0.0f }, { "retro", 1.0f }, { "grit", 0.4f }, { "bandwidth", 4800.0f } };

const Values kNewValues {
    { "wet", 0.8f }, { "dry", 0.1f }, { "quality", 0.2f }, { "order", 0.0f },
    { "unvoiced", 0.0f }, { "fricative", 4.0f }, { "lowend", 0.9f },
    { "micgain", -12.0f }, { "cargain", 6.0f }, { "outgain", -3.0f },
    { "bypass", 1.0f }, { "retro", 0.0f }, { "grit", 0.75f }, { "bandwidth", 9000.0f },
    { "tracking", 63.0f },
    { "nuvo_width", 72.0f }, { "nuvo_nasal", -7.5f }, { "nuvo_tilt", 2.5f },
    { "nuvo_shift", -3.0f }, { "nuvo_resonance", 30.0f }, { "nuvo_presence", 4.5f },
    { "nuvo_fricative", -18.0f },
    { "nuvo_response", 40.0f }, { "nuvo_smoothing", 65.0f },
    { "tb_width", 20.0f }, { "tb_nasal", -4.0f }, { "tb_tilt", -1.5f }, { "tb_shift", 2.0f },
    { "tb_resonance", 70.0f }, { "tb_presence", -3.0f }, { "tb_response", 55.0f }, { "tb_smoothing", 30.0f },
    { "nuwah_sensitivity", 6.0f }, { "nuwah_attack", 4.0f }, { "nuwah_release", 300.0f }, { "nuwah_sweep", 70.0f },
    { "nuwah_mouth", 35.0f }, { "nuwah_smoothing", 50.0f }, { "nuwah_resonance", 80.0f }, { "nuwah_size", -2.0f },
    { "nuwah_wet", 75.0f }, { "nuwah_dry", 20.0f }, { "nuwah_manual", 1.0f }, { "nuwah_reverse", 1.0f },
    { "nuwah_natural", 1.0f },
    { "art_tb_rres", 40.0f }, { "art_tb_trill_depth", 150.0f }, { "art_tb_decay", 60.0f }, { "art_tb_src", 2.0f },
    { "art_nv_punch", 120.0f }, { "art_nv_sib", -6.0f }, { "art_nv_colour", 80.0f }, { "art_nv_src", 3.0f },
    { "art_nv_sens", 70.0f } };

const Values kArtNeutral {
    { "art_tb_rres", 0.0f }, { "art_tb_trill_depth", 0.0f }, { "art_tb_decay", 30.0f }, { "art_tb_src", 0.0f },
    { "art_nv_punch", 0.0f }, { "art_nv_sib", 0.0f }, { "art_nv_colour", 50.0f }, { "art_nv_src", 0.0f },
    { "art_nv_sens", 50.0f } };

const Values kTalkBoxNeutral {
    { "tb_width", 50.0f }, { "tb_nasal", 0.0f }, { "tb_tilt", 0.0f }, { "tb_shift", 0.0f },
    { "tb_resonance", 50.0f }, { "tb_presence", 0.0f }, { "tb_response", 100.0f }, { "tb_smoothing", 0.0f } };

const Values kNuVoNeutral {
    { "nuvo_width", 50.0f }, { "nuvo_nasal", 0.0f }, { "nuvo_tilt", 0.0f },
    { "nuvo_shift", 0.0f }, { "nuvo_resonance", 50.0f }, { "nuvo_presence", 0.0f },
    { "nuvo_fricative", 0.0f }, { "nuvo_response", 100.0f }, { "nuvo_smoothing", 0.0f } };

void setValues (LPCVoiceLabProcessor& p, const Values& values)
{
    for (const auto& [id, v] : values)
        if (auto* param = p.apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (v));
}

std::string compareValues (LPCVoiceLabProcessor& p, const Values& expected)
{
    std::string bad;
    for (const auto& [id, v] : expected)
    {
        auto* raw = p.apvts.getRawParameterValue (id);
        if (raw == nullptr) { bad += id + "(missing) "; continue; }
        if (std::abs (raw->load() - v) > 1.0e-4f * std::max (1.0f, std::abs (v)))
            bad += id + "=" + std::to_string (raw->load()) + " ";
    }
    return bad;
}

std::unique_ptr<juce::XmlElement> parse (const char* text)
{
    return juce::parseXML (juce::String (text));
}

//==============================================================================
void parameterIdsUnchanged()
{
    LPCVoiceLabProcessor p;
    const char* ids[] { "wet", "dry", "quality", "order", "unvoiced", "fricative", "lowend",
                        "micgain", "cargain", "outgain", "bypass", "retro", "grit", "bandwidth",
                        "tracking", "nuvo_width", "nuvo_nasal", "nuvo_tilt", "nuvo_shift",
                        "nuvo_resonance", "nuvo_presence", "nuvo_fricative",
                        "nuvo_response", "nuvo_smoothing", "tb_width", "tb_nasal", "tb_tilt",
                        "tb_shift", "tb_resonance", "tb_presence", "tb_response", "tb_smoothing",
                        "nuwah_sensitivity", "nuwah_attack", "nuwah_release", "nuwah_sweep", "nuwah_mouth",
                        "nuwah_smoothing", "nuwah_resonance", "nuwah_size", "nuwah_wet", "nuwah_dry",
                        "nuwah_manual", "nuwah_reverse", "nuwah_natural",
                        "art_tb_rres", "art_tb_trill_depth", "art_tb_trill_sens", "art_tb_punch", "art_tb_body", "art_tb_snap", "art_tb_decay", "art_tb_colour", "art_tb_blend", "art_tb_mid", "art_tb_sib", "art_tb_sens", "art_tb_src", "art_nv_rres", "art_nv_trill_depth", "art_nv_trill_sens", "art_nv_punch", "art_nv_body", "art_nv_snap", "art_nv_decay", "art_nv_colour", "art_nv_blend", "art_nv_mid", "art_nv_sib", "art_nv_sens", "art_nv_src" };
    const auto& params = p.getParameters();
    bool ok = params.size() == (int) std::size (ids);
    std::string detail = std::to_string (params.size()) + " params";
    for (int i = 0; ok && i < params.size(); ++i)
    {
        auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (params[i]);
        ok = withId != nullptr && withId->paramID == ids[i]
            && withId->getVersionHint() == (i < 14 ? 1 : i == 14 ? 2 : i < 22 ? 3 : i < 45 ? 4 : 5);
        if (! ok) detail += ", mismatch at " + std::to_string (i);
    }
    check (ok, "original, 0.5.4, 0.6.0 and 0.6.1 (Articulation) IDs in order", detail);
}

void legacyPresetDefaultsToTalkBox()
{
    LPCVoiceLabProcessor p;
    p.setVoiceMode (Mode::nuVo);  // a NuVo session loading an old preset
    auto xml = parse (kLegacyPreset);
    const bool restored = xml != nullptr && p.restoreStateXml (*xml);
    const auto bad = compareValues (p, kLegacyValues);
    check (restored && p.getVoiceMode() == Mode::talkBox && bad.empty(),
           "legacy preset restores params, selects TalkBox", bad);
}

void legacyDawChunkDefaultsToTalkBox()
{
    // Alpha 0.4 getStateInformation: copyXmlToBinary (apvts XML).
    auto xml = parse (kLegacyPreset);
    xml->removeAttribute ("lpcVoiceLabPresetVersion");
    xml->removeAttribute ("presetName");
    juce::MemoryBlock chunk;
    juce::AudioProcessor::copyXmlToBinary (*xml, chunk);

    LPCVoiceLabProcessor p;
    p.setVoiceMode (Mode::nuVo);
    p.setStateInformation (chunk.getData(), (int) chunk.getSize());
    const auto bad = compareValues (p, kLegacyValues);
    check (p.getVoiceMode() == Mode::talkBox && bad.empty(),
           "legacy DAW chunk restores params, selects TalkBox", bad);
}

void legacyNuVoStateAndHiddenTracking()
{
    LPCVoiceLabProcessor p;
    setValues (p, { { "tracking", 63.0f } });
    auto xml = parse (kLegacyPreset);
    xml->setAttribute ("voiceMode", "NuVo");
    const bool restored = p.restoreStateXml (*xml);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    const bool oldState = compareValues (p, kLegacyValues).empty()
                       && compareValues (p, { { "tracking", 0.0f } }).empty();
    check (restored && oldState && p.getVoiceMode() == Mode::nuVo
        && editor->findChildWithID ("tracking") == nullptr,
        "legacy NuVo selects LPC profile with archived Tracking hidden");
}

void archivedTrackingAutomationIsInert()
{
    constexpr int rate = 48000, block = 256;
    LPCVoiceLabProcessor reference, automated;
    for (auto* processor : { &reference, &automated })
    {
        processor->enableAllBuses();
        processor->setVoiceMode (Mode::nuVo, false);
        processor->prepareToPlay (rate, block);
    }
    auto& tracking = *automated.apvts.getParameter ("tracking");
    juce::AudioBuffer<float> original (4, block), rendered (4, block);
    juce::MidiBuffer midi;
    bool equal = true;
    float peak = 0.0f;
    for (int b = 0; b < 60; ++b)
    {
        tracking.setValueNotifyingHost ((b & 1) ? 1.0f : 0.0f);
        for (int i = 0; i < block; ++i)
        {
            const double t = juce::MathConstants<double>::twoPi * (b * block + i) / rate;
            const float voice = (float) (0.15 * (std::sin (540.0 * t) + std::sin (1580.0 * t)));
            const float carrier = (float) (0.30 * (std::sin (107.0 * t) + 0.4 * std::sin (1284.0 * t)));
            for (int channel = 0; channel < 4; ++channel)
                original.setSample (channel, i, channel < 2 ? voice : carrier);
        }
        rendered.makeCopyOf (original, true);
        reference.processBlock (original, midi);
        automated.processBlock (rendered, midi);
        for (int i = 0; i < block; ++i)
        {
            peak = std::max (peak, std::abs (original.getSample (0, i)));
            equal = equal && original.getSample (0, i) == rendered.getSample (0, i);
        }
    }
    check (equal && peak > 0.001f, "archived Tracking automation is inaudible on active NuVo");
}

void legacyPresetResavesAsTalkBox()
{
    LPCVoiceLabProcessor a;
    a.restoreStateXml (*parse (kLegacyPreset));
    auto saved = a.captureStateXml();

    LPCVoiceLabProcessor b;
    b.setVoiceMode (Mode::nuVo);
    const bool restored = saved != nullptr && b.restoreStateXml (*saved);
    const auto bad = compareValues (b, kLegacyValues);
    check (restored && saved->getStringAttribute ("voiceMode") == "TalkBox"
               && b.getVoiceMode() == Mode::talkBox && bad.empty(),
           "legacy preset -> save -> load round trip", bad);
}

void newPresetRoundTrips (Mode mode, const char* name, const char* attr)
{
    LPCVoiceLabProcessor a;
    setValues (a, kNewValues);
    a.setVoiceMode (mode);
    auto saved = a.captureStateXml();

    // The editor adds the same header to preset files.
    saved->setAttribute ("lpcVoiceLabPresetVersion", 1);
    saved->setAttribute ("presetName", name);
    const auto text = saved->toString();
    auto reparsed = juce::parseXML (text);

    LPCVoiceLabProcessor b;
    b.setVoiceMode (mode == Mode::nuVo ? Mode::talkBox : Mode::nuVo);  // start opposite
    const bool restored = reparsed != nullptr && b.restoreStateXml (*reparsed);
    const auto bad = compareValues (b, kNewValues);
    check (restored && saved->getStringAttribute ("voiceMode") == attr
               && b.getVoiceMode() == mode && bad.empty(),
           std::string ("new ") + name + " preset round trip (file XML)", bad);
}

void newDawStateRoundTrips (Mode mode, const char* name)
{
    LPCVoiceLabProcessor a;
    setValues (a, kNewValues);
    a.setVoiceMode (mode);
    juce::MemoryBlock chunk;
    a.getStateInformation (chunk);

    LPCVoiceLabProcessor b;
    b.setVoiceMode (mode == Mode::nuVo ? Mode::talkBox : Mode::nuVo);
    b.setStateInformation (chunk.getData(), (int) chunk.getSize());
    const auto bad = compareValues (b, kNewValues);
    check (b.getVoiceMode() == mode && bad.empty(),
           std::string ("new ") + name + " DAW state round trip (binary)", bad);
}

void unknownModesFallBackToTalkBox()
{
    bool ok = true;
    std::string detail;
    for (const char* value : { "Future", "nuvo", "NUVO", "", "1" })
    {
        auto xml = parse (kLegacyPreset);
        xml->setAttribute ("voiceMode", value);
        LPCVoiceLabProcessor p;
        p.setVoiceMode (Mode::nuVo);
        const bool restored = p.restoreStateXml (*xml);
        if (! restored || p.getVoiceMode() != Mode::talkBox)
        {
            ok = false;
            detail += std::string ("'") + value + "' ";
        }
    }
    check (ok, "unknown / malformed voiceMode selects TalkBox", detail);
}

void foreignXmlIsRejected()
{
    LPCVoiceLabProcessor p;
    setValues (p, kNewValues);
    p.setVoiceMode (Mode::nuVo);
    auto xml = parse (R"(<SOMETHING_ELSE voiceMode="TalkBox"><PARAM id="wet" value="0.0"/></SOMETHING_ELSE>)");
    const bool restored = p.restoreStateXml (*xml);
    const auto bad = compareValues (p, kNewValues);
    check (! restored && p.getVoiceMode() == Mode::nuVo && bad.empty(),
           "foreign XML is rejected, state untouched", bad);
}

void voiceModeStaysOutOfParameterTree()
{
    LPCVoiceLabProcessor a;
    a.setVoiceMode (Mode::nuVo);
    auto saved = a.captureStateXml();
    LPCVoiceLabProcessor b;
    b.restoreStateXml (*saved);
    const bool inTree = b.apvts.state.hasProperty ("voiceMode");
    // Changing the mode afterwards must win over anything the tree remembers.
    b.setVoiceMode (Mode::talkBox);
    auto resaved = b.captureStateXml();
    check (! inTree && resaved->getStringAttribute ("voiceMode") == "TalkBox",
           "voiceMode is metadata, not a parameter-tree value");
}

void factoryPresetsSelectTalkBox()
{
    bool ok = true;
    for (int i = 0; i < 3; ++i)
    {
        LPCVoiceLabProcessor p;
        p.setVoiceMode (Mode::nuVo);
        p.applyFactoryPreset (i);
        ok = ok && p.getVoiceMode() == Mode::talkBox;
    }
    check (ok, "factory presets select TalkBox");
}

//==============================================================================
// Host notification: counts audioProcessorChanged calls flagged
// nonParameterStateChanged (what JUCE's VST3 wrapper turns into setDirty).
struct DirtyCounter final : juce::AudioProcessorListener
{
    int count = 0;
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
    {
        if (details.nonParameterStateChanged) ++count;
    }
};

juce::MemoryBlock chunkFor (Mode mode)
{
    LPCVoiceLabProcessor source;
    setValues (source, kNewValues);
    source.setVoiceMode (mode);
    juce::MemoryBlock chunk;
    source.getStateInformation (chunk);
    return chunk;
}

void hostRestoreDoesNotNotify()
{
    std::string detail;
    bool ok = true;
    // A NuVo session opened into a fresh (TalkBox) instance, and a legacy
    // Alpha 0.4 chunk opened into a NuVo instance: both change the mode.
    {
        LPCVoiceLabProcessor p;
        DirtyCounter dirty;
        p.addListener (&dirty);
        const auto chunk = chunkFor (Mode::nuVo);
        p.setStateInformation (chunk.getData(), (int) chunk.getSize());
        ok = ok && p.getVoiceMode() == Mode::nuVo && dirty.count == 0;
        detail += "nuvo chunk: " + std::to_string (dirty.count);
        p.removeListener (&dirty);
    }
    {
        auto xml = parse (kLegacyPreset);
        juce::MemoryBlock chunk;
        juce::AudioProcessor::copyXmlToBinary (*xml, chunk);
        LPCVoiceLabProcessor p;
        p.setVoiceMode (Mode::nuVo);
        DirtyCounter dirty;
        p.addListener (&dirty);
        p.setStateInformation (chunk.getData(), (int) chunk.getSize());
        ok = ok && p.getVoiceMode() == Mode::talkBox && dirty.count == 0;
        detail += ", legacy chunk: " + std::to_string (dirty.count);
        p.removeListener (&dirty);
    }
    check (ok, "host session restore sends no dirty notification", detail + " (want 0)");
}

void userChangesStillNotify()
{
    LPCVoiceLabProcessor p;
    DirtyCounter dirty;
    p.addListener (&dirty);

    p.setVoiceMode (Mode::nuVo);                    // engine selection changes
    const int afterSelection = dirty.count;
    p.setVoiceMode (Mode::nuVo);                    // same mode, no change
    const int afterSame = dirty.count;

    auto legacy = parse (kLegacyPreset);            // user loads an Alpha 0.4 preset
    p.restoreStateXml (*legacy);
    const int afterPreset = dirty.count;

    p.setVoiceMode (Mode::nuVo);
    const int beforeFactory = dirty.count;
    p.applyFactoryPreset (0);                       // factory preset selects TalkBox
    const int afterFactory = dirty.count;
    p.removeListener (&dirty);

    const bool ok = afterSelection == 1 && afterSame == 1 && afterPreset == 2
                 && afterFactory == beforeFactory + 1 && p.getVoiceMode() == Mode::talkBox;
    char buf[128];
    std::snprintf (buf, sizeof buf, "selection %d, same %d, preset %d, factory +%d",
                   afterSelection, afterSame, afterPreset, afterFactory - beforeFactory);
    check (ok, "user mode changes and presets still notify", buf);
}

void editorFollowsModeChanges()
{
    LPCVoiceLabProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    juce::TextButton* talkBox = nullptr;
    juce::TextButton* nuVo = nullptr;
    for (auto* child : editor->getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (child))
        {
            if (button->getButtonText() == "TALKBOX") talkBox = button;
            if (button->getButtonText() == "NUVO") nuVo = button;
        }
    if (talkBox == nullptr || nuVo == nullptr)
    {
        check (false, "editor mode display follows every change", "engine buttons missing");
        return;
    }

    // Deliver the async change message the way the message loop would.
    const auto shows = [&] (Mode mode)
    {
        p.voiceModeChanged.dispatchPendingMessages();
        return talkBox->getToggleState() == (mode == Mode::talkBox)
            && nuVo->getToggleState() == (mode == Mode::nuVo);
    };

    const auto chunk = chunkFor (Mode::nuVo);
    p.setStateInformation (chunk.getData(), (int) chunk.getSize());    // DAW restore, editor open
    const bool afterRestore = shows (Mode::nuVo);
    p.restoreStateXml (*parse (kLegacyPreset));                       // preset load
    const bool afterPreset = shows (Mode::talkBox);
    p.setVoiceMode (Mode::nuVo);                                       // change from elsewhere
    const bool afterExternal = shows (Mode::nuVo);

    DirtyCounter dirty;
    p.addListener (&dirty);
    talkBox->onClick();
    const bool afterTalkBox = shows (Mode::talkBox) && p.getVoiceMode() == Mode::talkBox;
    nuVo->onClick();
    const bool afterNuVo = shows (Mode::nuVo) && p.getVoiceMode() == Mode::nuVo;
    p.removeListener (&dirty);

    check (afterRestore && afterPreset && afterExternal && afterTalkBox && afterNuVo
           && dirty.count == 2, "editor mode display follows every change");
}

void editorControlsFollowState()
{
    LPCVoiceLabProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    for (const auto& entry : kLegacyValues)
    {
        const auto& id = entry.first;
        const auto value = entry.second;
        auto* parameter = p.apvts.getParameter (id.c_str());
        auto* control = editor->findChildWithID (id.c_str());
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));

        if (auto* slider = dynamic_cast<juce::Slider*> (control))
        {
            const auto text = slider->getTextFromValue (slider->getValue());
            const auto next = slider->getMaximum() - 0.05 * (slider->getMaximum() - slider->getMinimum());
            const auto followsHost = std::abs (slider->getValue() - value) < 0.001;
            const auto editMatches = std::abs (slider->getValueFromText (text) - value)
                                   < (id == "quality" ? 0.01 : 0.001);
            slider->setValue (next, juce::sendNotificationSync);
            const auto sendsHost = std::abs (parameter->convertFrom0to1 (parameter->getValue())
                                            - slider->getValue()) < 0.001;
            check (followsHost && editMatches && sendsHost, "fader automation / readout: " + id);
        }
        else if (auto* box = dynamic_cast<juce::ComboBox*> (control))
        {
            check (box->getSelectedId() == (int) value + 1, "choice automation: " + id);
        }
        else if (auto* button = dynamic_cast<juce::ToggleButton*> (control))
        {
            check (button->getToggleState() == (value != 0.0f), "toggle automation: " + id);
        }
        else
        {
            check (false, "missing editor control: " + id);
        }
    }
}

void renderBlocks (LPCVoiceLabProcessor&, int, std::vector<float>&, const std::function<void (int)>&);

// Synthetic test material: a gliding vowel (voice) and a sawtooth chord
// (carrier), run through the real processor so the visualiser shows real
// output.
struct Material
{
    double phase = 0.0, carrierPhase[3] {}, t = 0.0;
    std::array<double, 6> state {};
    void fill (juce::AudioBuffer<float>& buffer, double rate)
    {
        const int n = buffer.getNumSamples();
        for (int i = 0; i < n; ++i)
        {
            t += 1.0 / rate;
            const double glide = 0.5 + 0.5 * std::sin (t * 1.7);
            const double f[3] { 730 - 430 * glide, 1090 + 1200 * glide, 2440 + 560 * glide };
            phase += 118.0 / rate; if (phase >= 1.0) phase -= 1.0;
            double x = phase < 0.08 ? 1.0 - phase / 0.08 : 0.0;   // glottal pulse
            double voice = 0.0;
            for (int k = 0; k < 3; ++k)   // three formant resonators
            {
                const double r = 0.985, w = juce::MathConstants<double>::twoPi * f[k] / rate;
                const double y = (1 - r) * x + 2 * r * std::cos (w) * state[(size_t) (2 * k)] - r * r * state[(size_t) (2 * k + 1)];
                state[(size_t) (2 * k + 1)] = state[(size_t) (2 * k)];
                state[(size_t) (2 * k)] = y;
                voice += y * (k == 0 ? 1.0 : k == 1 ? 0.7 : 0.45);
            }
            double carrier = 0.0;
            const double notes[3] { 110.0, 164.8, 220.0 };
            for (int k = 0; k < 3; ++k)
            {
                carrierPhase[k] += notes[k] / rate; if (carrierPhase[k] >= 1.0) carrierPhase[k] -= 1.0;
                carrier += 0.12 * (2.0 * carrierPhase[k] - 1.0);
            }
            const float v = (float) (voice * 2.2), c = (float) carrier;
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample (ch, i, ch < 2 ? v : c);
        }
    }
};

void runAudio (LPCVoiceLabProcessor& p, Material& material, int samples, int block = 256)
{
    juce::AudioBuffer<float> buffer (4, block);
    juce::MidiBuffer midi;
    for (int done = 0; done < samples; done += block)
    {
        material.fill (buffer, 48000.0);
        p.processBlock (buffer, midi);
    }
}

LPCVoiceLabEditor& asEditor (juce::AudioProcessorEditor& e) { return dynamic_cast<LPCVoiceLabEditor&> (e); }

// Alpha 0.7.2: ECO and GLARE are local display preferences (not parameters,
// not automation); the waterfall keeps a history per trace.
void ecoGlareAndWaterfallTraces()
{
    lpcvis::VisualSettings defaults;
    lpcvis::VisualSettings changed;
    changed.eco = true;
    changed.glare = false;
    lpcvis::VisualSettings restored;
    const bool parsed = lpcvis::preferences::fromText (lpcvis::preferences::toText (changed), restored);
    check (! defaults.eco && defaults.glare && parsed && restored.eco && ! restored.glare,
           "ECO defaults off, GLARE on; both persist in the visual preferences");

    LPCVoiceLabProcessor p;
    p.enableAllBuses();
    p.prepareToPlay (48000, 256);
    check (p.apvts.getParameter ("eco") == nullptr && p.apvts.getParameter ("glare") == nullptr,
           "ECO / GLARE are not plug-in parameters");
    std::unique_ptr<juce::AudioProcessorEditor> base (p.createEditor());
    auto& editor = asEditor (*base);
    auto& scope = editor.visualiser();
    auto* eco = dynamic_cast<juce::Button*> (editor.findChildWithID ("eco"));
    auto* glare = dynamic_cast<juce::Button*> (editor.findChildWithID ("glare"));
    bool ok = eco != nullptr && glare != nullptr && eco->isVisible() && glare->isVisible()
           && ! scope.isEco() && scope.frameRate() == 30 && glare->getToggleState();
    if (ok)
    {
        glare->onClick();
        ok = ! editor.visualSettings().glare && ! glare->getToggleState() && ! editor.visualSettings().eco;
        glare->onClick();
        eco->onClick();
        ok = ok && editor.visualSettings().eco && scope.isEco() && scope.frameRate() == 20 && ! glare->isEnabled()
                && editor.visualSettings().glare;   // GLARE choice kept, just not drawn in ECO
        eco->onClick();
        ok = ok && ! scope.isEco() && scope.frameRate() == 30 && glare->isEnabled();
    }
    check (ok, "ECO / GLARE header switches drive the editor and visualiser");

    if (auto* b = dynamic_cast<juce::Button*> (scope.findChildWithID ("view_waterfall"))) b->onClick();
    scope.setAnalysisActiveForTest (true);
    Material material;
    double now = 1000.0;
    for (int frame = 0; frame < 20; ++frame)
    {
        runAudio (p, material, 1600);
        scope.advance (now += 33.3);
    }
    using T = lpcvis::VoiceScope::Trace;
    check (scope.isWaterfall() && scope.waterfallPeak (T::output) > 0.01f && scope.waterfallPeak (T::carrier) > 0.01f
               && scope.waterfallPeak (T::voice) > 0.01f,
           "waterfall keeps an output, carrier and voice history");
}

void captureEditor (const juce::File& directory)
{
    check (directory.createDirectory().wasOk(), "create screenshot directory");
    struct Shot { const char* file; Mode mode; bool expanded; bool waterfall; int palette; bool glare = true; bool eco = false; };
    const Shot shots[] {
        { "LPC-072-Simple-TalkBox.png",       Mode::talkBox, false, false, 0 },
        { "LPC-072-Simple-Waterfall-3.png",   Mode::talkBox, false, true,  0 },
        { "LPC-072-Simple-NoGlare.png",       Mode::talkBox, false, false, 0, false },
        { "LPC-072-Simple-ECO.png",           Mode::talkBox, false, true,  0, true, true },
        { "LPC-072-Simple-NuWah.png",         Mode::nuWah,   false, false, 0 },
        { "LPC-072-Expanded-TalkBox.png",     Mode::talkBox, true,  false, 0 },
        { "LPC-072-Expanded-NuVo-Waterfall.png", Mode::nuVo, true,  true,  0 },
        { "LPC-072-Expanded-NuWah-ECO.png",   Mode::nuWah,   true,  false, 0, true, true },
        { "LPC-072-Compare-Black-Green.png",  Mode::talkBox, true,  false, 1 } };
    for (const auto& shot : shots)
    {
        LPCVoiceLabProcessor p;
        p.enableAllBuses();
        p.prepareToPlay (48000, 256);
        p.meterVoice.store (0.30f);
        std::unique_ptr<juce::AudioProcessorEditor> base (p.createEditor());
        auto& editor = asEditor (*base);
        p.setVoiceMode (shot.mode, false);
        p.voiceModeChanged.dispatchPendingMessages();
        auto settings = editor.visualSettings();
        settings.palette = shot.palette;
        settings.glare = shot.glare;
        settings.eco = shot.eco;
        editor.setVisualSettings (settings);
        if (shot.expanded)
            if (auto* more = dynamic_cast<juce::Button*> (editor.findChildWithID ("more"))) more->onClick();
        if (shot.waterfall)
            if (auto* b = dynamic_cast<juce::Button*> (editor.visualiser().findChildWithID ("view_waterfall"))) b->onClick();
        auto& scope = editor.visualiser();
        scope.setAnalysisActiveForTest (true);
        Material material;
        double now = 1000.0;
        for (int frame = 0; frame < 75; ++frame)
        {
            runAudio (p, material, 1600);
            scope.advance (now += 33.3);
        }
        p.meterVoice.store (0.42f);
        p.meterCarrier.store (0.55f);
        p.meterOutput.store (0.31f);
        const auto image = editor.createComponentSnapshot (editor.getLocalBounds(), true, 2.0f);
        const auto file = directory.getChildFile (shot.file);
        juce::TemporaryFile temp (file);
        bool written;
        {
            juce::FileOutputStream output (temp.getFile());
            written = output.openedOk() && juce::PNGImageFormat().writeImageToStream (image, output);
        }
        check (written && temp.overwriteTargetFileWithTemporary(), shot.file);
    }
}

// GUI frame time with bloom on / off and audio callback cost with the
// visualiser feed on / off. Software renderer, 1x and 2x (Retina) scale.
void frameBenchmark()
{
    LPCVoiceLabProcessor p;
    p.enableAllBuses();
    p.prepareToPlay (48000, 256);
    std::unique_ptr<juce::AudioProcessorEditor> base (p.createEditor());
    auto& editor = asEditor (*base);
    auto& scope = editor.visualiser();
    scope.setAnalysisActiveForTest (true);
    Material material;
    // NORMAL = factory look; NO GLARE = the same without the glass glare;
    // ECO = economy mode (no glare or bloom, static glow, 20 Hz);
    // NO BLOOM = every glow slider at zero (the 0.7.0 "bloom off" row).
    enum class Look { normal, noGlare, eco, noBloom };
    const auto run = [&] (bool expanded, Look look, float scale, bool scopeOnly, bool waterfall)
    {
        if (editor.isExpanded() != expanded)
            if (auto* more = dynamic_cast<juce::Button*> (editor.findChildWithID ("more"))) more->onClick();
        if (scope.isWaterfall() != waterfall)
            if (auto* b = dynamic_cast<juce::Button*> (scope.findChildWithID (waterfall ? "view_waterfall" : "view_spectrum"))) b->onClick();
        auto s = lpcvis::VisualSettings {};
        s.glare = look == Look::normal;
        s.eco = look == Look::eco;
        if (look == Look::noBloom)
        {
            s.values.visualBloom = s.values.ledBloom = s.values.vuBloom = 0.f;
            for (auto& r : s.reactive.ranges) r.enabled = false;
            s.reactive.ranges[0].enabled = s.reactive.ranges[1].enabled = true;   // motion only
        }
        editor.setVisualSettings (s);
        const int fps = scope.frameRate();
        juce::Component& target = scopeOnly ? static_cast<juce::Component&> (scope) : editor;
        juce::Image image (juce::Image::ARGB, juce::roundToInt ((float) target.getWidth() * scale),
                           juce::roundToInt ((float) target.getHeight() * scale), true);
        std::vector<double> times;
        double now = 5000.0;
        for (int frame = 0; frame < 150; ++frame)
        {
            runAudio (p, material, 1600);
            const double start = juce::Time::getMillisecondCounterHiRes();
            scope.advance (now += 33.3);
            {
                juce::Graphics g (image);
                g.addTransform (juce::AffineTransform::scale (scale));
                // Per frame the host repaints the visualiser; full = whole editor.
                if (scopeOnly) scope.paintEntireComponent (g, true);
                else editor.paintEntireComponent (g, true);
            }
            if (frame >= 30) times.push_back (juce::Time::getMillisecondCounterHiRes() - start);
        }
        std::sort (times.begin(), times.end());
        double mean = 0.0;
        for (const double t : times) mean += t;
        mean /= (double) times.size();
        const char* names[] { "NORMAL", "NO GLARE", "ECO", "NO BLOOM" };
        std::printf ("  %-6s %-6s %-9s %-8s %.0fx : mean %6.2f ms   p95 %6.2f ms   %2d fps = %5.0f ms/s\n",
                     scopeOnly ? "scope" : "editor", expanded ? "expand" : "simple", waterfall ? "waterfall" : "spectrum",
                     names[(int) look], scale, mean, times[(size_t) (times.size() * 0.95)], fps, mean * fps);
        return std::make_pair (mean, look == Look::eco ? mean * fps : 0.0);
    };
    std::printf ("\nGUI frame time (analysis + full-window paint, software renderer, all three traces on):\n");
    double worst = 0.0;
    std::map<std::string, double> load;
    for (const float scale : { 1.f, 2.f })
        for (const bool waterfall : { false, true })
            for (const auto look : { Look::normal, Look::noGlare, Look::eco, Look::noBloom })
                for (const bool expanded : { false, true })
                {
                    // Per frame the host repaints the visualiser (plus the glare
                    // over it): that is what has to fit the frame budget. The
                    // full-editor rows are the cost of a complete window redraw.
                    if (! expanded)
                        worst = std::max (worst, run (false, look, scale, true, waterfall).first);
                    const auto [mean, ecoLoad] = run (expanded, look, scale, false, waterfall);
                    const auto key = std::to_string ((int) scale) + (waterfall ? "w" : "s") + (expanded ? "e" : "m");
                    if (look == Look::normal) load[key] = mean * 30.0;
                    if (look == Look::eco) check (ecoLoad < load[key], ("ECO costs less per second than NORMAL " + key).c_str());
                }

    std::printf ("\nAudio callback, 64-sample blocks, 48 kHz (visualiser feed off / on):\n");
    for (const bool feed : { false, true })
    {
        LPCVoiceLabProcessor q;
        q.enableAllBuses();
        q.prepareToPlay (48000, 64);
        q.analysisTap.active.store (feed);
        juce::AudioBuffer<float> buffer (4, 64);
        juce::MidiBuffer midi;
        Material m;
        double total = 0.0, worstBlock = 0.0;
        constexpr int blocks = 20000;
        for (int b = 0; b < blocks; ++b)
        {
            m.fill (buffer, 48000.0);
            const double start = juce::Time::getMillisecondCounterHiRes();
            q.processBlock (buffer, midi);
            const double took = juce::Time::getMillisecondCounterHiRes() - start;
            total += took;
            worstBlock = std::max (worstBlock, took);
            if (feed && (b & 63) == 0) q.analysisTap.discard();   // an editor draining it
        }
        std::printf ("  feed %-3s : mean %6.2f us / block   (budget 1333 us)\n", feed ? "on" : "off",
                     1000.0 * total / blocks);
    }
    check (worst < 33.0, "visualiser frame fits a 30 Hz frame budget", "worst mean " + juce::String (worst, 2).toStdString() + " ms");
}

// Alpha 0.7.0: the visualiser feed never changes the audio, the VISUAL LAB is
// hidden until the wordmark is clicked ten times, and a reactive frame keeps
// every target between its limits.
void visualEngineChecks()
{
    const auto render = [] (bool feed)
    {
        LPCVoiceLabProcessor p;
        p.enableAllBuses();
        p.prepareToPlay (48000, 256);
        p.analysisTap.active.store (feed);
        std::vector<float> out;
        renderBlocks (p, 80, out, [&] (int) { if (feed) p.analysisTap.discard(); });
        return out;
    };
    check (render (false) == render (true), "visualiser feed leaves the audio bit-identical");

    LPCVoiceLabProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> base (p.createEditor());
    auto& editor = asEditor (*base);
    auto* logo = dynamic_cast<lpcvis::HiddenUnlock*> (editor.findChildWithID ("logo"));
    auto* lab = editor.findChildWithID ("visual_lab");
    bool ok = logo != nullptr && lab != nullptr && ! lab->isVisible();
    if (ok)
    {
        for (int i = 0; i < 9; ++i) logo->registerClick (1000 + i * 100);
        const bool notYet = ! lab->isVisible();
        logo->registerClick (1950);
        ok = notYet && lab->isVisible();
    }
    check (ok, "VISUAL LAB hidden; opens on 10 wordmark clicks in 5 s");

    lpcvis::VisualSettings s;
    bool bounded = true;
    for (const float energy : { 0.f, 0.3f, 1.f })
    {
        const auto live = lpcvis::effectiveTuning (s.values, s.reactive, energy);
        for (size_t i = 0; i < lpcvis::reactiveTargets.size(); ++i)
        {
            const float v = live.*lpcvis::tuningControls()[lpcvis::reactiveTargets[i].control].value;
            bounded = bounded && v >= s.reactive.ranges[i].low - 0.006f && v <= s.reactive.ranges[i].high + 0.006f;
        }
    }
    lpcvis::VisualSettings round;
    const bool saved = lpcvis::preferences::fromText (lpcvis::preferences::toText (s), round)
                    && round.reactive.attackMs == 80.f && round.reactive.releaseMs == 500.f
                    && round.reactive.strength == 1.45f && round.values.gridBrightness == 1.55f;
    check (bounded && saved, "reactive targets stay in range; VIS-05 defaults round-trip");
}

// Alpha 0.5.4 NuVo tuning: legacy state is neutral, automation reaches NuVo
// only, the editor shows the controls in NuVo mode, Reset restores defaults.
void renderBlocks (LPCVoiceLabProcessor& p, int blocks, std::vector<float>& out,
                   const std::function<void (int)>& perBlock)
{
    constexpr int rate = 48000, block = 256;
    juce::AudioBuffer<float> buffer (4, block);
    juce::MidiBuffer midi;
    for (int b = 0; b < blocks; ++b)
    {
        if (perBlock) perBlock (b);
        for (int i = 0; i < block; ++i)
        {
            const double t = juce::MathConstants<double>::twoPi * (b * block + i) / rate;
            const float voice = (float) (0.15 * (std::sin (540.0 * t) + std::sin (1580.0 * t) + 0.5 * std::sin (2600.0 * t)));
            const float carrier = (float) (0.30 * (std::sin (107.0 * t) + 0.4 * std::sin (1284.0 * t)));
            for (int channel = 0; channel < 4; ++channel)
                buffer.setSample (channel, i, channel < 2 ? voice : carrier);
        }
        p.processBlock (buffer, midi);
        for (int i = 0; i < block; ++i) out.push_back (buffer.getSample (0, i));
    }
}

void nuVoTuningStateAndAutomation()
{
    {
        LPCVoiceLabProcessor p;
        setValues (p, kNewValues);
        auto xml = parse (kLegacyPreset);
        xml->setAttribute ("voiceMode", "NuVo");
        const bool restored = p.restoreStateXml (*xml);
        const auto bad = compareValues (p, kNuVoNeutral) + compareValues (p, kTalkBoxNeutral);
        check (restored && bad.empty(), "pre-0.6.0 state restores neutral tuning, both engines", bad);
    }

    const auto render = [] (Mode mode, bool automate)
    {
        LPCVoiceLabProcessor p;
        p.enableAllBuses();
        p.setVoiceMode (mode, false);
        p.prepareToPlay (48000, 256);
        std::vector<float> out;
        auto& shift = *p.apvts.getParameter ("nuvo_shift");
        auto& presence = *p.apvts.getParameter ("nuvo_presence");
        renderBlocks (p, 120, out, [&] (int b)
        {
            if (automate && b == 40)
            {
                shift.setValueNotifyingHost (shift.convertTo0to1 (5.0f));
                presence.setValueNotifyingHost (presence.convertTo0to1 (9.0f));
            }
        });
        return out;
    };
    const auto tbPlain = render (Mode::talkBox, false), tbAuto = render (Mode::talkBox, true);
    const auto nvPlain = render (Mode::nuVo, false), nvAuto = render (Mode::nuVo, true);
    double nvDiff = 0.0; bool tbEqual = tbPlain == tbAuto, finite = true;
    for (size_t i = 0; i < nvPlain.size(); ++i)
    {
        nvDiff = std::max (nvDiff, (double) std::abs (nvPlain[i] - nvAuto[i]));
        finite = finite && std::isfinite (nvAuto[i]);
    }
    const bool beforeEqual = std::equal (nvPlain.begin(), nvPlain.begin() + 40 * 256, nvAuto.begin());
    check (tbEqual && beforeEqual && nvDiff > 0.01 && finite,
           "NuVo tuning automation reaches NuVo only",
           "nuvo max diff " + std::to_string (nvDiff));

    LPCVoiceLabProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* width = dynamic_cast<juce::Slider*> (editor->findChildWithID ("nuvo_width"));
    auto* tbWidth = dynamic_cast<juce::Slider*> (editor->findChildWithID ("tb_width"));
    auto* reset = dynamic_cast<juce::Button*> (editor->findChildWithID ("tuning_reset"));
    auto* resetAll = editor->findChildWithID ("reset_all");
    auto* more = dynamic_cast<juce::Button*> (editor->findChildWithID ("more"));
    if (width == nullptr || tbWidth == nullptr || reset == nullptr || resetAll == nullptr || more == nullptr)
    {
        check (false, "Advanced Tuning editor controls present");
        return;
    }
    p.setVoiceMode (Mode::nuVo, false);
    p.voiceModeChanged.dispatchPendingMessages();
    const bool closedByDefault = ! width->isVisible() && ! tbWidth->isVisible()
                              && editor->getHeight() == LPCVoiceLabEditor::kSimpleHeight;
    more->onClick();   // MORE: the drawer shows the selected engine's faders
    const bool nuVoPanel = width->isVisible() && ! tbWidth->isVisible() && resetAll->isVisible()
                        && editor->getHeight() == LPCVoiceLabEditor::kExpandedHeight;
    p.setVoiceMode (Mode::talkBox, false);
    p.voiceModeChanged.dispatchPendingMessages();
    const bool talkBoxPanel = ! width->isVisible() && tbWidth->isVisible();
    more->onClick();   // LESS
    const bool closedAgain = ! tbWidth->isVisible() && editor->getHeight() == LPCVoiceLabEditor::kSimpleHeight;
    check (closedByDefault && nuVoPanel && talkBoxPanel && closedAgain,
           "drawer shows the selected engine's tuning, hidden by default");
    p.setVoiceMode (Mode::nuVo, false);
    p.voiceModeChanged.dispatchPendingMessages();

    bool follow = true, doubleClick = true;
    std::vector<LPCVoiceLabProcessor::NuVoTuningSpec> specs (LPCVoiceLabProcessor::nuVoTuning.begin(),
                                                             LPCVoiceLabProcessor::nuVoTuning.end());
    specs.insert (specs.end(), LPCVoiceLabProcessor::advancedTuning.begin(), LPCVoiceLabProcessor::advancedTuning.end());
    for (const auto& spec : specs)
    {
        auto* slider = dynamic_cast<juce::Slider*> (editor->findChildWithID (spec.id));
        auto* parameter = p.apvts.getParameter (spec.id);
        const float target = spec.min + 0.8f * (spec.max - spec.min);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (target));
        follow = follow && slider != nullptr && std::abs (slider->getValue() - target) < 0.051;
        doubleClick = doubleClick && slider != nullptr && slider->isDoubleClickReturnEnabled()
                   && std::abs (slider->getDoubleClickReturnValue() - spec.def) < 1.0e-4;
    }
    check (follow, "all 17 tuning faders follow host automation");
    check (doubleClick, "all 17 tuning faders double-click to default");
    if (reset->onClick) reset->onClick();  // NuVo selected: resets NuVo only
    const auto badNuVo = compareValues (p, kNuVoNeutral);
    const bool talkBoxKept = ! compareValues (p, kTalkBoxNeutral).empty();
    p.setVoiceMode (Mode::talkBox, false);
    if (reset->onClick) reset->onClick();
    const auto badTalkBox = compareValues (p, kTalkBoxNeutral);
    check (badNuVo.empty() && talkBoxKept && badTalkBox.empty(),
           "Reset Tuning restores only the selected engine", badNuVo + badTalkBox);
}

// Alpha 0.6.0 NuWah: mode persistence, no sidechain needed, automation reaches
// NuWah only, the editor swaps to NuWah controls.
void nuWahStateAndAudio()
{
    {
        LPCVoiceLabProcessor a;
        setValues (a, kNewValues);
        a.setVoiceMode (Mode::nuWah);
        auto saved = a.captureStateXml();
        juce::MemoryBlock chunk;
        a.getStateInformation (chunk);
        LPCVoiceLabProcessor b, c;
        const bool fileOk = saved != nullptr && saved->getStringAttribute ("voiceMode") == "NuWah"
                         && b.restoreStateXml (*saved) && b.getVoiceMode() == Mode::nuWah;
        c.setStateInformation (chunk.getData(), (int) chunk.getSize());
        const auto bad = compareValues (b, kNewValues) + compareValues (c, kNewValues);
        check (fileOk && c.getVoiceMode() == Mode::nuWah && bad.empty(), "NuWah preset and DAW state round trip", bad);
    }
    {
        LPCVoiceLabProcessor p;
        setValues (p, { { "nuwah_mouth", 80.0f }, { "nuwah_manual", 1.0f } });
        const bool restored = p.restoreStateXml (*parse (kLegacyPreset));
        const auto bad = compareValues (p, { { "nuwah_mouth", 0.0f }, { "nuwah_manual", 0.0f }, { "nuwah_wet", 100.0f } });
        check (restored && bad.empty() && p.getVoiceMode() == Mode::talkBox,
               "pre-0.6.0 state restores NuWah defaults", bad);
    }

    // Main input only (sidechain disabled): NuWah plays, TalkBox stays silent.
    const auto renderNoSidechain = [] (Mode mode, bool automateMouth)
    {
        LPCVoiceLabProcessor p;
        auto layout = p.getBusesLayout();
        layout.inputBuses.getReference (1) = juce::AudioChannelSet::disabled();
        p.setBusesLayout (layout);
        p.setVoiceMode (mode, false);
        p.prepareToPlay (48000, 256);
        auto& manual = *p.apvts.getParameter ("nuwah_manual");
        manual.setValueNotifyingHost (1.0f);
        auto& mouth = *p.apvts.getParameter ("nuwah_mouth");
        juce::AudioBuffer<float> buffer (2, 256);
        juce::MidiBuffer midi;
        std::vector<float> out;
        double phase = 0;
        for (int b = 0; b < 120; ++b)
        {
            if (automateMouth) mouth.setValueNotifyingHost ((float) b / 119.0f);
            for (int i = 0; i < 256; ++i)
            {
                phase += 110.0 / 48000.0; if (phase >= 1) phase -= 1;
                const float v = (float) (0.4 * (2 * phase - 1));
                buffer.setSample (0, i, v); buffer.setSample (1, i, v);
            }
            p.processBlock (buffer, midi);
            for (int i = 0; i < 256; ++i) out.push_back (buffer.getSample (0, i));
        }
        return out;
    };
    const auto wah = renderNoSidechain (Mode::nuWah, false), swept = renderNoSidechain (Mode::nuWah, true);
    const auto talk = renderNoSidechain (Mode::talkBox, false);
    double wahPeak = 0, talkPeak = 0, sweptDiff = 0;
    bool finite = true;
    for (size_t i = 0; i < wah.size(); ++i)
    {
        wahPeak = std::max (wahPeak, (double) std::abs (wah[i]));
        talkPeak = std::max (talkPeak, (double) std::abs (talk[i]));
        sweptDiff = std::max (sweptDiff, (double) std::abs (swept[i] - wah[i]));
        finite = finite && std::isfinite (swept[i]);
    }
    check (wahPeak > 0.05 && talkPeak == 0.0 && sweptDiff > 0.01 && finite,
           "NuWah plays from the main input alone; Mouth automation acts",
           "nuwah peak " + std::to_string (wahPeak) + ", talkbox peak " + std::to_string (talkPeak));

    LPCVoiceLabProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* sens = editor->findChildWithID ("nuwah_sensitivity");
    auto* natural = editor->findChildWithID ("nuwah_natural");
    auto* quality = editor->findChildWithID ("quality");
    auto* more = dynamic_cast<juce::Button*> (editor->findChildWithID ("more"));
    auto* tbWidth = editor->findChildWithID ("tb_width");
    if (more != nullptr) more->onClick();   // drawer open
    p.setVoiceMode (Mode::nuWah, false);
    p.voiceModeChanged.dispatchPendingMessages();
    const bool wahView = sens && natural && quality && more && tbWidth && sens->isVisible() && natural->isVisible()
                      && ! quality->isVisible() && ! tbWidth->isVisible();
    p.setVoiceMode (Mode::talkBox, false);
    p.voiceModeChanged.dispatchPendingMessages();
    const bool lpcView = sens && quality && tbWidth && ! sens->isVisible() && ! natural->isVisible()
                      && quality->isVisible() && tbWidth->isVisible();
    bool follows = true;
    for (const auto& spec : LPCVoiceLabProcessor::nuWahFloat)
    {
        auto* slider = dynamic_cast<juce::Slider*> (editor->findChildWithID (spec.id));
        auto* parameter = p.apvts.getParameter (spec.id);
        const float target = spec.min + 0.3f * (spec.max - spec.min);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (target));
        follows = follows && slider != nullptr && std::abs (slider->getValue() - target) < 0.051
               && slider->isDoubleClickReturnEnabled();
    }
    check (wahView && lpcView && follows, "editor swaps to NuWah controls; faders follow automation");
}

// Alpha 0.6.1 Articulation: legacy state is neutral, Reset ART touches only
// the selected engine's articulation, the editor's ART panel follows the
// engine, and one engine's articulation never changes the other's audio.
void articulationStateAndEditor()
{
    {
        LPCVoiceLabProcessor p;
        setValues (p, kNewValues);
        const bool restored = p.restoreStateXml (*parse (kLegacyPreset));
        const auto bad = compareValues (p, kArtNeutral);
        check (restored && bad.empty(), "pre-0.6.1 state restores neutral articulation", bad);
    }
    {
        LPCVoiceLabProcessor p;
        setValues (p, kNewValues);
        p.resetArticulation (Mode::talkBox);
        const auto bad = compareValues (p, { { "art_tb_rres", 0.0f }, { "art_tb_trill_depth", 0.0f },
                                             { "art_tb_decay", 30.0f }, { "art_tb_src", 0.0f },
                                             { "art_nv_punch", 120.0f }, { "art_nv_src", 3.0f },
                                             { "tb_width", 20.0f }, { "nuvo_width", 72.0f } });
        check (bad.empty(), "Reset ART resets only the selected engine's articulation", bad);
    }

    const auto render = [] (Mode mode, bool automateNuVoArt)
    {
        LPCVoiceLabProcessor p;
        p.enableAllBuses();
        p.setVoiceMode (mode, false);
        p.prepareToPlay (48000, 256);
        std::vector<float> out;
        renderBlocks (p, 80, out, [&] (int b)
        {
            if (automateNuVoArt && b == 20)
                setValues (p, { { "art_nv_punch", 200.0f }, { "art_nv_trill_depth", 200.0f }, { "art_nv_rres", 100.0f },
                                { "art_nv_src", 1.0f }, { "art_nv_mid", 12.0f }, { "art_nv_sens", 100.0f } });
        });
        return out;
    };
    check (render (Mode::talkBox, false) == render (Mode::talkBox, true),
           "NuVo articulation automation leaves TalkBox bit-identical");

    LPCVoiceLabProcessor p;
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* more = dynamic_cast<juce::Button*> (editor->findChildWithID ("more"));
    auto* tbRres = editor->findChildWithID ("art_tb_rres");
    auto* nvRres = editor->findChildWithID ("art_nv_rres");
    auto* nvSrc = editor->findChildWithID ("art_nv_src");
    auto* reset = editor->findChildWithID ("art_reset");
    auto* resetAll = editor->findChildWithID ("reset_all");
    auto* nvWidth = editor->findChildWithID ("nuvo_width");
    auto* attack = editor->findChildWithID ("nuwah_attack");
    const int closedHeight = editor->getHeight();
    bool ok = more && tbRres && nvRres && nvSrc && reset && resetAll && nvWidth && attack && ! tbRres->isVisible();
    if (ok)
    {
        more->onClick();
        ok = tbRres->isVisible() && ! nvRres->isVisible() && resetAll->isVisible() && editor->getHeight() > closedHeight;
        p.setVoiceMode (Mode::nuVo, false);
        p.voiceModeChanged.dispatchPendingMessages();
        // ARTICULATION and TUNING are shown together for the selected engine.
        ok = ok && nvRres->isVisible() && nvSrc->isVisible() && nvWidth->isVisible() && ! tbRres->isVisible();
        p.setVoiceMode (Mode::nuWah, false);
        p.voiceModeChanged.dispatchPendingMessages();
        ok = ok && ! nvRres->isVisible() && ! tbRres->isVisible() && attack->isVisible() && resetAll->isVisible()
                && ! reset->isVisible();
    }
    bool follows = true;
    for (const auto& spec : LPCVoiceLabProcessor::articulation)
        for (const auto engine : { Mode::talkBox, Mode::nuVo })
        {
            const auto id = LPCVoiceLabProcessor::artId (engine, spec.key);
            auto* slider = dynamic_cast<juce::Slider*> (editor->findChildWithID (id));
            auto* parameter = p.apvts.getParameter (id);
            const float target = spec.min + 0.3f * (spec.max - spec.min);
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (target));
            follows = follows && slider != nullptr && std::abs (slider->getValue() - target) < 0.051
                   && slider->isDoubleClickReturnEnabled();
        }
    check (ok && follows, "drawer articulation follows the engine, with its tuning; NuWah shows its envelope; faders follow automation");
}

} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    std::printf ("LPC Voice Lab - preset / state round-trip test\n\n");

    parameterIdsUnchanged();
    legacyPresetDefaultsToTalkBox();
    legacyDawChunkDefaultsToTalkBox();
    legacyNuVoStateAndHiddenTracking();
    archivedTrackingAutomationIsInert();
    legacyPresetResavesAsTalkBox();
    newPresetRoundTrips (Mode::nuVo, "NuVo", "NuVo");
    newPresetRoundTrips (Mode::talkBox, "TalkBox", "TalkBox");
    newDawStateRoundTrips (Mode::nuVo, "NuVo");
    newDawStateRoundTrips (Mode::talkBox, "TalkBox");
    unknownModesFallBackToTalkBox();
    foreignXmlIsRejected();
    voiceModeStaysOutOfParameterTree();
    factoryPresetsSelectTalkBox();
    hostRestoreDoesNotNotify();
    userChangesStillNotify();
    editorFollowsModeChanges();
    editorControlsFollowState();
    nuVoTuningStateAndAutomation();
    nuWahStateAndAudio();
    articulationStateAndEditor();
    visualEngineChecks();
    ecoGlareAndWaterfallTraces();
    if (argc == 3 && juce::String (argv[1]) == "--editor-screenshots")
        captureEditor (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));
    if (argc == 2 && juce::String (argv[1]) == "--frame-bench")
        frameBenchmark();

    std::printf ("\n%s\n", failures == 0 ? "all checks passed" : "FAILURES PRESENT");
    return failures == 0 ? 0 : 1;
}

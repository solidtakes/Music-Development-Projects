#include "PluginProcessor.h"
#include "PluginEditor.h"

#include <cmath>

namespace
{
    juce::String percentString (float value, int)
    {
        // Upstream displays wet and dry as 200% of the raw parameter.
        return juce::String (juce::roundToInt (200.0f * value)) + " %";
    }
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout
LPCVoiceLabProcessor::createParameterLayout()
{
    using namespace juce;

    AudioProcessorValueTreeState::ParameterLayout layout;

    const NormalisableRange<float> unitRange { 0.0f, 1.0f };

    // -- original mda TalkBox parameters, order and defaults unchanged --------

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "wet", 1 }, "Wet", unitRange, 0.5f,
        AudioParameterFloatAttributes().withStringFromValueFunction (percentString)));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "dry", 1 }, "Dry", unitRange, 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (percentString)));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "quality", 1 }, "Quality", unitRange, 1.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float v, int) { return String (roundToInt (5.0f + 95.0f * v * v)); })));

    // -- additions -----------------------------------------------------------

    // Sits next to Quality because it rescales what Quality means: it doubles
    // the number of LPC coefficients the same knob sweep produces.
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { "order", 1 }, "Order", StringArray { "Normal", "High" }, 0));

    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { "unvoiced", 1 }, "Unvoiced", false));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "fricative", 1 }, "Fricative Gain",
        NormalisableRange<float> { -24.0f, 12.0f, 0.1f }, -3.0f,
        AudioParameterFloatAttributes()
            .withLabel ("dB")
            .withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; })));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "lowend", 1 }, "Low End", unitRange, 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float v, int) { return String (roundToInt (100.0f * v)) + " %"; })));

    // New parameters are appended. Original Alpha 0.2 parameter IDs unchanged.
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "micgain", 1 }, "Mic In",
        NormalisableRange<float> { -24.0f, 18.0f, 0.1f }, 0.0f));
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "cargain", 1 }, "Carrier In",
        NormalisableRange<float> { -24.0f, 18.0f, 0.1f }, 0.0f));
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "outgain", 1 }, "Effect Out",
        NormalisableRange<float> { -24.0f, 18.0f, 0.1f }, 0.0f));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { "bypass", 1 }, "Bypass", false));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { "retro", 1 }, "Retro", false));
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "grit", 1 }, "Grit", unitRange, 0.0f));
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "bandwidth", 1 }, "Bandwidth",
        NormalisableRange<float> { 1800.0f, 18000.0f, 50.0f, 0.5f }, 18000.0f));

    // Retain the Alpha 0.5.2 host ID, range and slot for archived automation.
    // The LPC profile has no Tracking control and never reads this value.
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { "tracking", 2 }, "NuVo Tracking",
        NormalisableRange<float> { 0.0f, 100.0f, 1.0f }, 0.0f,
        AudioParameterFloatAttributes().withLabel ("%")));

    // Alpha 0.5.4 NuVo tuning, appended so every earlier ID keeps its slot.
    for (const auto& spec : LPCVoiceLabProcessor::nuVoTuning)
    {
        const String unit (spec.unit);
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { spec.id, 3 }, spec.name,
            NormalisableRange<float> { spec.min, spec.max, 0.1f }, spec.def,
            AudioParameterFloatAttributes()
                .withLabel (unit)
                .withStringFromValueFunction ([unit] (float v, int) { return String (v, 1) + " " + unit; })));
    }

    // Alpha 0.6.0 Advanced Tuning, appended after every earlier ID.
    for (const auto& spec : LPCVoiceLabProcessor::advancedTuning)
    {
        const String unit (spec.unit);
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { spec.id, 4 }, spec.name,
            NormalisableRange<float> { spec.min, spec.max, 0.1f }, spec.def,
            AudioParameterFloatAttributes()
                .withLabel (unit)
                .withStringFromValueFunction ([unit] (float v, int) { return String (v, 1) + " " + unit; })));
    }

    // Alpha 0.6.0 NuWah, appended after every earlier ID.
    for (const auto& spec : LPCVoiceLabProcessor::nuWahFloat)
    {
        NormalisableRange<float> range { spec.min, spec.max, 0.1f };
        if (spec.centre > 0.0f) range.setSkewForCentre (spec.centre);
        const String unit (spec.unit);
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { spec.id, 4 }, spec.name, range, spec.def,
            AudioParameterFloatAttributes()
                .withLabel (unit)
                .withStringFromValueFunction ([unit] (float v, int) { return String (v, 1) + " " + unit; })));
    }
    for (const auto& [id, name] : LPCVoiceLabProcessor::nuWahSwitch)
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { id, 4 }, name, false));

    // Alpha 0.6.1 Articulation, appended after every earlier ID: TalkBox set,
    // then NuVo set.
    for (const auto engine : { VoiceMode::talkBox, VoiceMode::nuVo })
    {
        const String engineName (engine == VoiceMode::nuVo ? "NuVo " : "TalkBox ");
        for (const auto& spec : LPCVoiceLabProcessor::articulation)
        {
            const String unit (spec.unit);
            layout.add (std::make_unique<AudioParameterFloat> (
                ParameterID { LPCVoiceLabProcessor::artId (engine, spec.key), 5 }, engineName + spec.name,
                NormalisableRange<float> { spec.min, spec.max, 0.1f }, spec.def,
                AudioParameterFloatAttributes()
                    .withLabel (unit)
                    .withStringFromValueFunction ([unit] (float v, int) { return String (v, 1) + " " + unit; })));
        }
        layout.add (std::make_unique<AudioParameterChoice> (
            ParameterID { LPCVoiceLabProcessor::artId (engine, "src"), 5 }, engineName + "Fricative Source",
            StringArray { "Mic", "White", "Pink", "Hybrid" }, 0));
    }

    return layout;
}

//==============================================================================
LPCVoiceLabProcessor::LPCVoiceLabProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Voice",     juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    pWet      = apvts.getRawParameterValue ("wet");
    pDry      = apvts.getRawParameterValue ("dry");
    pQuality  = apvts.getRawParameterValue ("quality");
    pOrder    = apvts.getRawParameterValue ("order");
    pUnvoiced = apvts.getRawParameterValue ("unvoiced");
    pFricGain = apvts.getRawParameterValue ("fricative");
    pLowEnd   = apvts.getRawParameterValue ("lowend");
    pMicGain  = apvts.getRawParameterValue ("micgain");
    pCarGain  = apvts.getRawParameterValue ("cargain");
    pOutGain  = apvts.getRawParameterValue ("outgain");
    pBypass   = apvts.getRawParameterValue ("bypass");
    pRetro    = apvts.getRawParameterValue ("retro");
    pGrit     = apvts.getRawParameterValue ("grit");
    pBandwidth= apvts.getRawParameterValue ("bandwidth");
    for (size_t i = 0; i < nuVoTuning.size(); ++i)
        pNuVo[i] = apvts.getRawParameterValue (nuVoTuning[i].id);
    for (size_t i = 0; i < advancedTuning.size(); ++i)
        pAdv[i] = apvts.getRawParameterValue (advancedTuning[i].id);
    for (size_t i = 0; i < nuWahFloat.size(); ++i)
        pWah[i] = apvts.getRawParameterValue (nuWahFloat[i].id);
    for (size_t i = 0; i < nuWahSwitch.size(); ++i)
        pWahSwitch[i] = apvts.getRawParameterValue (nuWahSwitch[i].first);
    for (size_t i = 0; i < articulation.size(); ++i)
    {
        pArtTb[i] = apvts.getRawParameterValue (artId (VoiceMode::talkBox, articulation[i].key));
        pArtNv[i] = apvts.getRawParameterValue (artId (VoiceMode::nuVo, articulation[i].key));
    }
    pArtTb[12] = apvts.getRawParameterValue (artId (VoiceMode::talkBox, "src"));
    pArtNv[12] = apvts.getRawParameterValue (artId (VoiceMode::nuVo, "src"));
}

//==============================================================================
void LPCVoiceLabProcessor::prepareToPlay (double sampleRate, int)
{
    core.prepare (sampleRate);
    // Constant, declared before processing starts. Never change host PDC
    // from the audio callback when Unvoiced is toggled.
    reportedLatency = core.latencySamples();
    setLatencySamples (reportedLatency);

    sampleRateHz = (float) juce::jmax (1.0, sampleRate);
    analysisTap.sampleRate.store (juce::jmax (1.0, sampleRate), std::memory_order_relaxed);
    retroLP = 0.0f;
    micGainSmooth.reset (sampleRate, 0.020);
    carGainSmooth.reset (sampleRate, 0.020);
    outGainSmooth.reset (sampleRate, 0.020);
    retroMixSmooth.reset (sampleRate, 0.025);
    lpAlphaSmooth.reset (sampleRate, 0.020);
    driveSmooth.reset (sampleRate, 0.020);

    micGainSmooth.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pMicGain->load()));
    carGainSmooth.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pCarGain->load()));
    outGainSmooth.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pOutGain->load()));
    retroMixSmooth.setCurrentAndTargetValue (pRetro->load() >= 0.5f ? 1.0f : 0.0f);
    driveSmooth.setCurrentAndTargetValue (1.0f + 8.0f * pGrit->load());
    const float cutoff = pBandwidth->load();
    const float alpha = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * cutoff / sampleRateHz);
    lpAlphaSmooth.setCurrentAndTargetValue (alpha);
}

void LPCVoiceLabProcessor::releaseResources()
{
}


bool LPCVoiceLabProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto voice = layouts.getMainInputChannelSet();
    const auto sidechain = layouts.getChannelSet (true, 1);
    const auto output = layouts.getMainOutputChannelSet();
    return voice == juce::AudioChannelSet::stereo()
        && output == juce::AudioChannelSet::stereo()
        && (sidechain.isDisabled() || sidechain == juce::AudioChannelSet::mono()
                                    || sidechain == juce::AudioChannelSet::stereo());
}

void LPCVoiceLabProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                        juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0)
        return;

    // Voice is the main input; carrier comes from the external sidechain.
    // No carrier bus = silence, so a live microphone never accidentally leaks.
    auto voice = getBusBuffer (buffer, true, 0);
    auto carrier = getBusBuffer (buffer, true, 1);
    auto output = getBusBuffer (buffer, false, 0);
    const bool bypassed = pBypass->load() >= 0.5f;
    if (voice.getNumChannels() == 0 || output.getNumChannels() < 2
        || (carrier.getNumChannels() == 0 && ! bypassed && getVoiceMode() != VoiceMode::nuWah))
    {
        output.clear();
        meterVoice.store (0.0f, std::memory_order_relaxed);
        meterCarrier.store (0.0f, std::memory_order_relaxed);
        meterOutput.store (0.0f, std::memory_order_relaxed);
        return;
    }

    // Smoothing is updated outside sample loops; sample iteration itself
    // is allocation-free. New gain defaults are exactly unity.
    micGainSmooth.setTargetValue (juce::Decibels::decibelsToGain (pMicGain->load()));
    carGainSmooth.setTargetValue (juce::Decibels::decibelsToGain (pCarGain->load()));
    outGainSmooth.setTargetValue (juce::Decibels::decibelsToGain (pOutGain->load()));
    // Retro is TalkBox / NuVo colouring; NuWah output bypasses it.
    retroMixSmooth.setTargetValue (pRetro->load() >= 0.5f && getVoiceMode() != VoiceMode::nuWah ? 1.0f : 0.0f);
    driveSmooth.setTargetValue (1.0f + 8.0f * pGrit->load());
    const float cutoff = juce::jmin (pBandwidth->load(), sampleRateHz * 0.45f);
    lpAlphaSmooth.setTargetValue (
        1.0f - std::exp (-juce::MathConstants<float>::twoPi * cutoff / sampleRateHz));

    mdatb::TalkBoxCore::Params p;
    p.wet             = pWet->load();
    p.dry             = pDry->load();
    p.swap            = false; // LPC core channel 0 is voice; channel 1 carrier
    p.quality         = pQuality->load();
    p.orderHigh       = pOrder->load() >= 0.5f;
    p.unvoiced        = pUnvoiced->load() >= 0.5f;
    p.fricativeGainDb = pFricGain->load();
    p.lowEnd          = pLowEnd->load();
    p.nuVoWidth       = pNuVo[0]->load() * 0.01f;
    p.nuVoNasalDb     = pNuVo[1]->load();
    p.nuVoTiltDbOct   = pNuVo[2]->load();
    p.nuVoShiftSemis  = pNuVo[3]->load();
    p.nuVoResonance   = pNuVo[4]->load() * 0.01f;
    p.nuVoPresenceDb  = pNuVo[5]->load();
    p.nuVoFricativeDb = pNuVo[6]->load();
    p.nuVoResponse    = pAdv[0]->load() * 0.01f;
    p.nuVoSmoothing   = pAdv[1]->load() * 0.01f;
    p.tbWidth         = pAdv[2]->load() * 0.01f;
    p.tbNasalDb       = pAdv[3]->load();
    p.tbTiltDbOct     = pAdv[4]->load();
    p.tbShiftSemis    = pAdv[5]->load();
    p.tbResonance     = pAdv[6]->load() * 0.01f;
    p.tbPresenceDb    = pAdv[7]->load();
    p.tbResponse      = pAdv[8]->load() * 0.01f;
    p.tbSmoothing     = pAdv[9]->load() * 0.01f;
    const auto readArt = [] (const std::array<std::atomic<float>*, 13>& a)
    {
        mdatb::ArticulationParams q;
        q.rResonance       = a[0]->load() * 0.01f;
        q.trillDepth       = a[1]->load() * 0.01f;
        q.trillSensitivity = a[2]->load() * 0.01f;
        q.plosivePunch     = a[3]->load() * 0.01f;
        q.plosiveBody      = a[4]->load() * 0.01f;
        q.plosiveSnap      = a[5]->load() * 0.01f;
        q.plosiveDecayMs   = a[6]->load();
        q.noiseColour      = a[7]->load() * 0.01f;
        q.noiseBlend       = a[8]->load() * 0.01f;
        q.midFricativeDb   = a[9]->load();
        q.sibilanceDb      = a[10]->load();
        q.sensitivity      = a[11]->load() * 0.01f;
        q.fricativeSource  = juce::jlimit (0, 3, (int) std::lround (a[12]->load()));
        return q;
    };
    p.tbArt   = readArt (pArtTb);
    p.nuVoArt = readArt (pArtNv);
    if (bypassed)
    {
        // MDA raw Dry is 2 * dry^2; sqrt(0.5) gives unity voice.
        p.wet = 0.0f;
        p.dry = 0.70710678118f;
    }
    lpc::NuWahParams w;
    w.sensitivityDb = pWah[0]->load();
    w.attackMs      = pWah[1]->load();
    w.releaseMs     = pWah[2]->load();
    w.sweep         = pWah[3]->load() * 0.01f;
    w.mouth         = pWah[4]->load() * 0.01f;
    w.smoothingMs   = pWah[5]->load();
    w.resonance     = pWah[6]->load() * 0.01f;
    w.sizeSemis     = pWah[7]->load();
    w.wet           = bypassed ? 0.0f : pWah[8]->load() * 0.01f;
    w.dry           = bypassed ? 1.0f : pWah[9]->load() * 0.01f;
    w.manual        = pWahSwitch[0]->load() >= 0.5f;
    w.reverse       = pWahSwitch[1]->load() >= 0.5f;
    w.natural       = pWahSwitch[2]->load() >= 0.5f;
    core.setMode (getVoiceMode());
    core.setParams (p, w);

    // Fixed 25 ms latency was already declared in prepareToPlay.
    // Do not notify the DAW or allocate while rendering audio.

    const float* modL = voice.getReadPointer (0);
    const float* modR = voice.getReadPointer (voice.getNumChannels() > 1 ? 1 : 0);
    const bool hasCarrier = carrier.getNumChannels() > 0;
    const float* carL = hasCarrier ? carrier.getReadPointer (0) : nullptr;
    const float* carR = hasCarrier ? carrier.getReadPointer (carrier.getNumChannels() > 1 ? 1 : 0) : nullptr;
    float* outL = output.getWritePointer (0);
    float* outR = output.getWritePointer (1);

    // No heap allocation in processBlock, and host blocks may exceed kChunkSize.
    // Read input into scratch before writing: the main input aliases the output.
    float voicePeak = 0.0f;
    float carrierPeak = 0.0f;
    float outputPeak = 0.0f;
    for (int offset = 0; offset < numSamples; offset += kChunkSize)
    {
        const int count = juce::jmin (kChunkSize, numSamples - offset);
        for (int i = 0; i < count; ++i)
        {
            const float inputGain = micGainSmooth.getNextValue();
            const float carrierGain = carGainSmooth.getNextValue();
            voiceScratch[(size_t) i] = 0.5f * (modL[offset + i] + modR[offset + i]) * inputGain;
            carrierScratch[(size_t) i] = hasCarrier
                ? 0.5f * (carL[offset + i] + carR[offset + i]) * carrierGain : 0.0f;
            voicePeak = juce::jmax (voicePeak, std::abs (voiceScratch[(size_t) i]));
            carrierPeak = juce::jmax (carrierPeak, std::abs (carrierScratch[(size_t) i]));
        }
        core.process (voiceScratch.data(), carrierScratch.data(),
                      outL + offset, outR + offset, count);

        // Opt-in first-pass lo-fi colouring. Zero retro mix reproduces
        // the Alpha 0.2 wet+dry signal (with new gains at their unity defaults).
        for (int i = 0; i < count; ++i)
        {
            const float clean = outL[offset + i];
            const float alpha = lpAlphaSmooth.getNextValue();
            retroLP += alpha * (clean - retroLP);
            const float drive = driveSmooth.getNextValue();
            const float saturated = std::tanh (retroLP * drive) / std::tanh (drive);
            const float amount = bypassed ? 0.0f : retroMixSmooth.getNextValue();
            const float mixed = clean + amount * (saturated - clean);
            const float y = mixed * outGainSmooth.getNextValue();
            outL[offset + i] = y;
            outR[offset + i] = y;
            outputPeak = juce::jmax (outputPeak, std::abs (y));
        }

        // Visualiser feed: a copy of values already computed above, written
        // only while an editor shows the visualiser. Output is unchanged.
        const auto range = analysisTap.beginWrite (count);
        for (int i = 0; i < range.count; ++i)
            analysisTap.write (range.start + (uint32_t) i,
                               { voiceScratch[(size_t) i], carrierScratch[(size_t) i], outL[offset + i] });
        analysisTap.finishWrite (range);
    }
    meterVoice.store (voicePeak, std::memory_order_relaxed);
    meterCarrier.store (carrierPeak, std::memory_order_relaxed);
    meterOutput.store (outputPeak, std::memory_order_relaxed);
}

//==============================================================================
juce::AudioProcessorEditor* LPCVoiceLabProcessor::createEditor()
{
    return new LPCVoiceLabEditor (*this);
}

void LPCVoiceLabProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = captureStateXml())
        copyXmlToBinary (*xml, destData);
}

void LPCVoiceLabProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    // Host-driven restore: never report it back as a change (see header).
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        restoreStateXml (*xml, false);
}

void LPCVoiceLabProcessor::setVoiceMode (VoiceMode mode, bool notifyHost)
{
    if (voiceMode.exchange (mode, std::memory_order_relaxed) == mode)
        return;
    voiceModeChanged.sendChangeMessage();  // async; safe from any non-audio thread
    if (notifyHost)
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

std::unique_ptr<juce::XmlElement> LPCVoiceLabProcessor::captureStateXml()
{
    auto xml = apvts.copyState().createXml();
    if (xml != nullptr)
        xml->setAttribute ("voiceMode", getVoiceMode() == VoiceMode::nuVo ? "NuVo"
                                      : getVoiceMode() == VoiceMode::nuWah ? "NuWah" : "TalkBox");
    return xml;
}

bool LPCVoiceLabProcessor::restoreStateXml (const juce::XmlElement& xml, bool notifyHost)
{
    if (! xml.hasTagName (apvts.state.getType())) return false;
    auto state = juce::ValueTree::fromXml (xml);
    if (! state.isValid()) return false;
    state.removeProperty ("voiceMode", nullptr);
    if (! state.getChildWithProperty ("id", "tracking").isValid())
    {
        juce::ValueTree entry ("PARAM");
        entry.setProperty ("id", "tracking", nullptr);
        entry.setProperty ("value", 0.0f, nullptr);
        state.appendChild (entry, nullptr);
    }
    // Parameters newer than the saved state (0.5.4 NuVo tuning, 0.6.0
    // Advanced Tuning and NuWah) load at their defaults.
    for (auto* parameter : getParameters())
        if (auto* withId = dynamic_cast<juce::RangedAudioParameter*> (parameter))
            if (! state.getChildWithProperty ("id", withId->paramID).isValid())
            {
                juce::ValueTree entry ("PARAM");
                entry.setProperty ("id", withId->paramID, nullptr);
                entry.setProperty ("value", withId->convertFrom0to1 (withId->getDefaultValue()), nullptr);
                state.appendChild (entry, nullptr);
            }
    apvts.replaceState (state);
    // Legacy presets and unknown future modes always select the protected engine.
    const auto savedMode = xml.getStringAttribute ("voiceMode");
    setVoiceMode (savedMode == "NuVo" ? VoiceMode::nuVo : savedMode == "NuWah" ? VoiceMode::nuWah : VoiceMode::talkBox,
                  notifyHost);
    return true;
}

void LPCVoiceLabProcessor::resetTuning (VoiceMode engine)
{
    const auto reset = [this] (const char* id)
    {
        if (auto* parameter = apvts.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->getDefaultValue());
            parameter->endChangeGesture();
        }
    };
    const juce::String prefix (engine == VoiceMode::nuVo ? "nuvo_" : "tb_");
    for (const auto& spec : nuVoTuning)
        if (juce::String (spec.id).startsWith (prefix)) reset (spec.id);
    for (const auto& spec : advancedTuning)
        if (juce::String (spec.id).startsWith (prefix)) reset (spec.id);
}

void LPCVoiceLabProcessor::resetArticulation (VoiceMode engine)
{
    if (engine == VoiceMode::nuWah) return;
    const auto reset = [this] (const juce::String& id)
    {
        if (auto* parameter = apvts.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->getDefaultValue());
            parameter->endChangeGesture();
        }
    };
    for (const auto& spec : articulation) reset (artId (engine, spec.key));
    reset (artId (engine, "src"));
}

void LPCVoiceLabProcessor::applyFactoryPreset (int index)
{
    if (index < 0 || index > 2) return;
    auto set = [this] (const char* id, float value)
    {
        if (auto* parameter = apvts.getParameter (id))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
            parameter->endChangeGesture();
        }
    };
    // Alpha 0.4 values unchanged, including preservation of gain trims/bypass.
    setVoiceMode (VoiceMode::talkBox);
    const bool classic = index == 0;
    const bool retro = index == 1;
    set ("quality", classic ? 1.0f : retro ? 0.65f : 1.0f);
    set ("order", index == 2 ? 1.0f : 0.0f);
    set ("wet", 0.5f);
    set ("dry", 0.0f);
    set ("lowend", 0.0f);
    set ("unvoiced", 1.0f);
    set ("fricative", index == 2 ? 0.0f : -3.0f);
    set ("retro", retro ? 1.0f : 0.0f);
    set ("grit", retro ? 0.40f : 0.0f);
    set ("bandwidth", retro ? 4800.0f : 18000.0f);
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LPCVoiceLabProcessor();
}

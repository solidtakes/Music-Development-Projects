#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "VoiceEngine.h"
#include <array>

//==============================================================================
class LPCVoiceLabProcessor final : public juce::AudioProcessor
{
public:
    LPCVoiceLabProcessor();
    ~LPCVoiceLabProcessor() override = default;

    //==========================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    //==========================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }

    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Talkbox"; }
    void changeProgramName (int, const juce::String&) override {}

    //==========================================================================
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Optional preset metadata, deliberately not a new automatable parameter.
    using VoiceMode = lpc::VoiceMode;
    VoiceMode getVoiceMode() const noexcept { return voiceMode.load (std::memory_order_relaxed); }

    // notifyHost = true for user-driven changes (the dropdown, presets): the
    // host is told the non-parameter state changed so it can offer to save.
    // A host-driven session restore passes false: the host supplied that
    // state itself, so reporting it as a change would only mark the session
    // dirty on open.
    void setVoiceMode (VoiceMode, bool notifyHost = true);
    std::unique_ptr<juce::XmlElement> captureStateXml();
    bool restoreStateXml (const juce::XmlElement&, bool notifyHost = true);
    void applyFactoryPreset (int index);

    // Alpha 0.5.4 NuVo tuning: IDs, ranges and defaults (defaults = 0.5.3 NuVo).
    struct NuVoTuningSpec { const char* id; const char* name; float min, max, def; const char* unit; };
    static constexpr std::array<NuVoTuningSpec, 7> nuVoTuning {{
        { "nuvo_width",     "NuVo Formant Width",   0.0f, 100.0f,  50.0f, "%" },
        { "nuvo_nasal",     "NuVo Nasal Reduction", -12.0f,  0.0f,  0.0f, "dB" },
        { "nuvo_tilt",      "NuVo Spectral Tilt",   -6.0f,   6.0f,  0.0f, "dB/oct" },
        { "nuvo_shift",     "NuVo Formant Shift",   -6.0f,   6.0f,  0.0f, "st" },
        { "nuvo_resonance", "NuVo Resonance",        0.0f, 100.0f, 50.0f, "%" },
        { "nuvo_presence",  "NuVo Presence",       -12.0f,  12.0f,  0.0f, "dB" },
        { "nuvo_fricative", "NuVo Fricative",      -48.0f,   0.0f,  0.0f, "dB" } }};
    // Alpha 0.6.0 Advanced Tuning: LPC Response / Smoothing for NuVo, and the
    // six envelope controls plus Response / Smoothing for TalkBox.
    static constexpr std::array<NuVoTuningSpec, 10> advancedTuning {{
        { "nuvo_response",  "NuVo LPC Response",      0.0f, 100.0f, 100.0f, "%" },
        { "nuvo_smoothing", "NuVo LPC Smoothing",     0.0f, 100.0f,   0.0f, "%" },
        { "tb_width",       "TalkBox Formant Width",  0.0f, 100.0f,  50.0f, "%" },
        { "tb_nasal",       "TalkBox Nasal Reduction", -12.0f, 0.0f,  0.0f, "dB" },
        { "tb_tilt",        "TalkBox Spectral Tilt",  -6.0f,   6.0f,  0.0f, "dB/oct" },
        { "tb_shift",       "TalkBox Formant Shift",  -6.0f,   6.0f,  0.0f, "st" },
        { "tb_resonance",   "TalkBox Resonance",       0.0f, 100.0f, 50.0f, "%" },
        { "tb_presence",    "TalkBox Presence",      -12.0f,  12.0f,  0.0f, "dB" },
        { "tb_response",    "TalkBox LPC Response",    0.0f, 100.0f, 100.0f, "%" },
        { "tb_smoothing",   "TalkBox LPC Smoothing",   0.0f, 100.0f,   0.0f, "%" } }};
    /** Every tuning control of one engine back to default, as host gestures. */
    void resetTuning (VoiceMode engine);
    void resetNuVoTuning() { resetTuning (VoiceMode::nuVo); }

    // UI-only: fires (asynchronously, on the message thread) whenever the
    // voice mode changes, including host session restores, so an open editor
    // can refresh its mode display. Independent of host notification.
    juce::ChangeBroadcaster voiceModeChanged;

    juce::AudioProcessorValueTreeState apvts;

    // Read-only, normalized block-peak metering for the UI. Audio thread
    // writes atomics; message thread reads. No added DSP processing.
    std::atomic<float> meterVoice { 0.0f };
    std::atomic<float> meterCarrier { 0.0f };
    std::atomic<float> meterOutput { 0.0f };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    lpc::VoiceEngine core;
    std::atomic<VoiceMode> voiceMode { VoiceMode::talkBox };

    std::atomic<float>* pWet      = nullptr;
    std::atomic<float>* pDry      = nullptr;
    std::atomic<float>* pQuality  = nullptr;
    std::atomic<float>* pOrder    = nullptr;
    std::atomic<float>* pUnvoiced = nullptr;
    std::atomic<float>* pFricGain = nullptr;
    std::atomic<float>* pLowEnd   = nullptr;
    std::atomic<float>* pMicGain  = nullptr;
    std::atomic<float>* pCarGain  = nullptr;
    std::atomic<float>* pOutGain  = nullptr;
    std::atomic<float>* pBypass   = nullptr;
    std::atomic<float>* pRetro    = nullptr;
    std::atomic<float>* pGrit     = nullptr;
    std::atomic<float>* pBandwidth = nullptr;
    std::array<std::atomic<float>*, 7> pNuVo {};
    std::array<std::atomic<float>*, 10> pAdv {};

    static constexpr int kChunkSize = 1024;
    std::array<float, kChunkSize> voiceScratch {};
    std::array<float, kChunkSize> carrierScratch {};
    int reportedLatency = 0;
    float sampleRateHz = 44100.0f;
    float retroLP = 0.0f;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> micGainSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> carGainSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> outGainSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> retroMixSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> lpAlphaSmooth;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> driveSmooth;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LPCVoiceLabProcessor)
};

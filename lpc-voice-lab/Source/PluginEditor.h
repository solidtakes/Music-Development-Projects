#pragma once

#include "PluginProcessor.h"

#include <array>
#include <memory>

class GraphiteLook final : public juce::LookAndFeel_V4
{
public:
    GraphiteLook();
    juce::Slider::SliderLayout getSliderLayout (juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    void drawLabel (juce::Graphics&, juce::Label&) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&,
                               const juce::Colour&, bool, bool) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
};

class LPCVoiceLabEditor final : public juce::AudioProcessorEditor,
                                private juce::Timer,
                                private juce::ChangeListener
{
public:
    explicit LPCVoiceLabEditor (LPCVoiceLabProcessor&);
    ~LPCVoiceLabEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refreshVoiceModeDisplay();
    void applyFactoryPreset (int);
    void refreshPresetList();
    void showPresetFile (const juce::File&);
    void savePresetDialog();
    void openPresetDialog();
    void savePresetToFile (juce::File);
    void loadPresetFromFile (const juce::File&);
    juce::File presetFolder() const;
    void showPresetError (const juce::String&) const;

    LPCVoiceLabProcessor& processor;
    GraphiteLook skin;
    std::array<juce::Slider, 10> controls;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 10> attachments;
    // Advanced Tuning panel: nine NuVo controls then eight TalkBox controls.
    std::array<juce::Slider, 17> tuningControls;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 17> tuningAttachments;
    juce::TextButton resetTuning { "RESET TUNING" };
    juce::TextButton advButton { "ADV" };
    bool advancedOpen = false;
    void setAdvancedOpen (bool);
    // Alpha 0.6.1 Articulation panel (ART): twelve TalkBox controls, twelve
    // NuVo controls and each engine's Fricative Source. ADV and ART share the
    // panel area, so only one is open at a time.
    std::array<juce::Slider, 24> artControls;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 24> artAttachments;
    std::array<juce::ComboBox, 2> artSource;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>, 2> artSourceAttachments;
    juce::TextButton artButton { "ART" };
    juce::TextButton resetArticulation { "RESET ART" };
    bool articulationOpen = false;
    void setArticulationOpen (bool);
    int footerTop() const noexcept { return advancedOpen || articulationOpen ? 715 : 451; }
    juce::ComboBox orderChoice;
    juce::TextButton talkBoxButton { "TALKBOX" };
    juce::TextButton nuVoButton { "NUVO" };
    juce::TextButton nuWahButton { "NUWAH" };
    // NuWah replaces the main fader row and the right-hand switches.
    std::array<juce::Slider, 10> wahControls;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 10> wahAttachments;
    juce::ToggleButton manualToggle { "MANUAL" }, reverseToggle { "REVERSE" }, naturalToggle { "NATURAL" };
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>, 3> wahSwitchAttachments;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> orderAttachment;
    juce::ToggleButton unvoicedToggle { "UNVOICED" };
    juce::ToggleButton retroToggle { "RETRO" };
    juce::ToggleButton bypassToggle { "BYPASS" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> unvoicedAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> retroAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;
    juce::ComboBox presetChoice;
    juce::TextButton savePreset { "SAVE AS" };
    juce::TextButton openPreset { "OPEN" };
    juce::TextButton programButton { "NEXT PROGRAM" };
    juce::Label presetMessage;
    juce::Array<juce::File> userPresets;
    std::unique_ptr<juce::FileChooser> presetChooser;
    int presetIndex = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LPCVoiceLabEditor)
};

#pragma once

#include "PluginProcessor.h"
#include "VisualEngine.h"
#include "VoiceScope.h"

#include <array>
#include <map>
#include <memory>

//==============================================================================
// Alpha 0.7.0 retro look: brushed aluminium, dark condensed legends, purple
// accents, green LED faders with Gaussian glow. Every parameter control keeps
// its ID, range and attachment from Alpha 0.6.1.
class RetroLook final : public juce::LookAndFeel_V4
{
public:
    RetroLook();

    juce::Font legend (float size) const;
    juce::Font mono (float size) const;

    // LED state shared by every fader (rendering only).
    void setLedState (const lpcvis::Palette&, float segment, float bloomIntensity, float bloomRadius, float bloomOpacity);
    void setDimmed (bool d) noexcept { dimmed = d; }
    const lpcvis::Palette& palette() const noexcept { return *pal; }

    juce::Slider::SliderLayout getSliderLayout (juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    void drawLabel (juce::Graphics&, juce::Label&) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getPopupMenuFont() override { return legend (16.0f); }

    void drawFootswitch (juce::Graphics&, juce::Button&, bool ledOn, bool hovered, bool pressed);
    void drawLedRun (juce::Graphics&, juce::Rectangle<float> first, int count, juce::Point<float> step);

    juce::Typeface::Ptr oswald;

private:
    const lpcvis::Palette* pal = &lpcvis::palettes()[0];
    float ledSegment = 1.f, ledIntensity = 1.f, ledRadius = 1.f, ledOpacity = 1.f;
    bool dimmed = false;
    std::map<std::tuple<int, int, int, int>, lpcvis::LedGlow> glows;
};

//==============================================================================
// Vertical LED fader. Clicks on the caption above the column are ignored, so
// only the column and the readout respond.
class LedFader final : public juce::Slider
{
public:
    bool hitTest (int x, int y) override
    {
        const int captionH = (int) getProperties().getWithDefault ("captionH", 18);
        return y >= captionH && juce::Slider::hitTest (x, y);
    }
};

//==============================================================================
// Stacked option selector used for Order and Fricative Source: a ComboBox (so
// the APVTS ComboBoxAttachment and host automation behave exactly as before)
// that draws its items as illuminated buttons and needs no popup.
class ChoiceBox final : public juce::ComboBox
{
public:
    explicit ChoiceBox (RetroLook& l) : look (l) {}
    juce::StringArray shortNames;   // drawn labels; item texts stay the full names
    juce::String caption;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override {}
    void mouseDrag (const juce::MouseEvent&) override {}

private:
    juce::Rectangle<float> optionArea() const;
    RetroLook& look;
};

//==============================================================================
// Voice / Carrier / Output level meters (expanded mode).
class LevelMeters final : public juce::Component, private juce::Timer
{
public:
    LevelMeters (LPCVoiceLabProcessor&, RetroLook&);
    void paint (juce::Graphics&) override;
    void setGlow (float intensity, float radius, float opacity, float segment);
    void visibilityChanged() override { if (isShowing()) startTimerHz (24); else stopTimer(); }
    void parentHierarchyChanged() override { visibilityChanged(); }

private:
    void timerCallback() override;
    LPCVoiceLabProcessor& processor;
    RetroLook& look;
    std::array<float, 3> shown {};
    lpcvis::LedGlow glow;
    float segment = 1.f;
};

//==============================================================================
// Hidden VISUAL LAB: LOOK and REACTIVE tabs, palette, bloom, reactive source,
// attack / release and per-target ranges. Saved locally, never in presets.
class VisualLabPanel final : public juce::Component
{
public:
    explicit VisualLabPanel (RetroLook&);
    void setSettings (const lpcvis::VisualSettings&);
    std::function<void (const lpcvis::VisualSettings&)> onChange;
    std::function<void()> onClose;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void showTab (bool reactiveTab);
    void push();
    RetroLook& look;
    lpcvis::VisualSettings settings;
    bool reactive = false, updating = false;
    juce::TextButton lookTab { "LOOK" }, reactTab { "REACTIVE" }, closeButton { "CLOSE" },
                     copyButton { "COPY VALUES" }, resetButton { "RESET ALL" };
    std::array<juce::TextButton, 3> paletteButtons;
    std::array<juce::TextButton, 4> sourceButtons;
    std::array<juce::Slider, 11> lookSliders;
    std::array<juce::Label, 11> lookLabels;
    std::array<juce::Slider, 3> motionSliders;      // strength, attack, release
    std::array<juce::Label, 3> motionLabels;
    std::array<juce::ToggleButton, 5> rangeOn;
    std::array<juce::Slider, 5> rangeLow, rangeHigh;
};

//==============================================================================
class LPCVoiceLabEditor final : public juce::AudioProcessorEditor,
                                private juce::Timer,
                                private juce::ChangeListener
{
public:
    static constexpr int kWidth = 960, kSimpleHeight = 600, kExpandedHeight = 940;

    explicit LPCVoiceLabEditor (LPCVoiceLabProcessor&);
    ~LPCVoiceLabEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Test / benchmark access.
    lpcvis::VoiceScope& visualiser() noexcept { return scope; }
    void setVisualSettings (const lpcvis::VisualSettings&, bool save = false);
    const lpcvis::VisualSettings& visualSettings() const noexcept { return visuals; }
    void openVisualLab() { setVisualLabOpen (true); }
    bool isExpanded() const noexcept { return expanded; }

private:
    enum class Tab { tone, tuning, articulation };

    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refreshVoiceModeDisplay();
    void setExpanded (bool);
    void openTab (Tab);
    void applyFactoryPreset (int);
    void refreshPresetList();
    void refreshTiles();
    void stepPreset (int delta);
    void pickTile (int);
    void showPresetFile (const juce::File&);
    void savePresetDialog();
    void openPresetDialog();
    void savePresetToFile (juce::File);
    void loadPresetFromFile (const juce::File&);
    juce::File presetFolder() const;
    void showPresetError (const juce::String&) const;
    void resetParameters (const juce::StringArray&);
    void applyVisuals (const lpcvis::VisualTuning& live, float ledOpacity, float vuOpacity);
    void reactiveFrame (double seconds);
    void setVisualLabOpen (bool);
    void setupFader (LedFader&, const juce::String& id, const juce::String& caption, bool main);
    void setMainSegments (int);
    void repaintLeds();
    void layoutAdvanced (const std::vector<juce::Component*>&);
    void rebuildBackground (float scale);

    LPCVoiceLabProcessor& processor;
    RetroLook skin;

    // Main faders: Mic In, Carrier, Quality, Wet, Dry, Output, then the four
    // TONE faders Fricative, Low End, Grit, Bandwidth.
    std::array<LedFader, 10> controls;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 10> attachments;
    // TUNING: nine NuVo controls then eight TalkBox controls.
    std::array<LedFader, 17> tuningControls;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 17> tuningAttachments;
    // ARTICULATION: twelve TalkBox, twelve NuVo, and each engine's Fricative Source.
    std::array<LedFader, 24> artControls;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 24> artAttachments;
    std::array<std::unique_ptr<ChoiceBox>, 2> artSource;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>, 2> artSourceAttachments;
    // NuWah: Sens, Sweep, Mouth, Resonance, Wet, Dry on the main row; Attack,
    // Release, Smoothing, Size and three switches on its TUNING tab.
    std::array<LedFader, 10> wahControls;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 10> wahAttachments;
    juce::ToggleButton manualToggle { "MANUAL" }, reverseToggle { "REVERSE" }, naturalToggle { "NATURAL" };
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>, 3> wahSwitchAttachments;
    std::unique_ptr<ChoiceBox> orderChoice;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> orderAttachment;
    juce::ToggleButton unvoicedToggle { "UNVOICED" }, retroToggle { "RETRO" }, bypassToggle { "BYPASS" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> unvoicedAttachment, retroAttachment, bypassAttachment;

    juce::TextButton talkBoxButton { "TALKBOX" }, nuVoButton { "NUVO" }, nuWahButton { "NUWAH" };
    juce::TextButton moreButton { "MORE" };
    juce::TextButton programButton { "PROGRAM" };
    juce::ComboBox presetChoice;
    juce::TextButton prevPreset { "<" }, nextPreset { ">" };
    std::array<juce::TextButton, 3> bankTabs;
    std::array<juce::TextButton, 6> tiles;
    juce::TextButton savePreset { "SAVE" }, openPreset { "LOAD" };
    juce::TextButton toneTab { "TONE" }, advButton { "TUNING" }, artButton { "ARTICULATION" };
    juce::TextButton resetTone { "RESET" }, resetTuning { "RESET" }, resetWah { "RESET" }, resetArticulation { "RESET" };
    juce::Label artNote, presetMessage;

    lpcvis::VoiceScope scope;
    LevelMeters meters;
    lpcvis::HiddenUnlock logo;
    VisualLabPanel visualLab;

    lpcvis::VisualSettings visuals;
    lpcvis::EnergyFollower follower;
    lpcvis::VisualTuning lastLive;
    float lastLedOpacity = -1.f, lastVuOpacity = -1.f;
    bool visualsDirty = false, lastBypass = false;
    LPCVoiceLabProcessor::VoiceMode lastMode = LPCVoiceLabProcessor::VoiceMode::talkBox;
    juce::Array<LPCVoiceLabProcessor::VoiceMode> userModes;

    bool expanded = false;
    Tab tab = Tab::tone;
    int browseBank = 0;
    juce::Array<juce::File> userPresets;
    struct Tile { juce::String name, kind; int factory = -1; juce::File file; };
    std::array<Tile, 6> tileContent;
    std::unique_ptr<juce::FileChooser> presetChooser;
    int presetIndex = -1;
    juce::File currentPresetFile;

    juce::Image background;
    float backgroundScale = 0.f;
    juce::Image aluminium;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LPCVoiceLabEditor)
};

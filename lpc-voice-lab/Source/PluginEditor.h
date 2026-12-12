#pragma once

#include "PluginProcessor.h"
#include "VisualEngine.h"
#include "VoiceScope.h"

#include <array>
#include <map>
#include <memory>

//==============================================================================
// Alpha 0.7.1 look: black chassis with the visualiser as the main plugin, cyan
// 8-segment readouts, purple accents, and an aluminium drawer (MORE) holding one
// black bay with presets, switches and every fader. Every parameter control
// keeps its ID, range and attachment from Alpha 0.6.1.
class RetroLook final : public juce::LookAndFeel_V4
{
public:
    RetroLook();

    juce::Font legend (float size) const;
    juce::Font mono (float size) const;

    // LED state shared by every fader (rendering only).
    void setLedState (const lpcvis::Palette&, float segment, float bloomIntensity, float bloomRadius, float bloomOpacity);
    void setDimmed (bool d) noexcept { dimmed = d; }
    bool isDimmed() const noexcept { return dimmed; }
    const lpcvis::Palette& palette() const noexcept { return *pal; }

    juce::Slider::SliderLayout getSliderLayout (juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getPopupMenuFont() override { return legend (16.0f); }

    void drawLedRun (juce::Graphics&, juce::Rectangle<float> first, int count, juce::Point<float> step);

    // Segmented option row: caption, then one cell per option.
    void drawSegmented (juce::Graphics&, juce::Rectangle<int>, const juce::String& caption,
                        const juce::StringArray& options, int selected, int hovered);
    int segmentAt (juce::Rectangle<int>, const juce::String& caption, const juce::StringArray& options, float x);
    int segmentedWidth (const juce::String& caption, const juce::StringArray& options);

    juce::Typeface::Ptr oswald;

private:
    const lpcvis::Palette* pal = &lpcvis::palettes()[0];
    float ledSegment = 1.f, ledIntensity = 1.f, ledRadius = 1.f, ledOpacity = 1.f;
    bool dimmed = false;
    std::map<std::tuple<int, int, int, int>, lpcvis::LedGlow> glows;
};

//==============================================================================
// 8-segment digits: renders text (digits, '-', '.', ' ') right-aligned into
// a fixed number of cells; unlit segments stay faintly visible.
namespace sevenseg
{
    void draw (juce::Graphics&, juce::Rectangle<float> area, const juce::String& text, int cells,
               juce::Colour on, juce::Colour off, bool glow);
    juce::String digitsOf (const juce::String& readout);   // "+3.0 dB" -> "3.0"
}

//==============================================================================
// Main readout: a parameter slider drawn as a dark cell with caption, 4-digit
// 8-segment value, unit, and ◂ ▸ steppers. Drag vertically or scroll to change,
// double-click for the default.
class SegReadout final : public juce::Slider
{
public:
    explicit SegReadout (RetroLook& l) : look (l)
    {
        setSliderStyle (juce::Slider::RotaryVerticalDrag);
        setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        setMouseDragSensitivity (240);
        setRepaintsOnMouseActivity (true);
    }
    juce::String caption, unit;
    double step = 1.0;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void stepBy (int direction);

private:
    juce::Rectangle<float> stepperArea (bool right) const;
    RetroLook& look;
    bool stepping = false;
    juce::Image cache;
    juce::String cacheKey;
};

//==============================================================================
// Thin 16-segment fader with its name rotated underneath. Clicking it (or its
// name) makes it the SELECTED readout.
class LedFader final : public juce::Slider
{
public:
    std::function<void (LedFader&)> onPick;
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (onPick) onPick (*this);
        if (e.position.y <= (float) (int) getProperties().getWithDefault ("columnH", 102))
            juce::Slider::mouseDown (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.mouseDownPosition.y <= (float) (int) getProperties().getWithDefault ("columnH", 102))
            juce::Slider::mouseDrag (e);
    }
};

//==============================================================================
// OFF / ON segmented switch for a ToggleButton: clicking the lit option does
// nothing, clicking the other one toggles (so the ButtonAttachment is unchanged).
class SegToggle final : public juce::ToggleButton
{
public:
    using juce::ToggleButton::ToggleButton;
    std::function<int (float)> optionAt;
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int option = optionAt ? optionAt (e.position.x) : -1;
        ignore = option < 0 || option == (getToggleState() ? 1 : 0);
        if (! ignore) juce::ToggleButton::mouseDown (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (! ignore) juce::ToggleButton::mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! ignore) juce::ToggleButton::mouseUp (e);
        ignore = false;
    }

private:
    bool ignore = false;
};

//==============================================================================
// Order and Fricative Source: a ComboBox (so the APVTS ComboBoxAttachment and
// host automation behave as before) drawn as a segmented option row.
class ChoiceBox final : public juce::ComboBox
{
public:
    explicit ChoiceBox (RetroLook& l) : look (l) {}
    juce::StringArray shortNames;   // drawn labels; item texts stay the full names
    juce::String caption;
    int preferredWidth();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override {}
    void mouseDrag (const juce::MouseEvent&) override {}

private:
    juce::StringArray labels() const;
    RetroLook& look;
};

//==============================================================================
// SELECTED row: name of the last touched fader and its value in 8 segments.
class SelectedReadout final : public juce::Component
{
public:
    explicit SelectedReadout (RetroLook& l) : look (l) { setInterceptsMouseClicks (false, false); }
    void show (juce::Slider*);
    void refresh();
    juce::Slider* current() const noexcept { return slider; }
    void paint (juce::Graphics&) override;

private:
    RetroLook& look;
    juce::Component::SafePointer<juce::Slider> slider;
    juce::String shownText;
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
    static constexpr int kWidth = 960, kSimpleHeight = 600, kMainExpanded = 540, kExpandedHeight = 977;

    explicit LPCVoiceLabEditor (LPCVoiceLabProcessor&);
    ~LPCVoiceLabEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    // Test / benchmark access.
    lpcvis::VoiceScope& visualiser() noexcept { return scope; }
    void setVisualSettings (const lpcvis::VisualSettings&, bool save = false);
    const lpcvis::VisualSettings& visualSettings() const noexcept { return visuals; }
    void openVisualLab() { setVisualLabOpen (true); }
    bool isExpanded() const noexcept { return expanded; }

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void refreshVoiceModeDisplay();
    void setExpanded (bool);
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
    void resetAll();
    void applyVisuals (const lpcvis::VisualTuning& live, float ledOpacity);
    void reactiveFrame (double seconds);
    void setVisualLabOpen (bool);
    void setupFader (LedFader&, const juce::String& id, const juce::String& caption);
    void setupReadout (SegReadout&, const juce::String& id, const juce::String& caption, const juce::String& unit, double step);
    void pick (juce::Slider&);
    void repaintLeds();
    void rebuildBackground (float scale);
    void repaintFrame();
    void applyLook();
    bool showGlare() const noexcept { return visuals.glare && ! visuals.eco; }
    int mainHeight() const noexcept { return expanded ? kMainExpanded : kSimpleHeight; }
    juce::Rectangle<int> bayBounds() const noexcept;

    LPCVoiceLabProcessor& processor;
    RetroLook skin;

    // Main readouts: Mic In, Carrier, Quality, Wet, Dry, Output (Wet and Dry
    // stay as hidden parameters), then the four TONE faders Fricative, Low End,
    // Grit, Bandwidth.
    std::array<std::unique_ptr<SegReadout>, 6> readouts;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 6> readoutAttachments;
    std::array<LedFader, 4> toneControls;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 4> toneAttachments;
    // TUNING: nine NuVo controls then eight TalkBox controls.
    std::array<LedFader, 17> tuningControls;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 17> tuningAttachments;
    // ARTICULATION: twelve TalkBox, twelve NuVo, and each engine's Fricative Source.
    std::array<LedFader, 24> artControls;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 24> artAttachments;
    std::array<std::unique_ptr<ChoiceBox>, 2> artSource;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>, 2> artSourceAttachments;
    // NuWah: Sens, Sweep, Mouth, Resonance as main readouts (Wet / Dry hidden);
    // Attack, Release, Smoothing, Size as faders, three switches.
    std::array<std::unique_ptr<SegReadout>, 6> wahReadouts;
    std::array<LedFader, 4> wahFaders;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 10> wahAttachments;
    SegToggle manualToggle { "MANUAL" }, reverseToggle { "REVERSE" }, naturalToggle { "NATURAL" };
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>, 3> wahSwitchAttachments;
    std::unique_ptr<ChoiceBox> orderChoice;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> orderAttachment;
    SegToggle unvoicedToggle { "UNVOICED" }, retroToggle { "RETRO" };
    juce::ToggleButton bypassToggle { "BYPASS" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> unvoicedAttachment, retroAttachment, bypassAttachment;

    juce::TextButton talkBoxButton { "TALKBOX" }, nuVoButton { "NUVO" }, nuWahButton { "NUWAH" };
    juce::TextButton moreButton { "MORE" };
    juce::TextButton ecoButton { "ECO" }, glareButton { "GLARE" };
    juce::TextButton programButton { "PROGRAM" };
    juce::ComboBox presetChoice;
    juce::TextButton prevPreset { "<" }, nextPreset { ">" };
    std::array<juce::TextButton, 3> bankTabs;
    std::array<juce::TextButton, 6> tiles;
    juce::TextButton savePreset { "SAVE" }, openPreset { "LOAD" }, resetAllButton { "RESET ALL" };
    // Per-section resets: not shown (RESET ALL calls them), kept so each reset
    // stays individually testable.
    juce::TextButton resetTone { "RESET" }, resetTuning { "RESET" }, resetWah { "RESET" }, resetArticulation { "RESET" };
    juce::Label presetMessage;
    SelectedReadout selectedReadout;

    lpcvis::VoiceScope scope;
    lpcvis::HiddenUnlock logo;
    VisualLabPanel visualLab;

    lpcvis::VisualSettings visuals;
    lpcvis::EnergyFollower follower;
    lpcvis::VisualTuning lastLive;
    float lastLedOpacity = -1.f, spill = 0.6f, shownSpill = -1.f;
    bool visualsDirty = false, lastBypass = false;
    LPCVoiceLabProcessor::VoiceMode lastMode = LPCVoiceLabProcessor::VoiceMode::talkBox;
    juce::Array<LPCVoiceLabProcessor::VoiceMode> userModes;

    bool expanded = false;
    int browseBank = 0;
    juce::Array<juce::File> userPresets;
    struct Tile { juce::String name, kind; int factory = -1; juce::File file; };
    std::array<Tile, 6> tileContent;
    std::unique_ptr<juce::FileChooser> presetChooser;
    int presetIndex = -1;
    juce::File currentPresetFile;

    // Cached at physical pixel scale: static chassis / drawer, glass glare
    // (drawn over children), screen glow spilling onto the aluminium (faded
    // with the reactive energy).
    juce::Image background, glare, spillImage;
    float backgroundScale = 0.f;
    juce::Image aluminium;
    struct Group { juce::String title; juce::Rectangle<int> area; };
    std::vector<Group> groups;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LPCVoiceLabEditor)
};

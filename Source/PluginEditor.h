#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

// Логотип: золотая надпись со свечением, с неё слетают частицы
class LogoComponent : public juce::Component, private juce::Timer
{
public:
    LogoComponent() { startTimerHz (30); }
    ~LogoComponent() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct P { float x, y, vx, vy; int life, max; float r; };
    void timerCallback() override;
    juce::Image base, sprite;
    std::vector<juce::Point<float>> pts;
    std::vector<P> parts;
    juce::Random rnd;
    float flicker = 1.0f;
    double t0 = juce::Time::getMillisecondCounterHiRes();
};

// Сцена (ночной собор): четыре группы хора, певец и микрофон двигаются мышью / пальцем.
//   влево-вправо -> панорама;  вперёд-назад -> дальность (громкость, "воздух", предзадержка, реверберация)
//   колесо мыши -> громкость группы;  двойной клик -> вернуть группу на место;  тап по певцу -> LEAD вкл/выкл
class StageComponent : public juce::Component, private juce::Timer
{
public:
    explicit StageComponent (ChoirStageProcessor&);
    ~StageComponent() override { stopTimer(); }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hover = -1; }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    static juce::Colour groupColour (int g);

private:
    struct Geo { float px, py, sc, w, h; };
    enum class Drag { none, group, lead, mic };

    float param (const juce::String& id) const { return *proc.apvts.getRawParameterValue (id); }
    void setParam (const juce::String& id, float v);
    Geo geo (int g) const;
    Geo leadGeo() const;
    Geo micGeo() const;
    static int rowsOf (int n) { return n >= 5 ? 3 : (n >= 2 ? 2 : 1); }
    struct FigBase { float cx, by; int row, k; };
    FigBase figBase (int idx, const Geo&) const;
    int hit (juce::Point<float> p) const;
    float groupDist (int g) const;
    float leadDist() const;
    juce::Point<float> toLogical (juce::Point<float> p) const;
    void toggleLead();
    void figure (juce::Graphics&, float cx, float by, float w, float h, juce::Colour, float a, int seed) const;
    void timerCallback() override;

    ChoirStageProcessor& proc;
    Drag dragMode = Drag::none;
    int dragging = -1, hover = -1;
    bool leadMoved = false;
    juce::Point<float> leadStart;
    float lev[4] = { 0, 0, 0, 0 }, met[2] = { 0, 0 };
};

class ChoirLookAndFeel : public juce::LookAndFeel_V4
{
public:
    ChoirLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
};

class ChoirStageEditor : public juce::AudioProcessorEditor
{
public:
    explicit ChoirStageEditor (ChoirStageProcessor&);
    ~ChoirStageEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };
    void addKnob (Knob&, const juce::String& text, const juce::String& paramId);
    void applyLayout (int index);

    ChoirStageProcessor& proc;
    ChoirLookAndFeel laf;
    LogoComponent logo;
    StageComponent stage;
    Knob kVoices, kVariety, kHMix, kSpread, kVibrato, kRev, kSize, kMix, kOut;

    juce::ToggleButton leadBtn { "LEAD" }, choirBtn { "CHOIR" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> leadAtt, choirAtt;
    juce::ComboBox harmonyBox, layoutBox;
    juce::Label harmonyLabel, layoutLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> harmonyAtt;

    juce::Slider levelSlider[choir::kGroups];
    juce::Label levelLabel[choir::kGroups];
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> levelAtt[choir::kGroups];

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChoirStageEditor)
};

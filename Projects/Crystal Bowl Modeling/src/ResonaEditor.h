#pragma once

#include "EffectsPanel.h"
#include "ResonaControls.h"
#include "StandaloneChrome.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace crystal::ui {
class BowlStage final : public juce::Component, public juce::SettableTooltipClient {
public:
    BowlStage(SeriesLook& theme, juce::MidiKeyboardState& state, std::atomic<float>& rubModOut)
        : look(theme), keyboard(state), rubMod(rubModOut)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    ~BowlStage() override { release(); }

    void setLevel(float peak, float deltaOrbit)
    {
        bool dirty = false;
        if (level != peak) {
            level = peak;
            dirty = true;
        }
        if (peak > 0.002f && deltaOrbit != 0.f) {
            orbitPhase += deltaOrbit;
            if (orbitPhase >= juce::MathConstants<float>::twoPi)
                orbitPhase -= juce::MathConstants<float>::twoPi;
            dirty = true;
        }
        if (held && rubIntensity > 0.f) {
            rubIntensity = std::max(0.f, rubIntensity * 0.90f);
            rubMod.store(rubIntensity, std::memory_order_relaxed);
        }
        if (dirty)
            repaint();
    }

    void setAuditionNote(int midiNote)
    {
        const int clamped = std::clamp(midiNote, 24, 96);
        if (clamped != auditionNote) {
            auditionNote = clamped;
            repaint();
        }
    }

    int currentAuditionNote() const noexcept { return auditionNote; }

    void paint(juce::Graphics& g) override
    {
        const auto energy = std::clamp(std::sqrt(level) * 1.9f, 0.f, 1.f);
        g.setColour(look.line);
        g.drawEllipse(59.f, 20.f, 412.f, 412.f, 1.f);
        g.addTransform(juce::AffineTransform::scale(1.24f).translated(-63.6f, 47.f));
        const float cx = 265.f, cy = 116.f;
        const juce::Rectangle<float> rim(cx - 124.f, cy - 43.f, 248.f, 86.f);
        const juce::Rectangle<float> base(cx - 81.f, cy + 69.f, 162.f, 38.f);

        g.setColour(look.line);
        g.drawVerticalLine(int(cx), 48.f, 68.f);
        for (int i = 0; i < 4; ++i) {
            g.setColour(look.secondary.withAlpha(.08f + energy * (.26f - i * .05f)));
            g.drawEllipse(rim.expanded(10.f + i * 9.f, 7.f + i * 5.f), 1.f);
        }

        juce::Path body;
        body.startNewSubPath(rim.getX(), cy);
        body.cubicTo(cx - 121.f, cy + 45.f, cx - 104.f, cy + 74.f, base.getX(), base.getCentreY());
        body.cubicTo(cx - 59.f, cy + 114.f, cx + 59.f, cy + 114.f, base.getRight(), base.getCentreY());
        body.cubicTo(cx + 104.f, cy + 74.f, cx + 121.f, cy + 45.f, rim.getRight(), cy);
        body.closeSubPath();
        g.setColour(look.secondary.withAlpha(.11f + .16f * energy));
        g.fillPath(body);
        g.setColour(look.secondary.withAlpha(.62f));
        g.strokePath(body, juce::PathStrokeType(1.1f));
        g.drawEllipse(base, 1.f);
        g.setColour(look.bg);
        g.fillEllipse(rim);
        g.setColour(look.accent.withAlpha(isMouseOver() || held ? 1.f : .72f));
        g.drawEllipse(rim, 1.6f);
        g.drawEllipse(rim.reduced(7.f, 4.f), .7f);

        // Stable sand positions converge on a gently rotating nodal pattern as output rises.
        juce::Random grains(602);
        for (int i = 0; i < 450; ++i) {
            const auto angle = grains.nextFloat() * juce::MathConstants<float>::twoPi;
            const auto radius = std::sqrt(grains.nextFloat());
            const auto ring = .63f + .23f * std::cos(4.f * (angle - orbitPhase));
            const auto r = radius + (ring - radius) * energy * .85f;
            g.setColour(look.dim.interpolatedWith(look.accent, energy).withAlpha(.24f + grains.nextFloat() * .37f));
            g.fillEllipse(cx + std::cos(angle) * r * 115.f, cy + std::sin(angle) * r * 37.f, 1.2f, 1.2f);
        }

        g.setColour(look.dim);
        g.setFont(juce::FontOptions(12.f));
        const auto noteName = juce::MidiMessage::getMidiNoteName(auditionNote, true, true, 4);
        g.drawText(noteName, 240, 222, 50, 22, juce::Justification::centred);
    }

    bool hitTest(int x, int y) override
    {
        const auto delta = juce::Point<float>(float(x - 265), float(y - 226));
        return delta.getDistanceSquaredFromOrigin() <= 206.f * 206.f;
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (!event.mods.isLeftButtonDown() || held)
            return;
        held = true;
        activeNote = auditionNote;
        lastDragPos = event.position;
        rubIntensity = 0.f;
        rubMod.store(0.f, std::memory_order_relaxed);
        keyboard.noteOn(16, activeNote, .75f);
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (!held)
            return;
        const float dist = event.position.getDistanceFrom(lastDragPos);
        lastDragPos = event.position;
        const float speed = std::clamp(dist / 22.f, 0.f, 1.f);
        rubIntensity = std::clamp(rubIntensity * 0.72f + speed * 0.45f, 0.f, 1.f);
        rubMod.store(rubIntensity, std::memory_order_relaxed);
    }
    void mouseUp(const juce::MouseEvent&) override { release(); repaint(); }
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void visibilityChanged() override { if (!isShowing()) release(); }

private:
    void release()
    {
        if (held) {
            held = false;
            rubIntensity = 0.f;
            rubMod.store(0.f, std::memory_order_relaxed);
            keyboard.noteOff(16, activeNote, 0.f);
        }
    }

    SeriesLook& look;
    juce::MidiKeyboardState& keyboard;
    std::atomic<float>& rubMod;
    float level = 0.f;
    float orbitPhase = 0.f;
    float rubIntensity = 0.f;
    int auditionNote = 60;
    int activeNote = 60;
    juce::Point<float> lastDragPos{};
    bool held = false;
};

class ResonaKeyboard final : public juce::MidiKeyboardComponent {
public:
    explicit ResonaKeyboard(juce::MidiKeyboardState& state) : MidiKeyboardComponent(state, horizontalKeyboard) {}
    void setArticulation(int slot) { active = slot; repaint(); }

private:
    void drawSwitch(int note, juce::Graphics& g, juce::Rectangle<float> area)
    {
        const auto slot = controls::articulationForKey(note);
        if (slot < 0) return;
        g.setColour(juce::Colour(slot == active ? 0xffd6c49a : 0xff5299bd).withAlpha(.78f));
        g.fillRect(area.reduced(1.f, 0.f));
        g.setColour(juce::Colours::black);
        g.setFont(11.f);
        g.drawText(juce::String(slot + 1), area.toNearestInt(), juce::Justification::centred);
    }
    void drawWhiteNote(int n, juce::Graphics& g, juce::Rectangle<float> a, bool down, bool over, juce::Colour line, juce::Colour text) override
    { MidiKeyboardComponent::drawWhiteNote(n, g, a, down, over, line, text); drawSwitch(n, g, a); }
    void drawBlackNote(int n, juce::Graphics& g, juce::Rectangle<float> a, bool down, bool over, juce::Colour colour) override
    { MidiKeyboardComponent::drawBlackNote(n, g, a, down, over, colour); drawSwitch(n, g, a); }
    int active = 0;
};

class WindowDragArea final : public juce::Component {
    juce::ComponentDragger dragger;
    juce::Component::SafePointer<juce::Component> target;
public:
    void mouseDown(const juce::MouseEvent& event) override
    {
        target = getTopLevelComponent();
        dragger.startDraggingComponent(target.getComponent(), event);
    }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (auto* window = target.getComponent())
            dragger.dragComponent(window, event, nullptr);
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { if (onDoubleClick) onDoubleClick(); }
    std::function<void()> onDoubleClick;
};

class SettingsWindow final : public juce::DocumentWindow {
public:
    SettingsWindow(std::unique_ptr<juce::Component> content, SeriesLook& look, juce::Component* owner)
        : DocumentWindow("Audio / MIDI", look.bg, closeButton)
    {
        setUsingNativeTitleBar(false);
        setLookAndFeel(&look);
        setTitleBarHeight(38);
        setContentOwned(content.release(), true);
        setResizable(true, true);
        setResizeLimits(560, 440, 1200, 1000);
        centreAroundComponent(owner, 640, 620);
        setName("standaloneSettingsWindow");
    }
    ~SettingsWindow() override { clearContentComponent(); setLookAndFeel(nullptr); }
    void closeButtonPressed() override { setVisible(false); }
};

class ResonaEditor final : public juce::AudioProcessorEditor, public StandaloneChrome, private juce::Timer, private juce::ListBoxModel {
public:
    using State = juce::AudioProcessorValueTreeState;

    ResonaEditor(juce::AudioProcessor& processor, State& state,
                 juce::MidiKeyboardState& keyboard, std::atomic<float>& output,
                 std::atomic<int>& activeNote, std::atomic<float>& uiRubMod,
                 std::function<float()> readReduction, std::function<void()> clearFx)
        : AudioProcessorEditor(processor), stage(look, keyboard, uiRubMod),
          brightness(state, {"brightness", "Excitation brightness", 0, 1, .5f, 1, ""}, look),
          decay(state, {"decay", "Decay", .35f, 2, 1, 1, "x"}, look),
          damping(state, {"damping", "Damp", 0, 1, 0, 1, ""}, look),
          width(state, {"width", "Stereo width", 0, 1, 1, 1, ""}, look),
          delaySend(state, "delaySend", look, true), reverbSend(state, "reverbSend", look, true),
          envPower("Envelope", look), delayPower("Delay", look), reverbPower("Reverb", look),
          effectsPanel(state, look), keys(keyboard),
          meterSource(output), lastNoteSource(activeNote), parameters(state),
          articulationChoice(*state.getParameter("articulation"), [this](float value) {
              const auto row = value >= .5f ? 1 : 0;
              articulation.setSelectedId(row + 1, juce::dontSendNotification);
              const juce::ScopedValueSetter<bool> updating(syncing, true);
              arts.selectRow(row);
              keys.setArticulation(row);
              updateStageTooltip(row == 1);
          }, nullptr)
    {
        look.theme(false);
        setLookAndFeel(&look);
        for (auto* child : std::initializer_list<juce::Component*>{&stage, &articulation, &arts, &tuning, &brightness,
             &decay, &damping, &width, &envPower, &delaySend, &reverbSend, &delayPower, &reverbPower, &fx,
             &volume, &keys, &keyboardLeft, &keyboardFit, &keyboardRight, &detail})
            addAndMakeVisible(child);
        addChildComponent(effectsPanel);
        effectsPanel.readReduction = std::move(readReduction);
        effectsPanel.onInitialise = std::move(clearFx);
        effectsPanel.onClose = [this] { effectsPanel.setVisible(false); fx.setToggleState(false, juce::dontSendNotification); };
        fx.setComponentID("effectsToggle");
        fx.setClickingTogglesState(true);
        fx.setTooltip("Open the effects channel strip");
        fx.onClick = [this] {
            effectsPanel.setVisible(fx.getToggleState());
            if (effectsPanel.isVisible()) {
                effectsPanel.toFront(false);
                effectsPanel.grabKeyboardFocus();
            }
        };
        powerAttachments[0] = std::make_unique<State::ButtonAttachment>(state, "envEnabled", envPower);
        powerAttachments[1] = std::make_unique<State::ButtonAttachment>(state, "delayEnabled", delayPower);
        powerAttachments[2] = std::make_unique<State::ButtonAttachment>(state, "reverbEnabled", reverbPower);

        articulation.setComponentID("articulationSelector");
        articulation.setName("Articulation");
        articulation.addItemList({controls::articulationNames[0], controls::articulationNames[1]}, 1);
        articulation.onChange = [this] {
            if (articulation.getSelectedId() > 0)
                articulationChoice.setValueAsCompleteGesture(float(articulation.getSelectedId() - 1));
        };
        arts.setComponentID("articulationList");
        arts.setRowHeight(29);
        arts.setOutlineThickness(0);
        articulationChoice.sendInitialUpdate();
        tuning.setName("Pitch Reference");
        tuning.setComponentID("pitchReference");
        tuning.addItemList({controls::pitchNames[0], controls::pitchNames[1]}, 1);
        tuning.setTooltip("Standard A440 aligns notes to MIDI pitch. Bowl Tuning retains each bowl's native pitch offsets.");
        tuningAttachment = std::make_unique<State::ComboBoxAttachment>(state, "tuning", tuning);
        brightness.slider.setTooltip("Shapes the high partials of new notes and the noise of mallet strikes.");
        width.slider.setTooltip("Sets the stereo spread of paired bowl resonances.");
        for (auto* control : {&brightness, &damping, &width}) {
            control->slider.textFromValueFunction = [](double value) { return juce::String(value * 100., 0) + " %"; };
            control->slider.valueFromTextFunction = [](const juce::String& value) { return value.getDoubleValue() * .01; };
            control->slider.updateText();
        }
        volume.setName("Output");
        volume.setSliderStyle(juce::Slider::LinearHorizontal);
        volume.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 24);
        gainAttachment = std::make_unique<State::SliderAttachment>(state, "gain", volume);
        volume.setNumDecimalPlacesToDisplay(2);
        volume.setDoubleClickReturnValue(true, .8);

        keys.setComponentID("instrumentKeyboard");
        keys.setOctaveForMiddleC(4);
        keys.setScrollButtonsVisible(false);
        keys.setVelocity(89.f / 127.f, false);
        keys.setColour(juce::MidiKeyboardComponent::whiteNoteColourId, look.dim.darker(.45f));
        keys.setColour(juce::MidiKeyboardComponent::blackNoteColourId, look.bg.darker(.5f));
        keys.setColour(juce::MidiKeyboardComponent::keySeparatorLineColourId, look.bg.darker(.6f));
        keys.setColour(juce::MidiKeyboardComponent::textLabelColourId, look.ink);
        keys.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, look.accent.withAlpha(.8f));
        keyboardLeft.setTooltip("Show one octave lower (does not transpose sound)");
        keyboardRight.setTooltip("Show one octave higher (does not transpose sound)");
        keyboardFit.setTooltip("Show the keyswitches and default playing range");
        keyboardLeft.onClick = [this] { moveKeyboard(-12); };
        keyboardRight.onClick = [this] { moveKeyboard(12); };
        keyboardFit.onClick = [this] { viewLow = controls::defaultViewLow; viewHigh = controls::defaultViewHigh; layoutKeyboard(); };
        detail.setFont(juce::FontOptions(11.f));
        setResizable(true, false);
        setResizeLimits(800, 512, 2400, 1536);
        setSize(1000, 640);
        sendLookAndFeelChange();
        timerCallback();
        startTimerHz(30);
    }

    ~ResonaEditor() override { stopTimer(); settingsWindow.reset(); setLookAndFeel(nullptr); }

    void embedStandaloneChrome(std::unique_ptr<juce::Component> audioSettings,
        std::function<void()> minimise, std::function<void()> maximise, std::function<void()> close,
        std::function<bool()> isMaximised) override
    {
        standaloneChrome = true;
        settingsWindow = std::make_unique<SettingsWindow>(std::move(audioSettings), look, this);
        for (auto* child : std::initializer_list<juce::Component*>{&settings, &minimiseButton, &maximiseButton, &closeButton, &windowDrag})
            addAndMakeVisible(child);
        settings.setComponentID("standaloneSettings");
        maximiseButton.setComponentID("standaloneMaximise");
        settings.setTooltip("Audio and MIDI settings");
        settings.onClick = [this] {
            settingsWindow->setVisible(true);
            settingsWindow->centreAroundComponent(this, settingsWindow->getWidth(), settingsWindow->getHeight());
            settingsWindow->toFront(true);
        };
        minimiseButton.onClick = std::move(minimise);
        windowDrag.onDoubleClick = maximise;
        maximiseButton.onClick = [this, maximise = std::move(maximise)] {
            maximise();
            if (maximisedState) maximiseButton.setRestoring(maximisedState());
        };
        closeButton.onClick = std::move(close);
        maximisedState = std::move(isMaximised);
        settings.setBounds(12, 8, 96, 28);
        resized();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(look.bg);
        g.addTransform(designTransform());
        g.setColour(look.panel);
        g.fillRect(0, 60, 250, 480);
        g.fillRect(780, 60, 220, 480);
        g.setColour(look.line);
        g.drawHorizontalLine(59, 0, 1000);
        g.drawHorizontalLine(539, 0, 1000);
        g.drawVerticalLine(250, 60, 540);
        g.drawVerticalLine(780, 60, 540);
        text(g, "SONFORM: Resona", 125, 12, 250, 26, 17, look.accent);
        text(g, "VERSION " JucePlugin_VersionString, 125, 37, 210, 15, 10, look.dim);
        text(g, "OUTPUT", 797, 11, 90, 18, 11, look.dim);
        g.setColour(look.line);
        g.fillRect(797, 34, 180, 5);
        g.setColour(look.accent);
        g.fillRect(797, 34, int(180 * std::clamp(peak, 0.f, 1.f)), 5);
        text(g, "EXCITATION", 20, 76, 210, 28, 18, look.ink);
        text(g, "ARTICULATION", 20, 110, 210, 22, 10, look.dim);
        text(g, "PITCH REFERENCE", 20, 251, 210, 22, 10, look.dim);
        text(g, "SOUND", 800, 76, 180, 28, 18, look.ink);
        text(g, "ENVELOPE", 800, 116, 145, 22, 11, look.dim);
        g.setColour(look.line);
        g.drawHorizontalLine(284, 800, 980);
        g.drawHorizontalLine(434, 800, 980);
        text(g, "EFFECTS", 800, 287, 100, 22, 11, look.dim);
        text(g, "OUTPUT", 800, 440, 180, 20, 11, look.dim);
        text(g, "PLAYABLE SURFACE", 266, 508, 498, 20, 11, look.dim, juce::Justification::centred);
    }

    void resized() override
    {
        stage.setBounds(250, 60, 530, 480);
        articulation.setBounds(20, 136, 210, 29);
        arts.setBounds(20, 174, 210, 58);
        tuning.setBounds(20, 275, 210, 29);
        brightness.setBounds(20, 327, 210, 42);
        envPower.setBounds(952, 112, 28, 28);
        decay.setBounds(798, 145, 184, 42);
        damping.setBounds(798, 191, 184, 42);
        width.setBounds(798, 237, 184, 42);
        fx.setBounds(912, 288, 68, 24);
        delayPower.setBounds(828, 309, 28, 28);
        reverbPower.setBounds(922, 309, 28, 28);
        delaySend.setBounds(798, 338, 88, 94);
        reverbSend.setBounds(892, 338, 88, 94);
        volume.setBounds(798, 461, 184, 28);
        effectsPanel.setBounds(12, 60, 768, 480);
        keyboardLeft.setBounds(20, 550, 30, 18);
        keyboardFit.setBounds(20, 570, 30, 18);
        keyboardRight.setBounds(20, 590, 30, 18);
        keys.setBounds(56, 550, 924, 58);
        detail.setBounds(20, 613, 960, 22);
        if (standaloneChrome) {
            minimiseButton.setBounds(904, 5, 23, 24);
            maximiseButton.setBounds(929, 5, 23, 24);
            closeButton.setBounds(954, 5, 23, 24);
            windowDrag.setBounds(112, 0, 780, 59);
        }
        const auto transform = designTransform();
        for (auto* child : getChildren())
            child->setTransform(transform);
        layoutKeyboard();
    }

private:
    juce::AffineTransform designTransform() const
    {
        const auto scale = std::min(getWidth() / 1000.f, getHeight() / 640.f);
        return juce::AffineTransform::scale(scale).translated((getWidth() - 1000 * scale) * .5f, (getHeight() - 640 * scale) * .5f);
    }

    void text(juce::Graphics& g, const juce::String& value, int x, int y, int w, int h,
              float size, juce::Colour colour, juce::Justification align = juce::Justification::centredLeft)
    {
        g.setColour(colour);
        g.setFont(juce::FontOptions("Segoe UI", size, juce::Font::plain));
        g.drawText(value, x, y, w, h, align);
    }

    int getNumRows() override { return int(controls::articulationNames.size()); }
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= getNumRows())
            return;
        if (selected) {
            g.setColour(look.line);
            g.fillRoundedRectangle(0, 0, float(w), float(h - 2), 3.f);
        }
        text(g, controls::articulationNames[size_t(row)], 10, 0, w - 58, h, 13, selected ? look.ink : look.dim);
        const auto note = juce::MidiMessage::getMidiNoteName(controls::keyswitchBase + row, true, true, 4);
        text(g, note, w - 48, 0, 42, h, 11, look.secondary, juce::Justification::centredRight);
    }
    void selectedRowsChanged(int row) override
    {
        if (!syncing && row >= 0 && row < getNumRows())
            articulationChoice.setValueAsCompleteGesture(float(row));
    }

    void moveKeyboard(int delta)
    {
        delta = std::clamp(delta, -viewLow, 127 - viewHigh);
        viewLow += delta;
        viewHigh += delta;
        layoutKeyboard();
    }

    void layoutKeyboard()
    {
        keys.setAvailableRange(viewLow, viewHigh);
        keys.setLowestVisibleKey(viewLow);
        keys.setKeyWidth(1.f);
        float right = 0;
        for (int note = viewLow; note <= viewHigh; ++note)
            right = std::max(right, keys.getRectangleForKey(note).getRight());
        keys.setKeyWidth(float(keys.getWidth()) / std::max(1.f, right));
        keys.setLowestVisibleKey(viewLow);
        keyboardLeft.setEnabled(viewLow > 0);
        keyboardRight.setEnabled(viewHigh < 127);
        updateDetail();
    }

    void updateDetail()
    {
        const auto rate = getAudioProcessor()->getSampleRate();
        if (rate != displayedRate || viewLow != displayedLow || viewHigh != displayedHigh) {
            displayedRate = rate;
            displayedLow = viewLow;
            displayedHigh = viewHigh;
        } else {
            return;
        }
        const auto first = juce::MidiMessage::getMidiNoteName(viewLow, true, true, 4);
        const auto last = juce::MidiMessage::getMidiNoteName(viewHigh, true, true, 4);
        const auto audio = rate > 0. ? juce::String(rate / 1000., 1) + " kHz" : juce::String("Audio idle");
        detail.setText("Crystal Bowls  |  View: " + first + " - " + last + "  |  " + audio, juce::dontSendNotification);
    }

    void updateStageTooltip(bool isRub)
    {
        const auto name = juce::MidiMessage::getMidiNoteName(stage.currentAuditionNote(), true, true, 4);
        stage.setTooltip(isRub ? ("Hold or drag rim to rub " + name) : ("Click to strike " + name));
    }

    void timerCallback() override
    {
        if (maximisedState)
            maximiseButton.setRestoring(maximisedState());
        updateDetail();
        const int latest = lastNoteSource.load(std::memory_order_relaxed);
        if (latest != stage.currentAuditionNote()) {
            stage.setAuditionNote(latest);
            updateStageTooltip(parameters.getRawParameterValue("articulation")->load() > .5f);
        }
        auto next = std::max(meterSource.exchange(0.f, std::memory_order_relaxed), peak * .86f);
        if (next < .0001f) next = 0.f;
        const bool isRub = parameters.getRawParameterValue("articulation")->load() > .5f;
        const float deltaOrbit = isRub ? 0.045f : 0.015f;
        if (next != peak || next > 0.002f) {
            peak = next;
            stage.setLevel(peak, deltaOrbit);
            repaint(juce::Rectangle<float>(797, 34, 180, 5).transformedBy(designTransform()).getSmallestIntegerContainer());
        } else {
            stage.setLevel(0.f, 0.f);
        }
        const auto enabled = [this](const char* id) { return parameters.getRawParameterValue(id)->load() > .5f; };
        decay.setEnabled(enabled("envEnabled"));
        damping.setEnabled(enabled("envEnabled"));
        delaySend.setEnabled(enabled("delayEnabled"));
        reverbSend.setEnabled(enabled("reverbEnabled"));
    }

    SeriesLook look;
    juce::TooltipWindow tooltips{this, 500};
    BowlStage stage;
    juce::ComboBox articulation, tuning;
    juce::ListBox arts{"Articulations", this};
    SoundSlider brightness, decay, damping, width, delaySend, reverbSend;
    PowerButton envPower, delayPower, reverbPower;
    juce::TextButton fx{"FX"};
    EffectsPanel effectsPanel;
    juce::Slider volume;
    juce::TextButton keyboardLeft{"<"}, keyboardFit{"Fit"}, keyboardRight{">"};
    ResonaKeyboard keys;
    juce::Label detail;
    juce::TextButton settings{"Settings"};
    StudioWindowButton minimiseButton{juce::DocumentWindow::minimiseButton}, maximiseButton{juce::DocumentWindow::maximiseButton},
        closeButton{juce::DocumentWindow::closeButton};
    WindowDragArea windowDrag;
    std::unique_ptr<SettingsWindow> settingsWindow;
    std::function<bool()> maximisedState;
    bool standaloneChrome = false;
    std::atomic<float>& meterSource;
    std::atomic<int>& lastNoteSource;
    State& parameters;
    float peak = 0.f;
    double displayedRate = -1.;
    int viewLow = controls::defaultViewLow, viewHigh = controls::defaultViewHigh;
    int displayedLow = -1, displayedHigh = -1;
    bool syncing = false;
    juce::ParameterAttachment articulationChoice;
    std::array<std::unique_ptr<State::ButtonAttachment>, 3> powerAttachments;
    std::unique_ptr<State::ComboBoxAttachment> tuningAttachment;
    std::unique_ptr<State::SliderAttachment> gainAttachment;
};
} // namespace crystal::ui

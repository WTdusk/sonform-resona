#include <juce_audio_utils/juce_audio_utils.h>
#include "../src/StandaloneChrome.h"
#include "../../../shared/frontend/juce/SeriesLook.h"
#include <array>
#include <cmath>
#include <iostream>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace {
juce::RangedAudioParameter& findParameter(juce::AudioProcessor& plugin, const juce::String& id)
{
    for (auto* parameter : plugin.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter); ranged && ranged->paramID == id)
            return *ranged;
    throw std::runtime_error("Missing parameter: " + id.toStdString());
}

void require(bool passed, const char* message)
{
    if (!passed) throw std::runtime_error(message);
}

juce::Component* findComponent(juce::Component& parent, const juce::String& id)
{
    if (parent.getComponentID() == id) return &parent;
    for (auto* child : parent.getChildren())
        if (auto* match = findComponent(*child, id)) return match;
    return nullptr;
}

void saveSnapshot(juce::Component& editor, const juce::File& path)
{
    auto stream = path.createOutputStream();
    require(stream != nullptr && stream->setPosition(0) && stream->truncate().wasOk(), "Cannot write snapshot");
    const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.5f);
    require(juce::PNGImageFormat{}.writeImageToStream(image, *stream), "Snapshot encoding failed");
}
}

int main(int argc, char** argv)
{
    try {
        juce::ScopedJuceInitialiser_GUI gui;
        std::unique_ptr<juce::AudioProcessor> plugin(createPluginFilter());
        const auto set = [&](const char* id, float value) {
            auto& parameter = findParameter(*plugin, id);
            parameter.setValueNotifyingHost(parameter.convertTo0to1(value));
        };
        const auto value = [&](const char* id) {
            auto& parameter = findParameter(*plugin, id);
            return parameter.convertFrom0to1(parameter.getValue());
        };
        for (auto id : {"gainEqEnabled", "eqEnabled", "compressEnabled", "grainEnabled", "delayEnabled", "reverbEnabled"})
            require(value(id) == 0.f, "Effects should default to bypass");

        const auto render = [&](bool wet) {
            set("delayEnabled", float(wet));
            set("delaySync", 0.f);
            set("delaySend", 100.f);
            set("delayFeedback", 0.f);
            set("delayTime", 90.f);
            plugin->prepareToPlay(48000., 256);
            juce::AudioBuffer<float> audio(2, 256);
            juce::MidiBuffer midi;
            std::array<float, 8192> output{};
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, .75f), 0);
            for (int pos = 0; pos < int(output.size()); pos += audio.getNumSamples()) {
                plugin->processBlock(audio, midi);
                std::copy_n(audio.getReadPointer(0), audio.getNumSamples(), output.begin() + pos);
            }
            return output;
        };
        const auto dry = render(false);
        const auto wet = render(true);
        require(std::abs(dry[100]) > .0001f, "Bypassed output should contain the bowl strike");
        for (int i = 0; i < 4320; ++i)
            require(std::abs(wet[size_t(i)]) < .00001f, "Fully wet delay should not leak dry output");
        for (int i = 4320; i < int(wet.size()); ++i)
            require(std::abs(wet[size_t(i)] - dry[size_t(i - 4320)]) < .00005f, "Delay output should match the shifted bowl strike");

        set("delayEnabled", 0.f);
        const auto keyswitchBlock = [&](int initial, int key, bool playNote) {
            set("articulation", float(initial));
            plugin->prepareToPlay(48000., 512);
            juce::AudioBuffer<float> audio(2, 512);
            juce::MidiBuffer midi;
            if (key >= 0) {
                midi.addEvent(juce::MidiMessage::noteOn(1, key, .8f), 8);
                midi.addEvent(juce::MidiMessage::noteOff(1, key), 12);
            }
            if (playNote) midi.addEvent(juce::MidiMessage::noteOn(1, 60, .8f), 16);
            plugin->processBlock(audio, midi);
            std::array<float, 512> samples{};
            std::copy_n(audio.getReadPointer(0), samples.size(), samples.begin());
            return samples;
        };
        const auto silent = keyswitchBlock(0, 13, false);
        require(std::all_of(silent.begin(), silent.end(), [](float s) { return s == 0.f; }), "Keyswitches must not sound");
        const auto strike = keyswitchBlock(0, -1, true);
        const auto rub = keyswitchBlock(1, -1, true);
        require(strike != rub, "Strike and Rub should produce different attacks");
        require(keyswitchBlock(0, 13, true) == rub && keyswitchBlock(1, 12, true) == strike,
                "Keyswitch must select the technique for the next note in the same block");

        // Verify Pitch Bend and 2-byte Channel Pressure MIDI events are processed cleanly.
        {
            set("articulation", 1.f);
            plugin->prepareToPlay(48000., 512);
            juce::AudioBuffer<float> audio(2, 512);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, .8f), 0);
            midi.addEvent(juce::MidiMessage::pitchWheel(1, 16383), 16);
            midi.addEvent(juce::MidiMessage::channelPressureChange(1, 110), 32);
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 96), 48);
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 11, 120), 64);
            plugin->processBlock(audio, midi);
            double energy = 0.0;
            for (int i = 0; i < audio.getNumSamples(); ++i)
                energy += double(audio.getSample(0, i)) * double(audio.getSample(0, i));
            require(std::isfinite(energy) && energy > 0.0, "MIDI expression block failed to render");
            set("articulation", 0.f);
        }

        juce::ValueTree oldPreset("CrystalBowlState");
        juce::ValueTree gain("PARAM");
        gain.setProperty("id", "gain", nullptr);
        gain.setProperty("value", .71, nullptr);
        oldPreset.appendChild(gain, nullptr);
        juce::MemoryBlock saved;
        juce::AudioProcessor::copyXmlToBinary(*oldPreset.createXml(), saved);
        plugin->setStateInformation(saved.getData(), int(saved.getSize()));
        require(value("delayEnabled") == 0.f && std::abs(value("gain") - .71f) < .0001f, "Old presets should restore gain and bypass new effects");
        set("gain", .8f);
        plugin->prepareToPlay(48000., 256);

        std::unique_ptr<juce::AudioProcessorEditor> editor(plugin->createEditorAndMakeActive());
        require(editor != nullptr, "Resona editor could not be created");
        auto* list = dynamic_cast<juce::ListBox*>(findComponent(*editor, "articulationList"));
        require(list && list->getModel() && list->getModel()->getNumRows() == 2, "Missing articulation list");
        juce::Image emptyRow(juce::Image::ARGB, 210, 29, true);
        juce::Graphics rowGraphics(emptyRow);
        list->getModel()->paintListBoxItem(-1, rowGraphics, 210, 29, false);
        list->getModel()->paintListBoxItem(2, rowGraphics, 210, 29, false);
        require(emptyRow.getPixelAt(12, 14).isTransparent(), "Blank articulation rows must not draw");
        auto* pitch = dynamic_cast<juce::ComboBox*>(findComponent(*editor, "pitchReference"));
        require(pitch && pitch->getItemText(0) == "Standard A440" && pitch->getItemText(1) == "Bowl Tuning", "Pitch menu names mismatch");
        auto* fx = dynamic_cast<juce::TextButton*>(findComponent(*editor, "effectsToggle"));
        auto* panel = findComponent(*editor, "effectsPanel");
        require(fx && panel && !panel->isVisible(), "Effects panel should begin closed");
        const auto folder = argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]) : juce::File{};
        if (folder.isDirectory()) saveSnapshot(*editor, folder.getChildFile("resona-interface.png"));
        fx->setToggleState(true, juce::dontSendNotification);
        fx->onClick();
        require(panel->isVisible() && int(panel->getProperties()["effectsModuleCount"]) == 6, "Resona should open the shared six-module rack");
        if (folder.isDirectory()) saveSnapshot(*editor, folder.getChildFile("resona-effects.png"));
        auto* init = dynamic_cast<juce::TextButton*>(findComponent(*panel, "initialiseEffects"));
        require(init != nullptr, "Missing FX initialise button");
        set("delayEnabled", 1.f);
        init->onClick();
        require(value("delayEnabled") == 0.f && std::abs(value("gain") - .8f) < .0001f, "INIT FX must leave output gain alone");
        require(findComponent(*editor, "standaloneSettings") == nullptr, "Hosted editors must not show standalone controls");
        auto* chrome = dynamic_cast<crystal::ui::StandaloneChrome*>(editor.get());
        require(chrome != nullptr, "Standalone chrome hook missing");
        fx->setToggleState(false, juce::dontSendNotification);
        fx->onClick();
        auto settingsContent = std::make_unique<juce::Component>();
        auto* content = settingsContent.get();
        bool maximised = false;
        chrome->embedStandaloneChrome(std::move(settingsContent), [] {}, [&] { maximised = !maximised; }, [] {}, [&] { return maximised; });
        auto* settings = dynamic_cast<juce::TextButton*>(findComponent(*editor, "standaloneSettings"));
        require(settings && content->getParentComponent() != editor.get(), "Settings content must live in its own window");
        settings->onClick();
        auto* settingsWindow = dynamic_cast<juce::DocumentWindow*>(content->getTopLevelComponent());
        require(content->isVisible() && settingsWindow && settingsWindow->isResizable(), "Settings window should open and be resizable");
        settingsWindow->closeButtonPressed();
        require(!settingsWindow->isVisible(), "Closing Settings should hide its independent window");
        auto* maximise = dynamic_cast<StudioWindowButton*>(findComponent(*editor, "standaloneMaximise"));
        require(maximise && !maximise->isRestoring(), "Window control should begin in maximize state");
        maximise->onClick();
        require(maximise->isRestoring(), "Window control should show restore state when maximised");
        if (folder.isDirectory()) saveSnapshot(*editor, folder.getChildFile("resona-standalone-header.png"));
        plugin->releaseResources();
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << exception.what() << '\n';
        return 1;
    }
}

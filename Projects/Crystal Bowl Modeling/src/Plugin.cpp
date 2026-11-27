#include "BowlEngine.h"
#include "ResonaEditor.h"
#include <juce_audio_utils/juce_audio_utils.h>

namespace {
class Processor final : public juce::AudioProcessor, private juce::Timer {
public:
    Processor() : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
                  parameters(*this, nullptr, "CrystalBowlState", layout())
    {
        effects.bind(parameters);
        startTimerHz(30);
    }
    ~Processor() override { stopTimer(); }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 300.0; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    bool isBusesLayoutSupported(const BusesLayout& buses) const override
    {
        const auto channelSet = buses.getMainOutputChannelSet();
        return channelSet == juce::AudioChannelSet::stereo() || channelSet == juce::AudioChannelSet::mono();
    }

    void prepareToPlay(double rate, int) override
    {
        keyboard.reset();
        pendingSwitch.store(0);
        outputPeak.store(0.f, std::memory_order_relaxed);
        uiRubMod.store(0.f, std::memory_order_relaxed);
        applySettings();
        engine.prepare(rate);
        effects.prepare(rate);
        effects.update(parameters, 120., true);
    }
    void releaseResources() override { reset(); }
    void reset() override
    {
        engine.reset();
        effects.reset();
        outputPeak.store(0.f, std::memory_order_relaxed);
        uiRubMod.store(0.f, std::memory_order_relaxed);
    }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals noDenormals;
        applySettings();
        engine.modWheel(16, static_cast<double>(uiRubMod.load(std::memory_order_relaxed)));
        double bpm = 120.;
        if (auto* head = getPlayHead())
            if (auto position = head->getPosition())
                if (auto tempo = position->getBpm(); tempo && std::isfinite(*tempo) && *tempo > 0.)
                    bpm = *tempo;
        const bool clearFx = resetFx.exchange(false, std::memory_order_relaxed);
        effects.update(parameters, bpm, clearFx);
        if (clearFx)
            effects.reset();
        keyboard.processNextMidiBuffer(midi, 0, audio.getNumSamples(), true);
        int offset = 0;
        auto* left = audio.getWritePointer(0);
        auto* right = audio.getNumChannels() > 1 ? audio.getWritePointer(1) : nullptr;
        float blockPeak = 0.f;
        auto renderUntil = [&](int end) {
            while (offset < end) {
                const auto frame = engine.finishOutput(effects.tick(engine.tickDry()));
                if (right) {
                    left[offset] = frame[0];
                    right[offset] = frame[1];
                } else {
                    left[offset] = .5f * (frame[0] + frame[1]);
                }
                blockPeak = std::max(blockPeak, std::abs(left[offset]));
                if (right)
                    blockPeak = std::max(blockPeak, std::abs(right[offset]));
                ++offset;
            }
        };
        for (const auto event : midi) {
            if (event.samplePosition >= audio.getNumSamples())
                break;
            renderUntil(event.samplePosition);
            if (event.numBytes < 2 || event.numBytes > 3) continue;
            const auto message = event.getMessage();
            const int channel = message.getChannel();
            if (message.isNoteOnOrOff()) {
                const auto slot = crystal::controls::articulationForKey(message.getNoteNumber());
                if (slot >= 0) {
                    if (message.isNoteOn()) {
                        // Apply the switch before the next MIDI event, then publish it for host/UI sync.
                        const auto command = (++switchSerial << 2) | (unsigned(parameterArticulation()) << 1) | unsigned(slot);
                        pendingSwitch.store(command);
                        applySettings(slot);
                    }
                    continue;
                }
            }
            if (message.isNoteOn()) {
                lastNote.store(message.getNoteNumber(), std::memory_order_relaxed);
                engine.noteOn(channel, message.getNoteNumber(), message.getFloatVelocity());
            } else if (message.isNoteOff()) {
                engine.noteOff(channel, message.getNoteNumber());
            } else if (message.isPitchWheel()) {
                const double normalized = (message.getPitchWheelValue() - 8192) / (message.getPitchWheelValue() < 8192 ? 8192.0 : 8191.0);
                engine.pitchBend(channel, normalized * 2.0);
            } else if (message.isChannelPressure()) {
                engine.aftertouch(channel, message.getChannelPressureValue() / 127.0);
            } else if (message.isController()) {
                const int cc = message.getControllerNumber();
                const double norm = message.getControllerValue() / 127.0;
                if (message.isSustainPedalOn() || message.isSustainPedalOff())
                    engine.sustain(channel, message.isSustainPedalOn());
                else if (cc == 1)
                    engine.modWheel(channel, norm);
                else if (cc == 11)
                    engine.expression(channel, norm);
                else if (message.isAllNotesOff() || message.isAllSoundOff()) {
                    engine.allNotesOff(channel, message.isAllSoundOff());
                    if (message.isAllSoundOff())
                        effects.reset();
                }
            }
        }
        renderUntil(audio.getNumSamples());
        auto pending = outputPeak.load(std::memory_order_relaxed);
        while (blockPeak > pending && !outputPeak.compare_exchange_strong(pending, blockPeak, std::memory_order_relaxed)) {}
        midi.clear();
    }

    void getStateInformation(juce::MemoryBlock& bytes) override
    {
        auto tree = parameters.copyState();
        auto articulation = tree.getChildWithProperty("id", "articulation");
        if (articulation.isValid())
            articulation.setProperty("value", effectiveArticulation(), nullptr);
        clearSavedFreeze(tree);
        if (const auto xml = tree.createXml())
            copyXmlToBinary(*xml, bytes);
    }
    void setStateInformation(const void* bytes, int size) override
    {
        if (const auto xml = getXmlFromBinary(bytes, size); xml && xml->hasTagName(parameters.state.getType())) {
            auto tree = juce::ValueTree::fromXml(*xml);
            restoreMissingDefaults(tree);
            clearSavedFreeze(tree);
            pendingSwitch.store(0);
            parameters.replaceState(tree);
            resetFx.store(true, std::memory_order_relaxed);
        }
    }

    juce::AudioProcessorValueTreeState parameters;
    juce::MidiKeyboardState keyboard;

private:
    crystal::BowlEngine engine;
    StudioEffects effects;
    std::atomic<bool> resetFx{false};
    std::atomic<float> outputPeak{0.f};
    std::atomic<int> lastNote{60};
    std::atomic<float> uiRubMod{0.f};
    std::atomic<unsigned> pendingSwitch{0};
    unsigned switchSerial = 0;

    int parameterArticulation() const { return parameters.getRawParameterValue("articulation")->load() > .5f ? 1 : 0; }

    int effectiveArticulation() const
    {
        const auto command = pendingSwitch.load();
        const auto selected = parameterArticulation();
        return command != 0 && int((command >> 1) & 1u) == selected ? int(command & 1u) : selected;
    }

    void timerCallback() override
    {
        auto command = pendingSwitch.load();
        if (command == 0)
            return;
        if (int((command >> 1) & 1u) == parameterArticulation()) {
            auto* parameter = parameters.getParameter("articulation");
            const auto selected = float(command & 1u);
            if (parameter->getValue() != selected) {
                parameter->beginChangeGesture();
                parameter->setValueNotifyingHost(selected);
                parameter->endChangeGesture();
            }
        }
        pendingSwitch.compare_exchange_strong(command, 0);
    }

    void restoreMissingDefaults(juce::ValueTree& tree) const
    {
        for (auto* base : getParameters()) {
            auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(base);
            if (parameter == nullptr || tree.getChildWithProperty("id", parameter->paramID).isValid())
                continue;
            juce::ValueTree child("PARAM");
            child.setProperty("id", parameter->paramID, nullptr);
            child.setProperty("value", parameter->convertFrom0to1(parameter->getDefaultValue()), nullptr);
            tree.appendChild(child, nullptr);
        }
    }

    static void clearSavedFreeze(juce::ValueTree& tree)
    {
        for (auto child : tree)
            if (child.getProperty("id").toString() == "grainFreeze")
                child.setProperty("value", 0, nullptr);
    }

    static juce::AudioProcessorValueTreeState::ParameterLayout layout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout result;
        const auto& arts = crystal::controls::articulationNames;
        const auto& pitches = crystal::controls::pitchNames;
        result.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"articulation", 1}, "Articulation", juce::StringArray{arts[0], arts[1]}, 0));
        result.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"tuning", 1}, "Pitch Reference", juce::StringArray{pitches[0], pitches[1]}, 0));
        auto add = [&](const char* id, const char* name, float low, float high, float initial) {
            result.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{id, 1}, name,
                       juce::NormalisableRange<float>{low, high, .01f}, initial));
        };
        add("decay", "Decay", .35f, 2.0f, 1.0f);
        add("damping", "Damping", 0.0f, 1.0f, 0.0f);
        add("brightness", "Excitation Brightness", 0.0f, 1.0f, .5f);
        add("width", "Stereo width", 0.0f, 1.0f, 1.0f);
        add("gain", "Output", 0.0f, 1.0f, .8f);
        result.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID{"envEnabled", 1}, "Envelope", true));
        addSoundParameters(result, false);
        return result;
    }

    void applySettings(int articulation = -1)
    {
        auto value = [this](const char* id) { return parameters.getRawParameterValue(id)->load(); };
        const bool envelope = value("envEnabled") > .5f;
        engine.setSettings({envelope ? value("decay") : 1.f, envelope ? value("damping") : 0.f, value("brightness"), value("width"),
                            value("gain"), (articulation >= 0 ? articulation : effectiveArticulation()) == 1, value("tuning") > .5f});
    }
};

juce::AudioProcessorEditor* Processor::createEditor()
{
    return new crystal::ui::ResonaEditor(*this, parameters, keyboard, outputPeak, lastNote, uiRubMod,
        [this] { return effects.gainReduction(); },
        [this] { resetFx.store(true, std::memory_order_relaxed); });
}
} // namespace

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Processor(); }

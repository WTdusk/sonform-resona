#pragma once

#include <array>
#include <cstdint>

namespace crystal {
struct Settings {
    double decay = 1.0;
    double damping = 0.0;
    double brightness = 0.5;
    double width = 1.0;
    double gain = 0.8;
    bool rub = false;
    bool recordedTuning = false;
};

class BowlEngine {
public:
    void prepare(double sampleRate);
    void reset();
    void setSettings(Settings settings);
    void noteOn(int channel, int note, double velocity);
    void noteOff(int channel, int note);
    void sustain(int channel, bool down);
    void pitchBend(int channel, double semitones);
    void expression(int channel, double value);
    void modWheel(int channel, double value);
    void aftertouch(int channel, double value);
    void allNotesOff(int channel, bool immediately);
    std::array<float, 2> tick();
    std::array<double, 2> tickDry();
    std::array<float, 2> finishOutput(std::array<double, 2> output);

private:
    struct Mode {
        double sinPhase = 0.0, cosPhase = 1.0;
        double sinStep = 0.0, cosStep = 1.0;
        double baseHz = 0.0, hz = 0.0, loss = 0.0, radius = 0.0;
        double amplitude = 0.0, drive = 0.0, pan = 0.0;
        double brightWeight = 0.0;
    };
    struct Voice {
        std::array<Mode, 8> modes{};
        std::uint64_t serial = 0;
        int count = 0, channel = 0, note = 0;
        bool keyDown = false, driving = false;
        double rubRiseStep = 0.0;
        double rubOrbitPhase = 0.0, rubOrbitStep = 0.0;
        double rubFriction = 0.0, frictionLp = 0.0, frictionHp = 0.0, frictionCoeff = 0.0;
        double strikeNoise = 0.0, noiseLoss = 0.0, noiseLp1 = 0.0, noiseLp2 = 0.0, noiseCoeff = 0.0;
        double rise = 0.0, fade = 1.0, fadeStep = 0.0;
        double level = 0.0;
        int normCounter = 0;
        std::uint32_t noiseSeed = 1;
    };

    static constexpr int polyphony = 16;
    std::array<Voice, polyphony> voices{}, retiring{};
    std::array<bool, 16> pedal{};
    std::array<double, 16> bendRatio{};
    std::array<double, 16> channelExpression{};
    std::array<double, 16> channelMod{};
    std::array<double, 16> channelPressure{};
    Settings settings{};
    double rate = 48000.0, gainStep = 0.0, gain = 0.8, width = 1.0;
    std::uint64_t serial = 0;

    void updateLoss(Voice& voice) const;
    void updatePitch(Voice& voice) const;
    void release(Voice& voice) const;
    void render(Voice& voice, std::array<double, 2>& output) const;
};
} // namespace crystal

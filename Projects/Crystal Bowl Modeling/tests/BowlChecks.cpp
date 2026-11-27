#include "BowlEngine.h"
#include "BowlProfiles.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {
constexpr double rate = 44100;
constexpr double twoPi = 6.283185307179586;

void check(bool ok, const char* message)
{
    if (!ok) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

double rms(crystal::BowlEngine& engine, double seconds)
{
    double energy = 0;
    const int count = static_cast<int>(seconds * rate);
    for (int i = 0; i < count; ++i) {
        const auto frame = engine.tick();
        check(std::isfinite(frame[0]) && std::isfinite(frame[1]), "Nonfinite sample");
        energy += frame[0] * frame[0];
    }
    return std::sqrt(energy / count);
}

double spectrum(crystal::BowlEngine& engine, double a, double b, double seconds = 2.0)
{
    double aSin = 0, aCos = 0, bSin = 0, bCos = 0;
    const int count = static_cast<int>(rate * seconds);
    for (int i = 0; i < count; ++i) {
        const double signal = engine.tick()[0] * (.5 - .5 * std::cos(twoPi * i / count));
        const double time = i / rate;
        aSin += signal * std::sin(twoPi * a * time);
        aCos += signal * std::cos(twoPi * a * time);
        bSin += signal * std::sin(twoPi * b * time);
        bCos += signal * std::cos(twoPi * b * time);
    }
    return std::hypot(aSin, aCos) / std::max(1e-12, std::hypot(bSin, bCos));
}
} // namespace

int main()
{
    crystal::BowlEngine engine;
    crystal::Settings options;
    engine.prepare(rate);
    check(rms(engine, .01) == 0.0, "Idle is not silent");
    for (const auto& profile : crystal::profiles) {
        check(profile.strike[0].hz > 250 && profile.strike[1].hz > 0, "Missing strike modes");
        check(std::abs(profile.rub[0].hz - profile.rub[1].hz) > 1.0, "Missing rub split");
    }
    engine.noteOn(1, 60, 1.0);
    check(std::abs(engine.tick()[0]) < 1e-5, "Strike contact started abruptly");
    engine.reset();
    engine.noteOn(1, 60, 1.0);
    const double attack = rms(engine, .1);
    engine.noteOff(1, 60);
    check(attack > .1 && rms(engine, .1) > .1, "Strike did not ring after note-off");
    const double equalC = 440 * std::exp2(-9.0 / 12.0);
    const double measuredC = crystal::profiles.front().strike.front().hz;
    check(spectrum(engine, equalC, measuredC) > 10, "Concert tuning incorrect");
    engine.reset();
    options.recordedTuning = true;
    engine.setSettings(options);
    engine.noteOn(1, 60, 1.0);
    check(spectrum(engine, measuredC, equalC) > 10, "Recorded tuning incorrect");
    engine.reset();
    engine.noteOn(1, 60, .3);
    check(rms(engine, .1) < .4 * attack, "Velocity did not change energy");
    options.damping = 1.0;
    engine.setSettings(options);
    rms(engine, 2.0);
    check(rms(engine, .1) < .002, "Damping did not shorten an active tail");

    options.damping = 0;
    options.rub = true;
    engine.reset();
    engine.setSettings(options);
    // Compare windows five seconds apart on C4, whose split pair beats.
    // At its measured rise time the rub should already be close to steady level.
    engine.noteOn(1, 60, 1.0);
    rms(engine, crystal::profiles.front().rubRise);
    const double atRise = rms(engine, 1.0);
    rms(engine, 4.0);
    const double settled = rms(engine, 1.0);
    check(atRise > .83 * settled && atRise < 1.05 * settled, "Rub missed calibrated rise time");
    engine.reset();
    engine.noteOn(1, 65, 1.0);
    const auto rubStart = rms(engine, .15);
    rms(engine, 6.0);
    const auto rubHeld = rms(engine, .5);
    check(rubHeld > .04 && rubHeld > 10 * rubStart, "Rub did not build under held excitation");
    engine.sustain(1, true);
    engine.noteOff(1, 65);
    rms(engine, 3.0);
    const auto sustained = rms(engine, 1.0);
    check(sustained > .75 * rubHeld, "Pedal did not hold rub drive");
    engine.sustain(1, false);
    rms(engine, 10.0);
    check(rms(engine, 1.0) < .3 * sustained, "Rub kept driving after release");
    engine.allNotesOff(1, true);
    check(rms(engine, .01) == 0.0, "All sound off left an active tail");

    options.rub = false;
    options.recordedTuning = false;
    engine.setSettings(options);
    engine.reset();
    engine.noteOn(1, 58, .7);
    rms(engine, 1.0);
    const double lowStart = rms(engine, .25);
    rms(engine, 6.75);
    const auto lowTail = rms(engine, .25) / lowStart;
    check(lowTail > .48 && lowTail < .65, "Low bowl tail outside calibration range");

    const double lowBFlat = 440.0 * std::exp2(-11.0 / 12.0);
    engine.reset();
    engine.noteOn(1, 58, .7);
    rms(engine, .04);
    const double lowOvertone = spectrum(engine, lowBFlat * 2.517, lowBFlat, .51);
    check(lowOvertone > .20 && lowOvertone < .30, "Low bowl first overtone outside calibration range");

    engine.reset();
    engine.noteOn(1, 65, .7);
    const auto& fBowl = crystal::profiles[3];
    const double f4 = 440.0 * std::exp2(-4.0 / 12.0);
    const double fOvertone = f4 * fBowl.strike[1].hz / fBowl.strike[0].hz;
    rms(engine, .04);
    check(spectrum(engine, fOvertone, f4, .51) > .08, "F4 strike lost its first overtone");

    options.rub = true;
    engine.setSettings(options);
    engine.reset();
    engine.noteOn(1, 57, .7);
    rms(engine, 10.0);
    const auto& aBowl = crystal::profiles[5];
    const double rubSecondary = 220.0 * aBowl.rub[1].hz / aBowl.rub[0].hz;
    const double rubRatio = spectrum(engine, rubSecondary, 220.0, 6.0);
    check(rubRatio > .025 && rubRatio < .08, "Low rub beating outside calibration range");

    options.rub = false;
    engine.setSettings(options);
    // Verify Stereo Width creates real stereo spread on C4 Strike (not only B4).
    engine.reset();
    options.width = 1.0;
    engine.setSettings(options);
    engine.noteOn(1, 60, .85);
    double sideEnergy = 0.0;
    for (int i = 0; i < int(rate * .5); ++i) {
        const auto frame = engine.tick();
        const double diff = frame[0] - frame[1];
        sideEnergy += diff * diff;
    }
    check(std::sqrt(sideEnergy / (rate * .5)) > 0.004, "Strike stereo width did not spread C4");

    // Verify Pitch Bend shifts resonant frequency accurately.
    engine.reset();
    engine.noteOn(1, 60, .9);
    engine.pitchBend(1, 2.0);
    const double bentD = 440.0 * std::exp2(-7.0 / 12.0);
    check(spectrum(engine, bentD, equalC, 1.5) > 8.0, "Pitch bend did not shift strike pitch");

    // Verify Strike-to-Rub energy continuity starts louder than cold Rub.
    options.rub = true;
    engine.setSettings(options);
    engine.reset();
    engine.noteOn(1, 60, .9);
    const double coldRub = rms(engine, .12);
    options.rub = false;
    engine.setSettings(options);
    engine.reset();
    engine.noteOn(1, 60, .9);
    rms(engine, .15);
    options.rub = true;
    engine.setSettings(options);
    engine.noteOn(1, 60, .9);
    const double warmRub = rms(engine, .12);
    check(warmRub > coldRub * 3.0, "Strike-to-Rub did not inherit ringing bowl energy");

    // Verify Mod Wheel / Aftertouch expression increases held Rub intensity.
    engine.reset();
    engine.noteOn(1, 60, .8);
    rms(engine, 5.0);
    const double baseRub = rms(engine, .5);
    engine.modWheel(1, 1.0);
    rms(engine, 4.0);
    const double swelledRub = rms(engine, .5);
    check(swelledRub > baseRub * 1.15, "Mod wheel did not swell held rub");

    options.rub = false;
    engine.setSettings(options);
    for (const double sampleRate : {44100.0, 48000.0, 96000.0}) {
        engine.prepare(sampleRate);
        for (int note = 36; note < 85; ++note)
            engine.noteOn(1, note, 1.0);
        for (int i = 0; i < 4000; ++i)
            for (auto value : engine.tick())
                check(std::abs(value) <= 1.0, "Polyphonic output out of bounds");
    }
    return 0;
}

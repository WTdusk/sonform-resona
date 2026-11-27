#include "BowlEngine.h"
#include "BowlProfiles.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace crystal {
namespace {
constexpr double twoPi = 6.283185307179586;
constexpr double silence = 1e-6;

struct RelativeMode { double ratio, loss, gain; };
// From the large-bowl strike: persistent fundamental and three successively
// faster shell resonances. Calibrated separately from the seven main anchors.
constexpr std::array<RelativeMode, 3> largeBowlOvertones{{
    {2.517, .38, .262},
    {4.554, 3.0, .345},
    {7.111, 9.6, .18},
}};
constexpr double largeBowlFundamentalLoss = .085;

double blend(double from, double to, double fraction) { return from + fraction * (to - from); }

double midiHz(int note) { return 440.0 * std::exp2((note - 69) / 12.0); }

const BowlProfile& nearestBowl(int note)
{
    // Choose by pitch class over repeated octaves, then transpose from the
    // measured octave. The natural notes keep their own bowls on every octave.
    const int wrapped = 60 + (note % 12);
    return *std::min_element(profiles.begin(), profiles.end(), [wrapped](const auto& a, const auto& b) {
        return std::abs(a.root - wrapped) < std::abs(b.root - wrapped);
    });
}
} // namespace

void BowlEngine::prepare(double sampleRate)
{
    rate = std::max(1000.0, sampleRate);
    gainStep = -std::expm1(-1.0 / (.02 * rate));
    reset();
}

void BowlEngine::reset()
{
    voices = {};
    retiring = {};
    pedal.fill(false);
    bendRatio.fill(1.0);
    channelExpression.fill(1.0);
    channelMod.fill(0.0);
    channelPressure.fill(0.0);
    serial = 0;
    gain = settings.gain;
    width = settings.width;
}

void BowlEngine::setSettings(Settings next)
{
    const bool lossChanged = settings.decay != next.decay || settings.damping != next.damping;
    settings = next;
    if (lossChanged)
        for (auto* pool : {&voices, &retiring})
            for (auto& voice : *pool)
                updateLoss(voice);
}

void BowlEngine::updateLoss(Voice& voice) const
{
    // Smaller high-pitched bowls naturally damp slightly faster above C5.
    const double highScale = 1.0 + 0.35 * std::max(0.0, (voice.note - 72.0) / 24.0);
    for (int i = 0; i < voice.count; ++i) {
        auto& mode = voice.modes[i];
        const double loss = (mode.loss * highScale) / settings.decay + settings.damping * 3.0 * std::sqrt(mode.hz / 440.0);
        mode.radius = std::exp(-loss / rate);
    }
}

void BowlEngine::updatePitch(Voice& voice) const
{
    const double bend = (voice.channel >= 1 && voice.channel <= 16) ? bendRatio[voice.channel - 1] : 1.0;
    for (int i = 0; i < voice.count; ++i) {
        auto& mode = voice.modes[i];
        mode.hz = std::min(rate * 0.45, mode.baseHz * bend);
        const double angle = twoPi * mode.hz / rate;
        mode.cosStep = std::cos(angle);
        mode.sinStep = std::sin(angle);
    }
}

void BowlEngine::noteOn(int channel, int note, double velocity)
{
    if (channel < 1 || channel > 16 || note < 0 || note > 127)
        return;
    if (velocity <= 0.0) {
        noteOff(channel, note);
        return;
    }

    // Strike-to-Rub continuity: capture ringing energy of the same note before releasing it.
    double inheritedEnergy = 0.0;
    Voice* previousRubSource = nullptr;
    for (auto& previous : voices)
        if (previous.count && previous.channel == channel && previous.note == note) {
            if (settings.rub && !previous.driving && previous.modes[0].amplitude > inheritedEnergy) {
                inheritedEnergy = previous.modes[0].amplitude;
                previousRubSource = &previous;
            }
            release(previous);
        }

    const auto& profile = nearestBowl(note);
    const double measured = profile.strike[0].hz;
    const double reference = settings.recordedTuning ? midiHz(profile.root)
                           : settings.rub ? profile.rub[0].hz : measured;
    const double ratio = midiHz(note) / reference;
    const double velocityGain = std::pow(std::min(1.0, velocity), 1.35);
    // The large-bowl recordings support a slower low register. Blend into
    // the measured strike bank between the low B-flat and middle C.
    const double low = std::clamp((60.0 - note) / 2.0, 0.0, 1.0);
    const double largeBowl = low * low * (3.0 - 2.0 * low);

    // If continuing a struck bowl directly into Rub, smoothly retire the old voice so we don't double-up.
    if (previousRubSource != nullptr) {
        previousRubSource->fadeStep = 1.0 / (.04 * rate);
    }

    auto quietest = [](const Voice& a, const Voice& b) {
        return std::tuple{a.count != 0, a.driving, a.level, a.serial}
             < std::tuple{b.count != 0, b.driving, b.level, b.serial};
    };
    auto& voice = *std::min_element(voices.begin(), voices.end(), quietest);
    if (voice.count) {
        auto& tail = *std::min_element(retiring.begin(), retiring.end(), quietest);
        tail = voice;
        release(tail);
        tail.fadeStep = 1.0 / (.008 * rate);
    }
    voice = {};
    voice.serial = ++serial;
    voice.channel = channel;
    voice.note = note;
    voice.keyDown = true;
    voice.driving = settings.rub;
    voice.level = .3 * velocityGain;
    voice.rubRiseStep = -std::expm1(-2.3 / (profile.rubRise * rate));
    voice.noiseSeed = static_cast<std::uint32_t>(serial) * 1664525u + 1013904223u;

    // Deterministic per-hit strike position variation (keeps repeated strikes organic and tests repeatable).
    const double hitHash = static_cast<double>((voice.noiseSeed >> 8) & 0xffffu) / 65536.0;
    const double strikeAngle = (serial == 1) ? 0.0 : (hitHash - 0.5) * 0.7;

    if (!settings.rub) {
        voice.strikeNoise = .014 * velocityGain * (0.35 + 0.65 * settings.brightness);
        // Softer mallet / lower brightness -> slightly longer, warmer contact transient.
        const double noiseDecaySec = 0.0020 + 0.0022 * (1.0 - settings.brightness);
        voice.noiseLoss = std::exp(-1.0 / (noiseDecaySec * rate));
        const double noiseCutoffHz = std::min(rate * 0.42, 900.0 + 4800.0 * settings.brightness + 1800.0 * velocity);
        voice.noiseCoeff = 1.0 - std::exp(-twoPi * noiseCutoffHz / rate);
    } else {
        // Orbital wand rotation (~1.1 - 1.7 Hz, slightly slower on larger low bowls).
        const double orbitHz = 1.15 + 0.45 * (1.0 - largeBowl) + 0.15 * hitHash;
        voice.rubOrbitPhase = hitHash * twoPi;
        voice.rubOrbitStep = twoPi * orbitHz / rate;
        // Subtle frosted-quartz friction hiss around ~2.2 - 5.5 kHz.
        voice.rubFriction = 0.0014 * velocityGain * (0.4 + 0.9 * settings.brightness);
        const double frictionHz = std::min(rate * 0.42, 2400.0 + 2800.0 * settings.brightness);
        voice.frictionCoeff = 1.0 - std::exp(-twoPi * frictionHz / rate);
    }

    auto addMode = [&](const ModeProfile& source, double initialAmp = 0.0) {
        if (voice.count >= static_cast<int>(voice.modes.size()))
            return;
        const double baseHz = source.hz * ratio;
        if (baseHz <= 0.0 || baseHz >= rate * .45)
            return;
        auto& mode = voice.modes[voice.count++];
        mode.baseHz = baseHz;
        mode.hz = baseHz;
        mode.loss = source.loss;
        mode.pan = source.pan;
        mode.sinPhase = std::sin(source.phase);
        mode.cosPhase = std::cos(source.phase);
        const double upper = std::max(0.0, std::log2(source.hz / measured));
        mode.brightWeight = std::clamp(upper * 0.5, 0.0, 1.5);
        const double mallet = std::exp2(upper * (3.0 * (settings.brightness - .5) + .9 * (velocity - .7)));
        const double level = .28 * velocityGain * source.gain * (upper < .1 ? 1.0 : mallet);
        if (settings.rub) {
            mode.drive = level;
            mode.amplitude = std::min(level, initialAmp);
        } else {
            mode.amplitude = level;
        }
    };

    if (settings.rub) {
        addMode(profile.rub[0], inheritedEnergy * 0.85);
        auto secondary = profile.rub[1];
        secondary.gain *= .68 - .51 * largeBowl;
        addMode(secondary, inheritedEnergy * 0.25);
        // Weak shell modes remain audible underneath the dominant rub tone and bloom with pressure/expression.
        const double upperRatio = 2.61 - .07 * largeBowl;
        addMode({profile.rub[0].hz * upperRatio, 2.0, .0034, -0.28}, 0.0);
        addMode({profile.rub[0].hz * (4.62 - .07 * largeBowl), 5.5, .0010, 0.32}, 0.0);
    } else {
        const auto addOvertone = [&](ModeProfile mode, std::size_t index) {
            if (index < largeBowlOvertones.size()) {
                const auto& target = largeBowlOvertones[index];
                mode.hz = blend(mode.hz, measured * target.ratio, largeBowl);
                mode.loss = blend(mode.loss, target.loss, largeBowl);
                mode.gain = blend(mode.gain, target.gain, largeBowl);
            } else {
                mode.gain *= 1.0 - largeBowl;
            }
            if (mode.gain > 0.0) {
                // Distribute upper shell modes gently across the stereo field (more omnidirectional on large low bowls).
                if (std::abs(mode.pan) < 1e-4) {
                    const double spread = (index == 0 ? -0.05 : (index % 2 == 1 ? 0.16 : -0.18));
                    mode.pan = spread * (1.0 - 0.75 * largeBowl);
                }
                addMode(mode);
            }
        };
        bool hasSplitDoublet = false;
        std::size_t upperIndex = 0;
        for (auto mode : profile.strike) {
            if (mode.hz <= 0.0)
                continue;
            if (mode.hz < measured * 1.05) {
                if (mode.hz == measured) {
                    mode.loss = blend(mode.loss, largeBowlFundamentalLoss, largeBowl);
                } else {
                    hasSplitDoublet = true;
                    mode.gain *= (1.0 - largeBowl) * (1.0 + 0.12 * std::sin(strikeAngle));
                    mode.phase += strikeAngle * 0.5;
                }
                if (mode.gain > 0.0)
                    addMode(mode);
                continue;
            }
            if (upperIndex == 0 && profile.root == 60) {
                mode.hz = measured * 2.58;
                mode.gain = std::max(mode.gain, .27);
            } else if (profile.root == 65) {
                if (upperIndex == 0)
                    mode.gain = std::max(mode.gain, .18);
                else if (upperIndex == 1)
                    mode.gain = std::max(mode.gain, .065);
            }
            addOvertone(mode, upperIndex++);
        }
        // Synthesize a subtle split fundamental doublet for bowls whose short take didn't resolve one,
        // using the measured rub split frequency so Width creates realistic stereo shimmer on every note.
        if (!hasSplitDoublet && voice.count > 0) {
            const double splitDelta = profile.rub[1].hz - profile.rub[0].hz;
            const double splitGain = (0.14 + 0.04 * std::sin(strikeAngle)) * (1.0 - largeBowl);
            if (splitGain > 0.005) {
                ModeProfile doublet{measured + splitDelta, voice.modes[0].loss, splitGain, 0.24, strikeAngle * 0.35};
                // Insert right after fundamental so modes[0] & modes[1] form the stereo pair.
                if (voice.count < static_cast<int>(voice.modes.size())) {
                    addMode(doublet);
                    std::rotate(voice.modes.begin() + 1, voice.modes.begin() + (voice.count - 1), voice.modes.begin() + voice.count);
                }
            }
        }
        if (upperIndex < 2 && profile.root == 60)
            addOvertone({measured * 4.70, 4.5, .12, 0.0}, upperIndex++);
        if (largeBowl > 0.0)
            for (; upperIndex < largeBowlOvertones.size(); ++upperIndex) {
                const auto& target = largeBowlOvertones[upperIndex];
                addOvertone({measured * target.ratio, target.loss, 0.0, 0.0}, upperIndex);
            }
    }
    // Place a split fundamental pair slightly apart to provide adjustable stereo without phase delays.
    if (voice.count > 1 && std::abs(voice.modes[0].baseHz - voice.modes[1].baseHz) < 3.0 * ratio) {
        voice.modes[0].pan = -.14;
        voice.modes[1].pan = .22;
    }
    updatePitch(voice);
    updateLoss(voice);
}

void BowlEngine::release(Voice& voice) const
{
    voice.keyDown = false;
    voice.driving = false;
}

void BowlEngine::noteOff(int channel, int note)
{
    if (channel < 1 || channel > 16)
        return;
    for (auto& voice : voices)
        if (voice.count && voice.channel == channel && voice.note == note) {
            voice.keyDown = false;
            if (!pedal[channel - 1])
                release(voice);
        }
}

void BowlEngine::sustain(int channel, bool down)
{
    if (channel < 1 || channel > 16)
        return;
    pedal[channel - 1] = down;
    if (!down)
        for (auto& voice : voices)
            if (voice.count && voice.channel == channel && !voice.keyDown)
                release(voice);
}

void BowlEngine::pitchBend(int channel, double semitones)
{
    if (channel < 1 || channel > 16)
        return;
    const double ratio = std::exp2(std::clamp(semitones, -24.0, 24.0) / 12.0);
    if (bendRatio[channel - 1] == ratio)
        return;
    bendRatio[channel - 1] = ratio;
    for (auto* pool : {&voices, &retiring})
        for (auto& voice : *pool)
            if (voice.count && voice.channel == channel) {
                updatePitch(voice);
                updateLoss(voice);
            }
}

void BowlEngine::expression(int channel, double value)
{
    if (channel < 1 || channel > 16)
        return;
    channelExpression[channel - 1] = std::clamp(value, 0.0, 1.0);
}

void BowlEngine::modWheel(int channel, double value)
{
    if (channel < 1 || channel > 16)
        return;
    channelMod[channel - 1] = std::clamp(value, 0.0, 1.0);
}

void BowlEngine::aftertouch(int channel, double value)
{
    if (channel < 1 || channel > 16)
        return;
    channelPressure[channel - 1] = std::clamp(value, 0.0, 1.0);
}

void BowlEngine::allNotesOff(int channel, bool immediately)
{
    for (auto* pool : {&voices, &retiring})
        for (auto& voice : *pool)
            if (voice.count && voice.channel == channel) {
                if (immediately)
                    voice = {};
                else
                    release(voice);
            }
    sustain(channel, false);
}

void BowlEngine::render(Voice& voice, std::array<double, 2>& output) const
{
    if (voice.count == 0)
        return;
    const double envelope = voice.fade * voice.rise * voice.rise * (3.0 - 2.0 * voice.rise);
    voice.rise = std::min(1.0, voice.rise + 1.0 / (.002 * rate));
    voice.fade -= voice.fadeStep;
    if (voice.fade <= 0.0) {
        voice.count = 0;
        return;
    }

    const int chIdx = std::clamp(voice.channel - 1, 0, 15);
    const double expr = channelExpression[chIdx];
    const double mod = channelMod[chIdx];
    const double press = channelPressure[chIdx];
    // Mod wheel and aftertouch add expressive pressure/swell and overtone bloom on held Rub notes.
    const double rubIntensity = expr * (1.0 + 0.35 * mod + 0.45 * press);
    const double overtoneBoost = 1.0 + 2.2 * mod + 2.8 * press;

    double orbitPan = 0.0;
    double orbitBreath = 1.0;
    if (voice.driving) {
        voice.rubOrbitPhase += voice.rubOrbitStep * (1.0 + 0.35 * (mod + press));
        if (voice.rubOrbitPhase >= twoPi)
            voice.rubOrbitPhase -= twoPi;
        const double orbSin = std::sin(voice.rubOrbitPhase);
        orbitPan = 0.14 * width * orbSin;
        orbitBreath = 1.0 + 0.035 * std::cos(voice.rubOrbitPhase);
    }

    const bool renorm = (++voice.normCounter >= 1024);
    if (renorm)
        voice.normCounter = 0;

    voice.level = 0.0;
    for (int i = 0; i < voice.count; ++i) {
        auto& mode = voice.modes[i];
        // One damped oscillator per measured partial. Evaluate resonant forcing
        // in the rotating frame, where the driver acts on its amplitude.
        if (voice.driving) {
            const double targetDrive = mode.drive * rubIntensity * (mode.brightWeight > 0.0 ? overtoneBoost : 1.0);
            mode.amplitude += (targetDrive - mode.amplitude) * voice.rubRiseStep;
        } else {
            mode.amplitude *= mode.radius;
        }
        const double nextCos = mode.cosPhase * mode.cosStep - mode.sinPhase * mode.sinStep;
        mode.sinPhase = mode.sinPhase * mode.cosStep + mode.cosPhase * mode.sinStep;
        mode.cosPhase = nextCos;
        if (renorm) {
            const double norm = 0.5 * (3.0 - (mode.cosPhase * mode.cosPhase + mode.sinPhase * mode.sinPhase));
            mode.cosPhase *= norm;
            mode.sinPhase *= norm;
        }
        const double sample = mode.sinPhase * mode.amplitude * envelope * orbitBreath;
        const double pan = std::clamp(width * mode.pan + orbitPan, -0.95, 0.95);
        output[0] += sample * (1.0 - pan);
        output[1] += sample * (1.0 + pan);
        voice.level += mode.amplitude;
    }

    if (voice.driving && voice.rubFriction > silence) {
        voice.noiseSeed = 1664525u * voice.noiseSeed + 1013904223u;
        const double white = (voice.noiseSeed >> 8) / 8388608.0 - 1.0;
        // Band-pass quartz friction hiss: LP then subtract a slower LP (HP).
        voice.frictionLp += voice.frictionCoeff * (white - voice.frictionLp);
        voice.frictionHp += (voice.frictionCoeff * 0.35) * (voice.frictionLp - voice.frictionHp);
        const double band = voice.frictionLp - voice.frictionHp;
        const double rubRatio = voice.modes[0].drive > 1e-9 ? std::clamp(voice.modes[0].amplitude / voice.modes[0].drive, 0.0, 1.5) : 0.0;
        const double sample = band * voice.rubFriction * (0.25 + 0.75 * rubRatio) * rubIntensity * envelope;
        const double pan = std::clamp(orbitPan * 1.3, -0.95, 0.95);
        output[0] += sample * (1.0 - pan);
        output[1] += sample * (1.0 + pan);
    }

    if (voice.strikeNoise > silence) {
        voice.noiseSeed = 1664525u * voice.noiseSeed + 1013904223u;
        const double white = (voice.noiseSeed >> 8) / 8388608.0 - 1.0;
        // Two-pole sample-rate-normalized mallet impact filter.
        voice.noiseLp1 += voice.noiseCoeff * (white - voice.noiseLp1);
        voice.noiseLp2 += voice.noiseCoeff * (voice.noiseLp1 - voice.noiseLp2);
        const double sample = voice.noiseLp2 * voice.strikeNoise * envelope;
        output[0] += sample;
        output[1] += sample;
        voice.strikeNoise *= voice.noiseLoss;
    }
    if (!voice.driving && voice.level < silence && voice.strikeNoise <= silence)
        voice.count = 0;
}

std::array<float, 2> BowlEngine::tick()
{
    return finishOutput(tickDry());
}

std::array<double, 2> BowlEngine::tickDry()
{
    width += (settings.width - width) * gainStep;
    std::array<double, 2> output{};
    for (auto* pool : {&voices, &retiring})
        for (auto& voice : *pool)
            render(voice, output);
    return output;
}

std::array<float, 2> BowlEngine::finishOutput(std::array<double, 2> output)
{
    gain += (settings.gain - gain) * gainStep;
    auto limit = [this](double sample) {
        sample *= gain;
        const auto magnitude = std::abs(sample);
        return static_cast<float>(magnitude > .75
            ? std::copysign(.75 + .25 * (1.0 - std::exp(-4.0 * (magnitude - .75))), sample)
            : sample);
    };
    return {limit(output[0]), limit(output[1])};
}
} // namespace crystal

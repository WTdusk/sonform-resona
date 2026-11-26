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
    serial = 0;
    gain = settings.gain;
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
    for (int i = 0; i < voice.count; ++i) {
        auto& mode = voice.modes[i];
        const double loss = mode.loss / settings.decay + settings.damping * 3.0 * std::sqrt(mode.hz / 440.0);
        mode.radius = std::exp(-loss / rate);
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
    // Retriggering releases the previous drive, leaving its free vibration.
    for (auto& previous : voices)
        if (previous.count && previous.channel == channel && previous.note == note)
            release(previous);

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
    if (!settings.rub) {
        voice.strikeNoise = .012 * velocityGain * settings.brightness;
        voice.noiseLoss = std::exp(-1.0 / (.0025 * rate));
    }

    auto addMode = [&](const ModeProfile& source) {
        const double hz = source.hz * ratio;
        if (hz <= 0.0 || hz >= rate * .45)
            return;
        auto& mode = voice.modes[voice.count++];
        mode.hz = hz;
        mode.loss = source.loss;
        mode.pan = source.pan;
        mode.sinPhase = std::sin(source.phase);
        mode.cosPhase = std::cos(source.phase);
        const double upper = std::max(0.0, std::log2(source.hz / measured));
        const double mallet = std::exp2(upper * (3.0 * (settings.brightness - .5) + .9 * (velocity - .7)));
        const double level = .28 * velocityGain * source.gain * (upper < .1 ? 1.0 : mallet);
        if (settings.rub)
            mode.drive = level;
        else
            mode.amplitude = level;
        const double angle = twoPi * hz / rate;
        mode.cosStep = std::cos(angle);
        mode.sinStep = std::sin(angle);
    };
    if (settings.rub) {
        addMode(profile.rub[0]);
        auto secondary = profile.rub[1];
        secondary.gain *= .68 - .51 * largeBowl;
        addMode(secondary);
        // A weak shell mode remains audible underneath the dominant rub tone.
        const double upperRatio = 2.61 - .07 * largeBowl;
        addMode({profile.rub[0].hz * upperRatio, 2.0, .0034, 0.0});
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
            if (mode.gain > 0.0)
                addMode(mode);
        };
        std::size_t upperIndex = 0;
        for (auto mode : profile.strike) {
            if (mode.hz <= 0.0)
                continue;
            if (mode.hz < measured * 1.05) {
                if (mode.hz == measured)
                    mode.loss = blend(mode.loss, largeBowlFundamentalLoss, largeBowl);
                else
                    mode.gain *= 1.0 - largeBowl;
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
        if (upperIndex < 2 && profile.root == 60)
            addOvertone({measured * 4.70, 4.5, .12, 0.0}, upperIndex++);
        if (largeBowl > 0.0)
            for (; upperIndex < largeBowlOvertones.size(); ++upperIndex) {
                const auto& target = largeBowlOvertones[upperIndex];
                addOvertone({measured * target.ratio, target.loss, 0.0, 0.0}, upperIndex);
            }
    }
    // The source channels are effectively dual mono. Place a split pair
    // slightly apart to provide adjustable stereo without phase delays.
    if (voice.count > 1 && std::abs(voice.modes[0].hz - voice.modes[1].hz) < 3.0 * ratio) {
        voice.modes[0].pan = -.12;
        voice.modes[1].pan = .22;
    }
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
    voice.rise = std::min(1.0, voice.rise + 1.0 / (.002 * rate));
    voice.fade -= voice.fadeStep;
    if (voice.fade <= 0.0) {
        voice.count = 0;
        return;
    }
    const double envelope = voice.fade * voice.rise * voice.rise * (3.0 - 2.0 * voice.rise);
    voice.level = 0.0;
    for (int i = 0; i < voice.count; ++i) {
        auto& mode = voice.modes[i];
        // One damped oscillator per measured partial. Evaluate resonant forcing
        // in the rotating frame, where the driver acts on its amplitude.
        // rubRise is the measured buildup of the sounding bowl.
        if (voice.driving)
            mode.amplitude += (mode.drive - mode.amplitude) * voice.rubRiseStep;
        else
            mode.amplitude *= mode.radius;
        const double nextCos = mode.cosPhase * mode.cosStep - mode.sinPhase * mode.sinStep;
        mode.sinPhase = mode.sinPhase * mode.cosStep + mode.cosPhase * mode.sinStep;
        mode.cosPhase = nextCos;
        const double sample = mode.sinPhase * mode.amplitude * envelope;
        const double pan = settings.width * mode.pan;
        output[0] += sample * (1.0 - pan);
        output[1] += sample * (1.0 + pan);
        voice.level += mode.amplitude;
    }
    if (voice.strikeNoise > silence) {
        voice.noiseSeed = 1664525u * voice.noiseSeed + 1013904223u;
        const double white = (voice.noiseSeed >> 8) / 8388608.0 - 1.0;
        voice.noiseMemory += .25 * (white - voice.noiseMemory);
        const double sample = voice.noiseMemory * voice.strikeNoise * envelope;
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

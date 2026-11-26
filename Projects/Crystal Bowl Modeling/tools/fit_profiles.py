"""Extract a reduced modal bank from the paired Crystal Singing Bowls takes."""
import argparse
from pathlib import Path
import warnings

import numpy as np
from scipy.fft import next_fast_len, rfft, rfftfreq
from scipy.io import wavfile
from scipy.signal import find_peaks

ROOT = Path(__file__).resolve().parents[1]
NOTES = zip("CDEFGAB", (60, 62, 64, 65, 67, 69, 71))


def read(path):
    with warnings.catch_warnings():
        warnings.simplefilter("ignore", wavfile.WavFileWarning)
        rate, stereo = wavfile.read(path)
    return rate, stereo.astype(np.float64) / 2**31


def spectrum(x, rate):
    size = next_fast_len(4 * len(x))
    spec = np.linalg.norm(rfft(x * np.hanning(len(x))[:, None], size, axis=0), axis=1)
    hz = rfftfreq(size, 1 / rate)
    peaks = find_peaks(spec)[0]
    correction = np.log(np.maximum(spec[peaks[:, None] + [-1, 0, 1]], 1e-30))
    left, centre, right = correction.T
    refined = hz[peaks] + 0.5 * (left - right) / (left - 2 * centre + right) * rate / size
    return refined, spec[peaks]


def envelope(signal, rate, frequency, start, stop, width):
    n = round(width * rate)
    hop = n // 2
    tap = np.hanning(n) * np.exp(-2j * np.pi * frequency * np.arange(n) / rate)
    offsets = range(round(start * rate), min(round(stop * rate), len(signal) - n + 1), hop)
    stereo = np.array([2 * (tap @ signal[i:i+n]) / np.hanning(n).sum() for i in offsets])
    return (np.array(list(offsets)) + n / 2) / rate, np.abs(stereo)


def fit_mode(signal, rate, frequency, duration, width):
    t, stereo = envelope(signal, rate, frequency, 0.025, duration, width)
    amplitude = np.linalg.norm(stereo, axis=1)
    # Exclude the late mic floor and take fades. The initial stable region
    # supplies the decay of each partial, including quickly decaying overtones.
    valid = np.flatnonzero(amplitude >= np.max(amplitude[:3]) * 0.055)
    stop = min(len(t), max(3, next((i for i in range(3, len(t)) if i not in valid), len(t))))
    loss, log_amplitude = np.polyfit(t[:stop], np.log(np.maximum(amplitude[:stop], 1e-12)), 1)
    balance = np.median(stereo[:min(4, stop)], axis=0)
    pan = (balance[1] - balance[0]) / max(balance.sum(), 1e-12)
    return np.clip(-loss, 0.16, 35), np.exp(log_amplitude), np.clip(pan, -.6, .6)


def analyse(short_path, long_path, midi):
    rate, short = read(short_path)
    shape = np.max(abs(short), axis=1)
    onset = np.flatnonzero(shape > .05 * shape.max())[0]
    short = short[max(0, onset - round(.002 * rate)):]
    nominal = 440 * 2**((midi - 69) / 12)
    f, level = spectrum(short[:rate * 12], rate)
    near = np.flatnonzero(abs(f / nominal - 1) < .06)
    base_index = near[np.argmax(level[near])]
    base = f[base_index]
    loss, gain, pan = fit_mode(short, rate, base, 12, .9)
    # A resolved, persistent close neighbour can contribute to the struck beat.
    close = [i for i in near if .25 < abs(f[i] - base) < 2.5 and level[i] > level[base_index] * .045]
    strike = [(base, loss, 1., pan, 0.)]
    if close:
        second = max(close, key=level.__getitem__)
        # Measure the relative excitation phase using both close modes at once.
        segment = short[round(.03 * rate):6 * rate:8].mean(axis=1)
        t = (round(.03 * rate) + 8 * np.arange(len(segment))) / rate
        angles = 2 * np.pi * t[:, None] * np.array([base, f[second]])
        basis = np.column_stack([np.sin(angles), np.cos(angles)]) * np.exp(-loss * t[:, None])
        coeffs = np.linalg.lstsq(basis, segment, rcond=None)[0]
        phases = np.arctan2(coeffs[2:], coeffs[:2])
        relative_phase = np.angle(np.exp(1j * (phases[1] - phases[0])))
        strike.append((f[second], loss, min(1., level[second] / level[base_index]), -pan, relative_phase))
    # Shorter window lets fast high modes survive the spectral measurement.
    f, level = spectrum(short[:round(.72 * rate)], rate)
    early_base = max(level[abs(f - base) < 6])
    overtones = np.flatnonzero((f > base * 1.55) & (f < 9500) & (level > early_base * .0017))
    for i in sorted(overtones, key=level.__getitem__, reverse=True):
        if any(abs(f[i] - prior[0]) < max(16, .025 * f[i]) for prior in strike):
            continue
        partial_loss, partial_gain, partial_pan = fit_mode(short, rate, f[i], 4, .12)
        relative = min(.45, partial_gain / gain)
        if relative >= .0015:
            strike.append((f[i], partial_loss, relative, partial_pan))
        if len(strike) == 6:
            break

    rub_rate, long = read(long_path)
    rms = np.sqrt(np.mean(long[:len(long)//(rub_rate//10)*(rub_rate//10)].reshape(-1, rub_rate//10, 2)**2, axis=(1, 2)))
    loud = max(rms)
    ramp_start = np.flatnonzero(rms > .08 * loud)[0]
    ramp_end = np.flatnonzero(rms > .55 * loud)[0]
    rise = np.clip((ramp_end - ramp_start) / 10, .35, 5.)
    start = ramp_end * rub_rate // 10
    f, level = spectrum(long[start:start + 7 * rub_rate], rub_rate)
    near = np.flatnonzero(abs(f - base) < max(5., .015 * base))
    first = near[np.argmax(level[near])]
    other = [i for i in near if .65 < abs(f[i] - f[first]) < 3 and level[i] > .12 * level[first]]
    rub = [(f[first], loss, 1., pan)]
    if other:
        second = max(other, key=level.__getitem__)
        rub.append((f[second], loss, level[second] / level[first], -pan))
    return strike, rub, rise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--samples", type=Path, default=ROOT / "素材" / "Crystal Singing Bowls Kontakt" / "Crystal Singing Bowls Samples")
    parser.add_argument("--output", type=Path, default=ROOT / "src" / "BowlProfiles.h")
    args = parser.parse_args()
    lines = ["// Generated by tools/fit_profiles.py.", "#pragma once", "#include <array>", "",
             "namespace crystal {", "struct ModeProfile { double hz, loss, gain, pan; double phase = 0.0; };",
             "struct BowlProfile {", "    int root;", "    double rubRise;",
             "    std::array<ModeProfile, 6> strike;", "    std::array<ModeProfile, 2> rub;", "};",
             "inline constexpr std::array<BowlProfile, 7> profiles{{"]
    for note, midi in NOTES:
        strike, rub, rise = analyse(args.samples / f"{note}3 Short.wav", args.samples / f"{note}3 Long.wav", midi)
        lines.append(f"    {{{midi}, {rise:.3f},")
        for modes, count in ((strike, 6), (rub, 2)):
            values = ["{" + ", ".join(f"{n:.6f}" for n in mode) + "}" for mode in modes]
            lines.append("     {{" + ", ".join(values + ["{}"] * (count - len(values))) + "}}" + ("," if count == 6 else "},"))
        print(f"MIDI {midi}: {strike[0][0]:.2f} Hz, T60 {np.log(1000)/strike[0][1]:.1f} s, {len(strike)} strike modes, rub {[round(m[0], 2) for m in rub]}")
    lines.extend(["}};", "} // namespace crystal", ""])
    args.output.write_text("\n".join(lines), encoding="utf-8")


if __name__ == "__main__":
    main()

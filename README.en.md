# SONFORM Resona

[中文](README.md) · **English**

SONFORM Resona is a physically modeled crystal singing bowl instrument by WTdusk. It synthesizes the bowl’s resonances in real time, from a short strike to a sustained rub that gradually brings out the overtones.

**Windows x64 · VST3 and standalone · v0.1.0**

[Download the 0.1.0 installer](https://github.com/WTdusk/sonform-resona/releases/tag/v0.1.0)

## Screenshots

![SONFORM Resona 0.1.0 showing the excitation panel, playable bowl, sound controls, and MIDI keyboard](docs/images/resona-interface.png)

<details>
<summary>Effects panel and standalone window</summary>

![SONFORM Resona six-stage effects panel](docs/images/resona-effects.png)

![SONFORM Resona standalone window with audio and MIDI settings in the title bar](docs/images/resona-standalone-header.png)

</details>

## Installation

1. Download the Windows x64 setup program. Select VST3, standalone, or both, and choose a folder for each component.
2. For **VST3**, choose a folder your DAW scans. Rescan plug-ins and load **SONFORM Resona** on an instrument track.
3. Launch the **standalone app** from the Windows Start menu. Open audio and MIDI settings in the title bar, or click the bowl to audition C4.

The installer includes corresponding source and license files. The installer is unsigned. A SHA-256 checksum is available on the release page.

## Playing

- **Strike** responds to MIDI velocity and rings out after note-off. **Rub** builds resonance while you hold a note and supports MIDI CC64 sustain. Use **C0** (MIDI 12) and **C♯0** (MIDI 13) to switch between them.
- **Standard A440** aligns the main resonance to MIDI pitch. **Bowl Tuning** keeps each bowl’s measured pitch offset. Shape the sound with excitation brightness, decay, damping, and stereo width.
- Open **FX** for Gain EQ, Cut / Shelf, Compress, Granular, Delay, and Reverb. Effects start bypassed. **INIT FX** resets their controls and clears effect tails.

## Build from source

On Windows, install CMake 3.22 or later and the Visual Studio **Desktop development with C++** workload. The repository includes JUCE and the modal parameters used for synthesis. Run these commands from the repository root.

```powershell
cmake -S "Projects/Crystal Bowl Modeling" -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The VST3 and standalone outputs are in `build/CrystalBowl_artefacts/Release`. See [modeling notes (Chinese)](docs/modeling.md) for implementation details.

## License

SONFORM Resona is licensed under [GNU AGPL-3.0-only](LICENSE.md). JUCE 9.0.2 is used under [its AGPLv3 option](JUCE-9.0.2/LICENSE.md). Bundled dependencies retain their license notices.

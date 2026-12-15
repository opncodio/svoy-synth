# Svoy Synth

Svoy Synth is a desktop software synthesizer written in C++17. It supports up to
eight simultaneous voices, each with two oscillators and an ADSR envelope. Play
with the computer keyboard or click and drag across the on-screen piano.

![Svoy Synth showing the oscillator and envelope controls above the on-screen piano](docs/svoy-synth.png)

## About the project

Svoy Synth is the second standalone application developed as part of Svoy DAW,
an educational open-source project exploring audio programming and music
software development through live streams.

The project demonstrates polyphonic sound synthesis, oscillators, ADSR
envelopes, real-time audio processing, and communication between the graphical
interface and the audio thread.

Our long-term goal is to gradually develop a digital audio workstation by
exploring and building its individual components.

[Watch the second development stream on YouTube (in Russian)](https://www.youtube.com/live/DmvvEpNPFUQ).

## Build and run

The build requires CMake 3.16 or later, a C++17 compiler, and GLFW. Running the
app requires a graphical session with OpenGL 3.3 support and an audio output
device. Dear ImGui and miniaudio are included in the repository.

### Windows (MSYS2 UCRT64)

Run these commands in the UCRT64 shell from the repository root.

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,glfw}
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/synth.exe
```

### Debian and Ubuntu

```sh
sudo apt install build-essential cmake libglfw3-dev libgl-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/synth
```

## Controls

| Control | Action |
| --- | --- |
| `A Z S X D C F V G B H N J M K` | Play the notes from B3 to C♯5 at the default octave. The on-screen piano shows the mapping. |
| `1`–`4` | Select Sine, Saw Lead, Pluck, or Pad. |
| Up / Down | Shift the keyboard by one octave, up to two octaves in either direction. |
| Panic | Release all active notes. |
| Esc | Exit the app. |

Choose sine, triangle, saw, or square for each oscillator. **Blend** shifts the
mix from oscillator A to B, and **Detune** adjusts oscillator B relative to A in
cents. Attack, decay, sustain, and release shape each note. Sound settings and
octave changes apply to new notes.

## License

Svoy Synth is licensed under the [MIT License](LICENSE). Bundled dependencies
have their own license terms.

- Dear ImGui 1.93.2 WIP. See [its MIT license](imgui/LICENSE.txt).
- miniaudio 0.11.26. See the license terms at the end of [miniaudio.h](miniaudio.h).

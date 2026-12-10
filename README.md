# FH Oscilloscope

Analog-style CRT oscilloscope for your DAW, by Faderhaus (VST3, Windows). The whole window is the instrument: a worn
housing, a round-cornered phosphor tube with graticule, real-feeling knobs, toggle switches and lamps.

![FH Oscilloscope](shots/pro-dunkel.png)

## Features

- **Display modes:** Y-T with a stable trigger (level, slope, auto/normal), X-Y (L = x, R = y) for oscilloscope
  music and vector art, and M/S (rotated 45°, mono is vertical).
- **Readable at a glance:** auto gain fits the picture to the screen, auto time base shows two periods of the
  detected pitch, the stable trigger locks periodic sounds in place, and a Detail control calms down dense mixes.
- **Real tube look on the GPU:** every sample is drawn as a thin beam segment, brightness follows the beam speed
  (slow spots and crossings glow brighter, fast lines stay thin), short phosphor afterglow, a narrow gaussian glow
  with a slightly larger halo around bright spots, band-limited sub-sample interpolation. Phosphors P1, P31,
  P7 (blue-white trace, amber afterglow), P3 amber and P11 blue.
- **Sound-reactive figures:** wireframes (cube, pyramid, sphere, car, text or your own SVG/OBJ) are moved by the
  music - level sets size and spin, kicks make them pulse and turn, bass bulges them, highs make the edges shimmer,
  stereo tilts them. In silence they stand still.
- **Audio passes through bit-exact** in every mode, zero latency. The figures never make a sound.
- **10 factory presets** in three categories: Scope, X-Y Art and Figures.
- **FH Scope Link:** other Faderhaus plugins (FH Viewer) can show the scope picture - see `kit/FhScopeLink.h`.

English by default, German in the menu. Light (beige) and dark (graphite) housing follow Windows or the menu.
Resizable window.

## Build

    cmake -S . -B build -A x64
    cmake --build build --config Release --parallel 2

Tests: `build\PbOscilloscopeTest_artefacts\Release\PbOscilloscopeTest.exe` (beam, trigger, figures, link) and
`build\Release\PbOscilloscopePluginTest.exe` (whole plugin, bit-exact pass-through). Editor pictures: `shots.ps1`.

`kit/` and `design/` are copies of the shared Faderhaus kit and design system.

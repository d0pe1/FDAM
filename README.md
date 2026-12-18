# FDAM: Fenomenal Drums Assortment Mother

A VCV Rack 2 percussion voice. One FDAM is one voice with its own 16-step
sequencer; two side by side make the double (patch A's TRIGGER, VELOCITY and
PITCH outputs into B to play both voices from one sequence).

The voice follows the published DFAM functional topology (see
`docs/DFAM-REFERENCE.md`): two oscillators (triangle/square) with linear FM
1 -> 2 and hard sync, one VCO envelope with a signed amount per oscillator, a
mixer of VCO 1, noise (or external audio) and VCO 2, a 4-pole ladder with LP/HP,
its own envelope and noise modulation, and a VCA envelope with fast/slow attack.
Velocity scales all three envelopes. It is a functional design from published
documentation, not a circuit clone, and not affiliated with Moog.

FDAM additions: 16 steps with length, direction (forward, backward, pendulum,
random), per-step gates, a reset input, CV addressing (clocked, direct, offset,
interpolated), a curve control for the pitch envelope, and a parallel path
that adds the unfiltered mix after the filter.

## Layout

- `dsp/include/fdam/`: the DSP, header-only, no Rack dependency
- `tests/test_dsp.cpp`: headless tests (the reference checklist, band-limiting,
  sequencer, CPU)
- `rack/`: the Rack plugin

## Build and test (MSYS2 MINGW64)

```
g++ -std=c++17 -O2 -Wall -Idsp/include tests/test_dsp.cpp -o build/test_dsp.exe -static
./build/test_dsp.exe
make -C rack RACK_DIR=/c/temp/GitHub/vcv-lab/vendor/Rack-SDK
```

Do not `make install`: it copies into the production Rack user folder.

## Editing steps

Click a step button to select it (blue). PITCH and VELOCITY edit the selected
step, GATE toggles it. Red marks the playing step, green the steps whose gate is
on. The display shows the selected step.

## License

GPL-3.0-or-later.

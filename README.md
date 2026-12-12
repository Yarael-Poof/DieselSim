# DieselSim

A desktop simulator of common-rail turbodiesels and their ECU: a 2.0 TDI inline-4 and a 2008 Volvo D5 inline-5. You can edit the usual diesel tuning maps and hear the result.
All engine sound is **synthesised live from the simulation**, with no recorded samples.

## Build

Requirements: Visual Studio 2022 Build Tools (C++), CMake 3.22+ and git. JUCE 8.0.9 is downloaded automatically.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --target DieselSim
.\build\DieselSim_artefacts\Release\DieselSim.exe
```

### VS Code

Open the folder in VS Code and install the recommended extensions (C/C++ and CMake Tools). Then:
- **Ctrl+Shift+B** builds the app in Debug (configures with the `vs2022` preset first).
- **F5** with *Debug DieselSim* builds and starts it under the debugger. *Debug DieselSim (autostart)* asks for an engine and cranks it straight away; *Debug headless tool* runs `table` or `sweep`.
- Other tasks (Release build, headless table, clean) are under **Terminal > Run Task**.

The presets live in `CMakePresets.json` (`vs2022`, `vs2022-core`, and `ninja-core` for Linux/macOS), so the CMake Tools status bar and the command line use the same settings.

Command-line options: `--autostart` (ignition on and crank), `--engine=N|id` (0 or `vw_20tdi_140`, 1 or `volvo_d5_185`), `--volume=0.5`, `--tab=N` (0 Maps, 1 Parameters, 2 Mixer, 3 Dyno).

## Using it

Choose the engine with the **Engine** box at the top left. Swapping switches the ignition off and loads that engine's stock calibration.

1. Press **Ignition**. The in-tank lift pump primes for about 2.5 s; you can hear it.
2. Hold **START** until the engine catches (rail pressure has to build first).
3. Drag the **pedal**, or hold **Space** to floor it.
4. To make power, pick **Dyno: hold rpm** or open the **Dyno** tab and press **Run sweep**. Press **Store as baseline**, change the tune, then sweep again to compare.
5. **Save tune / Load tune** write `.dtune` JSON files. A tune records which engine it is for; loading it swaps to that engine. Older tunes without an engine field load as 2.0 TDI tunes.

### Engines
| | 2.0 TDI 140 | Volvo D5 (D5244T4, 2008) |
|---|---|---|
| Layout | inline-4, 1968 cc, 16.5:1 | inline-5, 2401 cc, 17.3:1 |
| Firing order / interval | 1-3-4-2, every 180 deg | 1-2-4-5-3, every 144 deg |
| Stock output (sim) | 323 Nm, 142 PS | 404 Nm (2000-2750 rpm), 185 PS at 4000 rpm |
| Firing frequency at idle | 28 Hz (820 rpm) | 33 Hz (780 rpm) |
| Free inertial forces | 2nd-order vertical force | 1st- and 2nd-order rocking couples |

Each engine is an `EngineSpec` in `src/core/EngineSpec.cpp`: geometry, firing order, crank inertia, fuel system and turbo capacity, exhaust manifold runner timing, sound resonances and the stock calibration curves. The physics, ECU and sound all read from it, so adding an engine means adding a spec. For the D5, the displacement, compression ratio, firing order and power and torque figures are published values. The runner timing, pump layout and block and body resonances are estimates.

The D5's off-beat warble is not a sample: it comes from its 2.5-order firing, unequal manifold runners (cylinders 1 and 5 are furthest from the turbo) and the inline-5's unbalanced rocking couple.

### Maps
| Map | Axes | What it does |
|---|---|---|
| Driver's wish | rpm × pedal | Requested fuel (mg/stroke) |
| Smoke limiter | rpm × MAF | Fuel ceiling for the measured air mass |
| Torque limiter | rpm | Absolute fuel ceiling; sets the torque curve |
| Boost target | rpm × IQ | Manifold pressure target (mbar abs) |
| Boost duty pre-control | rpm | Feed-forward actuator duty under the boost PID |
| Injection timing (SOI) | rpm × IQ | Start of main injection, deg BTDC |
| Rail pressure target | rpm × IQ | Common-rail pressure |
| EGR rate | rpm × IQ | Exhaust gas recirculation |
| Start quantity | rpm | Fuel while cranking |

The Parameters tab holds the scalars: idle speed and PI gains, rev limiter (soft/hard), max injection duration, injector calibration, pilot injection, boost PID gains, boost target cap, single-value boost limit, deviation monitors, EGR on/off, and hardware: VNT or wastegate turbo, turbo size, wastegate spring, injector size, pump size, intercooler, DPF, exhaust type, cylinder imbalance and N75 frequency.

The ECU behaves like a real one:
- Exceeding the boost limit, or running too far over target, logs **P0234** and puts the engine in **limp mode**.
- Asking for more rail pressure than the pump can deliver logs **P0087**.
- Fitting bigger injectors without changing *Injector flow calibration* over-fuels the engine.
- A big fuel request can be silently clipped by the *Max injection duration* limit.

## Sound components (Mixer tab: solo or mute each one)
- **Combustion / block**: premixed-burn knock (stronger with long ignition delay, advanced timing or no pilot) strikes a bank of engine-block resonances, plus diffusion-burn roar and a low gas-force thump.
- **Body / mounts (low end)**: structure-borne sound. The cylinder-pressure torque pulses and the engine's free inertial forces rock the block on its mounts and drive the body: a cabin boom resonance, a floor-panel mode and broadband low-frequency response. It dominates the **In the cabin** listener position.
- **Exhaust**: per-cylinder blowdown pulses (arriving at the turbine after each cylinder's runner delay), damped by the turbine (wastegate bypass lets raw pulses through), then the DPF, a pipe waveguide whose delay follows gas temperature, the silencer (stock, sport or straight pipe) and turbulent flow noise. Below about 160 Hz the pulse stream itself is mixed in, not just its derivative, which gives the chuff at the firing frequency.
- **Intake**: suction pulses through Helmholtz and runner resonances, plus induction hiss.
- **Turbo**: shaft-order whistle that tracks the simulated shaft speed, blade-pass tone at low speed, compressor hiss, turbine whoosh, and surge flutter.
- **Wastegate / N75**: bypass flow hiss, flap rattle when barely open, and N75 solenoid clicks at the PWM frequency.
- **Injectors**: solenoid armature clicks on opening and closing of the pilot and main injections, each injector with its own tuning.
- **Fuel pump**: high-pressure plunger valve ticks and body whine, metering-valve PWM whine, electric lift pump (motor hum, commutator whine, brushes).
- **Valvetrain / belt** and **Starter**: valve-closing ticks, belt whine, starter ring-gear mesh whine and solenoid clunk.

The **Listen** selector mixes for the engine bay, behind the tailpipe or the cabin.

## Layout
- `src/core`: tune data (maps and parameters, with lock-free cells), ECU, engine physics (crank, air path, turbo power balance, rail hydraulics, combustion, EGT) and the simulator (dyno, telemetry). Pure C++, no JUCE.
- `src/audio`: DSP primitives and the `EngineSound` synthesiser. It steps the simulator once per audio sample, so the sound is locked to crank angle.
- `src/app`: JUCE GUI.
- `tools/headless.cpp`: `dieselsim_headless table | sweep | render out.wav [listener] [turbo] [--engine=N|id] [--solo=component]`, for calibration and regression checks without the GUI. `render` prints per-component RMS levels, then the mix level in five bands (<50, 50-120, 120-400, 400-2k, >2k Hz) and the peak for each segment of the scripted drive.

Fast core-only build: `cmake -S . -B build-core -DDIESELSIM_BUILD_APP=OFF`.

## Status

The 2.0 TDI calibration gives about 323 Nm and 142 PS, similar to a stock 2.0 TDI 140. The D5 calibration gives about 400 Nm from 2000 to 2750 rpm and 185 PS at 4000 rpm, matching the published figures. Sound levels were balanced from measured RMS, not by ear, so expect to adjust the mixer and the per-component constants (`kScale` and the filter and mode tables in `EngineSound.cpp`) while listening.

# ITG STROBO TUNER (DSP)

![ITG STROBO TUNER screen](images/screen.png)

A **±0.1 cent** high-precision digital strobe tuner Sound Module (`.rpk`) for **Resona Box**.  
Combining a DC blocker + 4th-order Butterworth low-pass prefilter, 6× decimated YIN fundamental tracking, and 48 kHz I/Q quadrature demodulation, it provides fast, rock-solid tuning across standard 6-string guitars, **7-string Low B (`61.74 Hz`)**, **4-string bass Low E (`41.20 Hz`)**, and **5-string bass Low B (`30.87 Hz`)**.

## Recommended Connection: Parallel Tuner Out

> **Recommended Setup:** Rather than placing Resona Box inline in your main audio chain, connect it to a **Tuner Out (parallel split)** from your switcher, volume pedal, or buffered splitter.  
> Because your dry guitar/bass signal never passes through additional AD/DA stages, you maintain **zero added latency** and **100% uncolored analog/rig tone** live and in the studio.

### Serial (Inline) Usage (MUTE / THRU)
When wired **in series** on a pedalboard without a parallel splitter, switch between **THRU** and **MUTE** depending on your workflow:
- **`THRU` (Default: `0`)**: Passes your clean dry instrument signal uninterrupted for audible tuning checks or always-on bypass pass-through.
- **`MUTE` (`1`)**: Completely silences audio output with a clickless 5 ms fade for silent stage tuning.

## Companion Box App

- **ITG STROBO TUNER** `0.6.0` (`org.itg.strobo-tuner-box`) — renders the full 4×7 Vernier C-Arc Negative LCD UI with preset themes, white `±0.5c` note lock, `DROP` display offset, `STR` string guide, extra-large cent readout, persistent settings across power cycles, and synchronized front-panel **RGB Status LED**.

## Standalone Encoder Controls

| Control | Gesture | Function | Range / Behavior |
| --- | --- | --- | --- |
| **SELECTOR** (Upper) | Turn | Adjust **REF PITCH** | `425.0 Hz` – `455.0 Hz` (`0.5 Hz` step, default `440.0 Hz`) |
| **CUSTOMIZE** (Lower) | Turn | Switch **PRESET** | `0` – `5` (Select among the 6 tuning temperament modes) |
| **CUSTOMIZE** (Lower) | Click | Toggle **MUTE / THRU** | `THRU` (clean dry pass-through) ↔ `MUTE` (silent output) |

## Parameters

| Index | Label | Range | Default | Unit | Description |
| --- | --- | --- | --- | --- | --- |
| `0` | **MUTE** | `0` – `1` | `0` | — | `0` = THRU (clean pass-through), `1` = MUTE (silent) |
| `1` | **REF PITCH** | `425.0` – `455.0` | `440.0` | `Hz` | Reference `A4` pitch calibration (`0.5 Hz` increments) |
| `2` | **PRESET** | `0` – `5` | `0` | — | Sweetened / temperament tuning preset selector |

---

## Tuning Preset Specifications (6 Modes)

| Index | Preset Name | UI Label | Target / Use Case | Cent Offsets ($\Delta c$) |
| --- | --- | --- | --- | --- |
| `0` | Equal Temperament | `EQU` / `EQUAL` | Standard 12-Tone Equal Temperament | All notes `0.0` cent |
| `1` | Buzz Feiten Open | `BFT` / `BFTS OPEN` | Buzz Feiten equipped guitars (open-string tuning) | E: `-2.0`, A: `-2.0`, D: `-2.0`, G: `-2.0`, B: `-1.0` (others `0.0`) |
| `2` | Buzz Feiten 12F | `B12` / `BFTS 12F` | Buzz Feiten equipped guitars (12th-fret intonation) | G: `+1.0`, B: `+1.0` (E, A, D, and others `0.0`) |
| `3` | Sweetened Guitar | `GTR` / `SWEET GTR` | General electric/acoustic guitar chord sweetening | E: `-2.4`, A: `-2.0`, D: `-1.6`, G: `-1.2`, B: `-1.8` (others `0.0`) |
| `4` | Bass Sweetened | `BAS` / `SWEET BASS` | 4-string & 5-string bass inharmonicity compensation | B: `-3.0`, E: `-2.5`, A: `-1.5`, D: `-0.5`, G: `0.0` (others `0.0`) |
| `5` | 7-String Guitar | `7ST` / `7-STRING` | 7-string & downtuned guitar low-string sharpness control | B: `-3.5`, E: `-2.8`, A: `-2.0`, D: `-1.6`, G: `-1.2` (others `0.0`) |

---

## Technical Specifications

- **Sample Rate:** `48 kHz` (`MONO`)
- **Precision:** `±0.1 cent` resolution (numeric cent readout updates at **`4 Hz`** for crisp legibility while the Vernier C-Arc strobe tracks phase smoothly)
- **DSP Pipeline:** `15 Hz` DC-block + 4th-order Butterworth LPF (`1.45 kHz`) → 6× decimated `8 kHz` YIN fundamental detection → `48 kHz` 32-bit NCO I/Q quadrature demodulation
- **Memory Footprint:** ~`6.6 KB` state in Fast SRAM (zero heap allocation, no large delay buffers)

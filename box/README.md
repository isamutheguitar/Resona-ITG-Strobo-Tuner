# ITG STROBO TUNER (Box App v0.6.0)

![ITG STROBO TUNER Box App screen](images/screen.png)

A dedicated full-screen (`320×172` RGB565) digital strobe tuner **Box App** for **LIVTRA Resona Box**, paired with **ITG STROBO TUNER DSP** (`org.itg.strobo-tuner-dsp`). Version `0.6.0` introduces a **Peterson StroboStomp HD / Mini**–inspired **Negative LCD UI** featuring a **4-inner / 7-outer Vernier C-Arc** strobe ring, preset-linked LED backlight color themes, an extra-large cent readout, white in-tune note lock (`±0.5 cent`), `-6` to `+5` semitone `DROP` transposition, `STR` string-number guide mode, and unified `ITG` boot splash logo (`itg_splash.h`).

## Setup (DSP Pack + Box App)

1. Install **`org-itg-strobo-tuner-dsp.rpk`** (`1.0.0`) into Resona Box storage (Packs / Presets).
2. Install **`org-itg-strobo-tuner-box.rpk`** (`0.6.0`) as the active Box App.
3. On boot, the App registers the `ITG` boot splash animation, binds `ITG STROBO TUNER` DSP automatically, restores your persistent parameters (`MUTE/THRU`, `PRESET`, `REF PITCH`, `DROP`, `NOTE/STR`), and starts in **THRU** (bypass audio pass-through) ready state.

## Recommended Connection & Bypass / MUTE Usage

> **Parallel Setup (Zero Latency):** Feeding Resona Box from a switcher, volume pedal, or buffered splitter **Tuner Out** keeps the tuner completely outside your main signal chain.

- **Inline Usage (`THRU` by default / `MUTE` toggle):**
  - **`THRU` (`[MUTE]` dim, default)**: Cleanly passes dry instrument audio straight through (`P_MUTE = 0`).
  - **`MUTE` (`[MUTE]` lit under Note)**: Clicklessly silences output for live silent tuning (**`CUSTOMIZE` click** or external footswitch / MIDI CC 80).

## 4×7 Vernier C-Arc Display & Color Themes

- **Left Column (Vernier C-Arc & Note Block):**
  - **4-Inner / 7-Outer C-Arc (`190°` span, `126°–316°`)**: Both rings share the same angular velocity driven smoothly by demodulated pitch error. Outer fine segments (`7` across `190°`, `27.14°/period`) give crisp `0.1 cent` drift sensitivity, while inner coarse segments (`4` across `190°`, `47.50°/period`) prevent aliasing at large pitch offsets. Locks completely stationary within **`±0.1 cent`** and holds the last note/octave on silence.
  - **Main Note, `#`/`b`, `DROP`, Octave/String & `[MUTE]`**: Center 7-segment Note + `#` + Octave (or String `1–7` in `STR` mode) turns **White (`0xFFFF`)** when tuned within **`±0.5 cent`**. `[MUTE]` badge sits directly below the Note. `DROP` (`-6` to `+5` semitones) appears in the left inner pocket.
- **Right Column (`OFFSET`, Extra-Large Cents, `CONCERT A`):**
  - Compact **3-digit 14-segment `OFFSET`** badge at top right (`EQU`, `BFT`, `B12`, `GTR`, `BAS`, `7ST`).
  - **Extra-large (`31×60 px`) 7-segment Cent Readout** across center right (`+0.0c` / `-0.3c`), updated cleanly at `4 Hz`.
  - Compact **`CONCERT A` (`425.0–455.0 Hz`)** readout at bottom right.
- **Preset-Linked Color Themes & Front RGB LED:**
  - `EQU` / `BFT` / `B12`: Amber Orange (`0xFC40`)
  - `GTR`: Neon Green (`0x7780`)
  - `BAS`: Cyan Blue (`0x063F`)
  - `7ST`: Vivid Yellow (`0xFFE0`)
  - **RGB Status LED**: Yellow-Green = In Tune (`±0.5c`), Red = Flat (`< -0.5c`), Blue = Sharp (`> +0.5c`), Standby Dim Cyan (`THRU`) / Dim Red (`MUTE`).

## Hardware & MIDI Controls

| Control | Gesture | Function | Range / Behavior |
| --- | --- | --- | --- |
| **SELECTOR** (Upper) | Turn | Switch **OFFSET** Preset | `EQU` / `BFT` / `B12` / `GTR` / `BAS` / `7ST` |
| **SELECTOR** (Upper) | Click | Toggle **Display Mode** | `NOTE` (Note + Octave) ↔ `STR` (String Guide) |
| **CUSTOMIZE** (Lower) | Click | Toggle **MUTE / THRU** | `THRU` (bypass pass-through) ↔ `MUTE` (silent) |
| **CUSTOMIZE** (Lower) | Long Press | Switch **Edit Target** | `CONCERT A` (`425.0–455.0 Hz`) ↔ `DROP` (`-6..+5`) |
| **CUSTOMIZE** (Lower) | Turn | Adjust Selected Target | `CONCERT A` in `0.5 Hz` steps or `DROP` in `1 st` steps |
| **Footswitch** (`KEY >= 2`) | Press | Toggle **MUTE / THRU** | Optional external footswitch support |

### MIDI CC Mapping
- **CC 80:** `MUTE / THRU` (`0–63` = THRU, `64–127` = MUTE)
- **CC 81:** `PRESET` (`0–5` scaled across `0–127`)
- **CC 82:** `CONCERT A` (`425.0–455.0 Hz` scaled across `0–127`)

---

## Tuning Preset Specifications (6 Modes)

| Index | Preset | 14-Seg Tag | Color | Cent Offsets ($\Delta c$) |
| --- | --- | --- | --- | --- |
| `0` | Equal Temperament | `EQU` | Amber Orange (`0xFC40`) | All notes `0.0` |
| `1` | Buzz Feiten Open | `BFT` | Amber Orange (`0xFC40`) | E: `-2.0`, A: `-2.0`, D: `-2.0`, G: `-2.0`, B: `-1.0` |
| `2` | Buzz Feiten 12F | `B12` | Amber Orange (`0xFC40`) | G: `+1.0`, B: `+1.0` |
| `3` | Sweetened Guitar | `GTR` | Neon Green (`0x7780`) | E: `-2.4`, A: `-2.0`, D: `-1.6`, G: `-1.2`, B: `-1.8` |
| `4` | Bass Sweetened | `BAS` | Cyan Blue (`0x063F`) | B: `-3.0`, E: `-2.5`, A: `-1.5`, D: `-0.5`, G: `0.0` |
| `5` | 7-String Guitar | `7ST` | Vivid Yellow (`0xFFE0`) | B: `-3.5`, E: `-2.8`, A: `-2.0`, D: `-1.6`, G: `-1.2` |

---

## Changes

- **0.6.0**:
  - Overhauled UI to Peterson-style Negative LCD layout with a precomputed LUT **4-inner / 7-outer Vernier C-Arc** strobe ring and preset-linked glow colors (`EQU`/`BFT`/`B12`, `GTR`, `BAS`, `7ST`).
  - Positioned `[MUTE]` indicator beneath the main 7-segment Note, compacted `OFFSET` and `CONCERT A` (~70% scale), and enlarged the cent deviation readout (`31×60 px` digits).
  - Added white note-lock highlight (`±0.5 cent`), `-6..+5` `DROP` transposition display, and `STR` string-number guide mode while keeping pitch detection logic unchanged.
  - Changed startup/default state to `THRU` (`MUTE` off) with `CUSTOMIZE` click toggle for reliable bypass pass-through on Resona Box hardware.
  - Retained `itg_splash.h` boot splash integration.
- **1.0.1**: Applied unified `itg_splash.h` boot splash screen.
- **1.0.0**: Initial dedicated Box App paired with `org.itg.strobo-tuner-dsp`.

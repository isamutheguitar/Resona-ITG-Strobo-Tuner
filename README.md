# Resona-ITG-Strobo-Tuner

<p align="left">
  <img src="box/images/cover.jpg" alt="ITG STROBO TUNER Cover" width="220" />
  <img src="box/images/screen.png" alt="ITG STROBO TUNER Box App" width="409" />
</p>

High-precision `±0.1 cent` digital strobe tuner **DSP Sound Module** and **Resona Box App** (`v0.6.0`) for the **LIVTRA Resona Box**.

Combines a 6× decimated YIN fundamental pitch detector and 48 kHz I/Q quadrature demodulator with a Peterson-style **Negative LCD UI**, featuring a precomputed-LUT **4-inner / 7-outer Vernier C-Arc** strobe ring, preset-linked glow colors (`EQU`, `BFT`, `B12`, `GTR`, `BAS`, `7ST`), extra-large cent readout, white in-tune lock (`±0.5 cent`), `-6` to `+5` `DROP` transposition display, `STR` string-number guide mode, `THRU`-by-default inline bypass pass-through, and the unified `ITG` boot splash (`itg_splash.h`).

---

## Repository Structure

```text
Resona-ITG-Strobo-Tuner/
├── dsp/       # Sound Module (org.itg.strobo-tuner-dsp v1.0.0)
├── box/       # Companion Box App (org.itg.strobo-tuner-box v0.6.0)
└── LICENSE    # GNU General Public License v3.0
```

- **DSP Sound Module (`dsp/`)**: See [`dsp/README.md`](dsp/README.md) for the DSP pipeline, preset cent offset tables (`EQU`, `BFT`, `B12`, `GTR`, `BAS`, `7ST`), and standalone parameters (`MUTE`, `REF PITCH`, `PRESET`).
- **Box App (`box/`)**: See [`box/README.md`](box/README.md) for the `v0.6.0` 4×7 Vernier C-Arc UI layout, encoder/footswitch/MIDI controls, and release changelog.

---

## Controls Quick Reference (`box/` v0.6.0)

| Control | Gesture | Function |
| --- | --- | --- |
| **SELECTOR** (Upper) | Turn | Switch `OFFSET` preset (`EQU` / `BFT` / `B12` / `GTR` / `BAS` / `7ST`) |
| **SELECTOR** (Upper) | Click | Toggle `NOTE` ↔ `STR` (String Guide) mode |
| **CUSTOMIZE** (Lower) | Click | Toggle `MUTE` ↔ `THRU` (bypass audio pass-through) |
| **CUSTOMIZE** (Lower) | Long Press | Switch edit target (`CONCERT A` `425.0–455.0 Hz` ↔ `DROP` `-6..+5`) |
| **CUSTOMIZE** (Lower) | Turn | Adjust `CONCERT A` (`0.5 Hz` step) or `DROP` (`1 st` step) |

---

## Building from Source

Requires **LIVTRA Creator Lab (`resona-lab`)** with SDK Platform API 1 (`RBX1` target):

```powershell
# 1. Build & verify DSP Sound Module (.rpk)
cd dsp
resona-lab build .
resona-lab pack build .
resona-lab check .

# 2. Build Companion Box App (.rpk)
cd ../box
resona-lab app build .
```

Install the built `org-itg-strobo-tuner-dsp.rpk` sound module first, then install `org-itg-strobo-tuner-box.rpk` onto your Resona Box.

---

## License

This project is licensed under the **GNU General Public License v3.0 (GPL-3.0)** — see [`LICENSE`](LICENSE) for the complete license text.
Built against the [Resona SDK](https://github.com/LIVTRA-Audio/resona-sdk) (GPL-3.0).

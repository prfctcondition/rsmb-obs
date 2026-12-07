# rsmb-obs

A lightweight, native **RSMB-style (ReelSmart Motion Blur)** video filter plugin for **OBS Studio** on Windows (Direct3D 11), written in C11 (`libobs`) and a single multi-pass HLSL `.effect` shader.

Designed for 1080p60 live streaming and high-mobility gameplay (such as *League of Legends* dashes and fast camera pans) with zero game-process hooks, zero external SDK dependencies, and built-in static HUD protection.

---

## Features

- **Pure `libobs` + HLSL Shader:** Runs natively on any GPU (AMD, NVIDIA, Intel) inside OBS without CUDA, OpenCV, or game-hooking/depth-buffer access.
- **Zero Added Stream Latency:** Uses a 1-frame texture history (`N-1` → `N`) with no frame interpolation or synthetic delay.
- **Hierarchical Sub-Pixel Optical Flow (`1/8 → 1/4`):**
  - Anti-aliased box-filtered Luma pyramid (`TechDownsampleLuma4`, `TechDownsampleLuma8`).
  - Contrast- and distance-gated coarse search (`±40 px` at 1080p) refined with `5×5` quarter-res matching and 1D parabolic sub-pixel interpolation.
  - `3×3` vector medoid outlier rejection and agreement-weighted smoothing (`TechVelocitySmooth`) to eliminate block-matching spikes on repetitive terrain or spell flashes.
- **Cinematic Linear-Light Two-Pass Blur:**
  - `5×5` neighbor-max velocity dilation (`TechVelocityDilate`) so moving champions and projectiles cast a trailing wake over static terrain.
  - Linear-light accumulation in `GS_RGBA16F` along a trailing-biased raised-cosine shutter (`[-0.60, +0.40]`).
  - `9`-tap sub-step convolution pass (`TechMotionBlurPass2`) for step-free motion trails without spatial dithering noise, keeping 8 Mbps H.264/HEVC streams clean.
- **Static HUD & Minimap Guard:** Temporal difference masking keeps minimap, skill bars, health frames, and overlays razor-sharp.
- **Render Deduplication & Zero-Cost Bypass:** Deduplicates capture and flow passes per OBS video tick (`obs_get_video_frame_time()`) when Filters Preview or Projectors are open, and skips all GPU passes when `Blur Intensity` is `0.0`.

---

## Rendering Pipeline

```text
Upstream Source (W x H)
  └─► curr_tex (GS_RGBA)
        ├─► TechDownsampleLuma4  ──► 1/4 Luma (GS_R16F)
        └─► TechDownsampleLuma8  ──► 1/8 Luma (GS_R16F)
              └─► TechMotionCoarse    ──► 1/8 Coarse Flow (±40 px, GS_RG16F)
                    └─► TechMotionRefine   ──► 1/4 Sub-Pixel Flow (GS_RG16F)
                          └─► TechVelocitySmooth ──► 3x3 Medoid + Smooth (GS_RG16F)
                                └─► TechVelocityDilate ──► 5x5 Wake Halo (GS_RG16F)
                                      ├─► TechMotionBlurPass1 (Linear Light, GS_RGBA16F)
                                      └─► TechMotionBlurPass2 (9x Sub-Step → sRGB Output)
```

---

## Parameters

| Setting | Range | Default | Description |
| --- | --- | --- | --- |
| **Blur Intensity (Shutter)** | `0.00 – 3.00` | `1.10` | Virtual shutter strength (`0.00` bypasses the filter). |
| **Blur Quality (Samples)** | `4 – 24` | `12` | Primary directional taps (convolved with 9 sub-steps in Pass 2). |
| **Static HUD Protection Threshold** | `0.000 – 0.060` | `0.012` | Minimum temporal change required to blur; protects static UI elements. |
| **Max Blur Radius (px)** | `5 – 80` | `32` | Clamps displacement in 1080p pixels to prevent smearing on camera snaps. |
| **Edge Preservation** | `0.0 – 20.0` | `6.0` | Suppresses stationary background bleed onto moving foreground objects. |
| **Visualize Motion Vectors (Debug)** | `bool` | `false` | Renders directional motion vectors over darkened footage for HUD calibration. |

### Recommended Tuning (League of Legends 1080p60)

1. Enable **Visualize Motion Vectors (Debug)** in Practice Tool and pan the camera / dash.
2. Adjust **Static HUD Protection Threshold** (`0.010 – 0.018`) until the minimap, skill bar, and HUD frames stay dark while camera pans light up cleanly, then disable Debug.
3. For 8 Mbps Twitch streaming: `Blur Intensity = 0.90 – 1.25`, `Samples = 12`, `Max Blur Radius = 28 – 34`, `Edge Preservation = 6.0 – 8.0`.

---

## Installation (Windows)

### From Release (Recommended)

1. Download `rsmb-obs-v1.0.0-windows-x64.zip` from [Releases](https://github.com/prfctcondition/rsmb-obs/releases/latest).
2. Extract the `rsmb-obs` folder into:
   ```text
   C:\ProgramData\obs-studio\plugins\
   ```
   Resulting layout:
   ```text
   C:\ProgramData\obs-studio\plugins\rsmb-obs\
   ├── bin\64bit\rsmb-obs.dll
   └── data\
       ├── effects\rsmb_motion_blur.effect
       └── locale\en-US.ini
   ```
   *(For portable OBS installs, copy `bin\64bit\rsmb-obs.dll` to `<OBS>\obs-plugins\64bit\` and `data\*` to `<OBS>\data\obs-plugins\rsmb-obs\`.)*

### From Source Build (`build\package`)

```powershell
New-Item -ItemType Directory -Force "C:\ProgramData\obs-studio\plugins\rsmb-obs\bin\64bit", "C:\ProgramData\obs-studio\plugins\rsmb-obs\data" | Out-Null
Copy-Item "build\package\obs-plugins\64bit\rsmb-obs.dll" "C:\ProgramData\obs-studio\plugins\rsmb-obs\bin\64bit\" -Force
Copy-Item "build\package\data\obs-plugins\rsmb-obs\*" "C:\ProgramData\obs-studio\plugins\rsmb-obs\data\" -Recurse -Force
```

Restart OBS Studio, right-click a source → **Filters** → **Effect Filters** → **+** → **RSMB Motion Blur**.

---

## Building from Source

### Requirements
- CMake `3.22+`
- C11 compiler (MSVC / Visual Studio 2022 or LLVM-MinGW UCRT Clang)
- `libobs` development headers & import library (OBS Studio SDK / build tree)

### Build & Package

```powershell
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="C:/path/to/obs-sdk"
cmake --build build --config Release
cmake --install build --prefix build/package
```

With Visual Studio 2022:

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="C:/path/to/obs-sdk"
cmake --build build --config Release
cmake --install build --prefix build/package
```

---

## Project Layout

```text
├── CMakeLists.txt
├── data/
│   ├── effects/
│   │   └── rsmb_motion_blur.effect
│   └── locale/
│       └── en-US.ini
└── src/
    ├── plugin-main.c
    ├── rsmb-filter.c
    └── rsmb-filter.h
```

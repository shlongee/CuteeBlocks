# CuteeBlocks!

A visual block-based **C++** IDE for learning real programming and building **2D/3D games** with **Raylib** — featuring **Easy Blocks** for beginners, **Real Blocks** showing real C++ syntax, live C++ code preview, and **Unity-URP-matched HDR post-processing VFX**.

![Windows](https://img.shields.io/badge/platform-Windows%20(WebGL2%20abstraction%20ready)-blue)
![C++20](https://img.shields.io/badge/C%2B%2B-20-purple)
![License](https://img.shields.io/badge/license-PolyForm%20Noncommercial-orange)

---

## Features

- **Two learning modes:** Switch anytime between **Easy Blocks** (friendly plain-language UI) and **Real Blocks** (real C++ / Raylib syntax).
- **One-click build & run (`F5`):** Auto-downloads **w64devkit (`g++`)** and **Raylib** into `Compilers+Libraries/` on first run — with a minimizable background downloader!
- **Unity-URP-matched VFX:** HDR Bloom pyramid (Karis prefilter + 5-tap bicubic upsample), selective `GlowLayer`, AP1 ACES & Neutral tonemapping, LMS White Balance, LogC Contrast, Shadows/Midtones/Highlights (with optional HDR gain), Vignette, Chromatic Aberration, Screen-Space Lens Flare, standalone Anamorphic Streaks, Film Grain, and a 512-slot particle pool.
- **Showcase example projects:**
  - *Whiskers Goes Fishing :3* (multi-tab ocean mini-game, EN & RU)
  - *Noodle Jump* (vertical neon jumper with spring physics & VFX)
- **Built-in interactive tutorial:** 33 self-healing steps that guide beginners from blank canvas to a playable cat sprite game.
- **Customizable & translatable:** Built-in *Twilight Dark* and *Cutee Light* themes, shareable `Themes/*.json`, community `languages/*.json` (English & Russian included), and JSON block packs (`packs/*.pack.json`).

## Quick Start (Windows)

1. Download **`CuteeBlocks-win64.zip`** from the [Releases](https://github.com/shlongee/CuteeBlocks/releases) page.
2. Unzip the `CuteeBlocks/` folder anywhere you like and run **`CuteeBlocks.exe`**.
3. Pick your language, theme, and starting mode on first launch.
4. Click **Start Interactive Tutorial**, or load an example from **File → Examples**, and press **`F5`** to compile and play!

## Building from Source

Requirements: **CMake 3.24+**, a **C++20** compiler (MSVC / Visual Studio 2022+ or MinGW), and an Internet connection for `FetchContent` (`SDL3`, `nlohmann_json`, `Dear ImGui`, `ImGuiColorTextEdit`).

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

## Contributing & Translations

- Translations live in `languages/*.json` (drop a new `.json` file next to `en.json` and `ru.json` to add a language!).
- Custom block packs live in `packs/*.pack.json`.
- Custom themes live in `Themes/*.json`.
- Check the **"Do not suggest updating these files anymore"** box if you want to keep your own edits to built-in packs or languages.

## Get Official Builds & Support

Official pre-built Windows releases (with auto-packaged assets and easy updates)
support ongoing development:
- **itch.io:** `https://shlongee.itch.io/` *(Buy official build / supporter edition)*
- **Boosty (RU / Intl):** ``
- **Ko-fi:** ``
- **GitHub Sponsors:** ``

## License

- Core IDE source code is licensed under **PolyForm Noncommercial 1.0.0** — free to read, learn from, and use non-commercially; **commercial use, resale, and monetization by third parties are not permitted** without a separate commercial license. See [LICENSE](LICENSE).
- Brand, mascots, artwork, and original audio are **All Rights Reserved**. See [ASSET_LICENSE.md](ASSET_LICENSE.md).
- Third-party libraries are listed in [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt).

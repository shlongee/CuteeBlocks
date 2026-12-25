# How CuteeBlocks! Works Inside

Architecture guide covering execution order, module layout, block tree invariants, GPU SDF rendering, code generation, and Unity-URP-matched post-processing VFX.

---

## App Execution Order

1. **Startup (`src/main.cpp` — `SDL_AppInit`):**
   - Uses `SDL_MAIN_USE_CALLBACKS` so Windows and WebGL2/Emscripten share one lifecycle entry point.
   - Initializes SDL3 video, creates an OpenGL 3.3 Core (or ES 3.0 / WebGL2) window + context, starts Dear ImGui docking, calls `loadAppSettings()` (guarding `settings.loaded` so an early failure cannot wipe `settings.json`), applies theme colors, loads the 3 embedded fonts (`Rubik-Medium`, `Nunito-SemiBold`, `JetBrainsMono-Regular`) + OS fallback fonts, compiles the SDF shader (`canvasRenderer.init()`), loads `packs/*.json` and `languages/*.json` (checking for outdated defaults), initializes `ImGuiColorTextEdit`, and starts a blank project.
2. **Per-Frame Loop (`SDL_AppEvent` + `SDL_AppIterate`):**
   - `SDL_AppEvent` forwards OS events to ImGui and opens the unsaved-changes guard when closing a dirty project.
   - `SDL_AppIterate` updates window placement & borderless state, polls async theme/project file dialogs and toolchain downloads (`updateSetupPlaque`), runs `renderEditorUI()`, renders ImGui + SDF callbacks, clears the full viewport (`glDisable(GL_SCISSOR_TEST)` first), and swaps buffers.
3. **Shutdown (`SDL_AppQuit`):**
   - Calls `cleanupEditor()` (saves settings only if `settings.loaded`, shuts down SDF GL resources, kills/cleans game process, destroys mutexes, joins download worker), then tears down ImGui, GL context, and window in reverse order.

---

## Project File Map

- `src/main.cpp` — SDL3 lifecycle callbacks, font loading, window placement & borderless hit-testing
- `src/CuteeUtils.h` — Hex & Raylib color parsing, UTF-8 case-folding/counting, parent directory probe & atomic file writes
- `src/editor/Editor.h` — Core block/tree structs and grouped `EditorState` sub-states (`history`, `interaction`, `textEdit`, `camera`, `tabBar`, `sidebar`, `codePane`, `status`, `settings`, `window`, `project`, `modals`)
- `src/editor/CuteeTheme.h/.cpp` — Twilight Dark, Cutee Light & Custom themes preserving `baseIsLight`, C++ syntax palette & `drawBoldText`
- `src/editor/Localization.h/.cpp` — Community `languages/*.json` discovery, prefix-based OS locale detection & outdated default detection
- `src/editor/Settings.h/.cpp` — Atomic `settings.json` persistence and `Themes/*.json` import/export/overwrite/revert
- `src/editor/ProjectIO.h/.cpp` — Versioned `.json` project serialization (preserving `BlockKind`, branch slot types & missing-pack placeholders), link validation & unsaved-changes guards
- `src/editor/BlockSymbols.h/.cpp` — Dynamic symbol discovery, color swatches, numeric `'f'` formatting/inference, autocomplete chips & static bug warnings
- `src/editor/BlockTree.h/.cpp` — Tree links, hit-testing, reporter/stack snapping, mutators, fold/inline modes, Script Tabs, clipboard & Undo/Redo
- `src/editor/CodeGenerator.h/.cpp` — Emits C++20 code across tabs (top-level priority sorting, quote-aware string reporters, `TextFormat` `%` escaping, comment-safe inline branches), maps GCC errors & launches builds
- `src/editor/BlockCanvas.h/.cpp` — Script Tab Bar, canvas dot grid, GPU SDF commands, inline readout pill editing, marquee selection, context menus & unified `focusCanvasOnBlock`
- `src/editor/EditorUI.h/.cpp` — Top toolbar, template sidebar, C++ code pane, UTF-8-aware status bar, global shortcuts (`F5`/`Ctrl+S` auto-commit active pill) & modals
- `src/editor/VirtualInputs.h/.cpp` — Unified pill text engine, Calculator Keypad (token-aware decimal dot & smart `+/-`), EN/RU floating keyboard & Color Wheel picker
- `src/editor/BlockCanvasRenderer.h/.cpp` — OpenGL 3.3 / WebGL2 SDF renderer with `highp int uBranchInlineMask` and explicit `GL_BLEND`
- `src/editor/StarterGame.h/.cpp` — Embedded sprite/font extraction & showcase builders (**Whiskers Goes Fishing** and **Noodle Jump**)
- `src/editor/Tutorial.h/.cpp` — Localized 19-step clickable spotlight tour
- `src/packs/Packs.h/.cpp` + `packs/*.pack.json` — JSON block pack loader, duplicate-ID validation & build requirements
- `src/compiler/Compiler.h` + `Compiler_Windows.cpp` / `Compiler_Web.cpp` — Toolchain locator, WinHTTP/`nlohmann::json` downloader, `g++ -std=c++20 -O2 -finput-charset=UTF-8 -fexec-charset=UTF-8` builder & `ShellExecuteW` folder opener
- `runtime_headers/cuteeblocks_window.h` — HDR `RGBA16F` VirtualScreen (with LDR fallback logging), `F11` borderless fullscreen, dt-scaled screen shake & Unicode font loader
- `runtime_headers/cuteeblocks_vfx.h` — Unity-URP-matched post-processing (Karis-weighted 5-tap prefilter, Gaussian Bloom with optional bicubic High Quality Filtering, unclamped HDR `GlowLayer`, streaks, ghosts/halo, AP1 ACES, Unity Neutral, LMS White Balance, LogC contrast, linear SMH, rounded vignette & 512-slot particle pool)
- `shaders/block_sdf.vert` & `shaders/block_sdf.frag` — GPU SDF puzzle block & snap bar shaders

---

## Key Tree Invariants

- **Branch index convention everywhere:** `-1` = owning `Block::slots` (header row); `0..N-1` = `Block::branches[i]` (mouth or clause divider row).
- Every traversal over `nextId` / `prevId` / `parentId` caps steps at `state.blocks.size() + 1` to prevent cycles from hanging the editor.
- `frameDrawCallbacks` uses `std::deque<SdfDrawCallbackData>` because ImGui stores raw pointers until `ImGui::Render()` finishes.
- Single-block delete (`Backspace`) splices main-branch children and safely pops out secondary branch children (and all `switch` cases) plus nested `Reporter` blocks so nothing leaks as an invisible orphan.
- `CopiedBlock` snapshots `returnType`, `returnNumericKind`, `returnTypeName`, and `info` so duplicated/pasted dynamic variable reporters keep their exact C++ types.
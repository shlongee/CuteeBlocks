# How CuteeBlocks! Works Inside :3

Guide to the app's execution order, file layout, C++ basics used in this codebase, and how each system works under the hood.

---

## C++ Basics Reminder

### Basic Data Types
* `int` — Whole numbers (`-5`, `0`, `42`), used for Block IDs and loop counters.
* `float` — 32-bit decimal numbers (`16.0f`, `0.5f`), used for coordinates, zoom, and sizes (`f` keeps it as `float` instead of `double`).
* `bool` — `true` or `false` flags.
* `std::string` — Dynamically sized text (`"Catch the Coin!"`).

### Containers
* `std::vector<T>` — Ordered dynamic array (`zOrder` stores Block IDs back-to-front). Use `.push_back(x)` to append and `.size()` for count.
* `std::unordered_map<Key, Value>` — Hash-table lookup by key (`blocks[id]` finds any Block in O(1) time even after earlier IDs are deleted). Use `.contains(id)` to check if a key exists.
* `std::deque<T>` — Double-ended queue that **never moves existing elements in memory when growing**. Used for `frameDrawCallbacks` because ImGui stores raw pointers to callback payloads until `ImGui::Render()` finishes; `std::vector` would reallocate and invalidate those pointers.

### Custom Types (`struct` & `enum class`)
* `struct` — Groups related variables under one type (for example `Block` and `EditorState` in `Editor.h`).
* `enum class` — Named set of choices (for example `BlockKind::Hat`, `BlockKind::Statement`, `BlockKind::Container`).

### `.` vs `->` vs `::`
* `.` — Accesses a field on a real object (`b.rect.x`).
* `->` — Dereferences a pointer and accesses a field (`b->rect.x` is shorthand for `(*b).rect.x`). Always check `if (!b)` before using `b->` because pointers can be `nullptr`.
* `::` — Accesses something inside a namespace, class, or enum (`std::string`, `ImGui::Button`, `BlockKind::Container`).

### Pointers (`*`) vs References (`&`)
* `Block* b` (pointer) — Holds a memory address or `nullptr` ("nothing found").
* `EditorState& state` (reference) — Direct alias to the original `EditorState` without copying it; changes inside the function modify the original.
* `const EditorState& state` (const reference) — Direct read-only alias; avoids copying while preventing accidental modification.

### Common Modifiers
* `const` — Read-only; prevents modification of a variable, parameter, or class state (when placed at the end of a member function like `drawItem(...) const`).
* `constexpr` — Evaluated at compile time before the program runs (`constexpr float BLOCK_HEIGHT = 44.0f`).
* `inline` — Allows a helper function to live inside a `.h` header file included by multiple `.cpp` files without causing linker errors.
* `static` — On a free function in a `.cpp` file: restricts visibility to that `.cpp` file only. Inside a `class`/`struct`: belongs to the type itself rather than a single object instance.
* `auto` — Deduces the variable's type automatically from the right-hand expression (`for (auto& [id, b] : state.blocks)`).
* Lambda `[&](int id) { ... }` — Inline unnamed helper function used for sorting or `std::erase_if`; `[&]` lets it read local variables by reference.

---

## App Execution Order

1. **Program Launch (`src/main.cpp`):**
   * `SDL_MAIN_USE_CALLBACKS` replaces normal `int main()` with 4 SDL3 callbacks so desktop and WebGL2/Emscripten builds share one entry point.
   * `SDL_AppInit`: initializes SDL video, configures OpenGL 3.3 Core (or ES 3.0), creates the DPI-scaled window + GL context, initializes Dear ImGui with docking, calls `applyCuteeTheme`, loads the 3 embedded `.ttf` fonts, compiles the SDF shader (`canvasRenderer.init()`), loads JSON packs (`loadBlockPacks`), initializes `TextEditor` (`initCodeEditor`), and spawns the starter mini-game (`spawnStarterBlocks`).
2. **Per-Frame Loop (`SDL_AppEvent` + `SDL_AppIterate`):**
   * `SDL_AppEvent` forwards input/window events to ImGui and returns `SDL_APP_SUCCESS` on quit.
   * `SDL_AppIterate`: polls background toolchain downloads (`updateSetupPlaque`), starts a new ImGui frame, runs `renderEditorUI(app->state)` (which builds the toolbar, sidebar, canvas, code pane, floating popups, and download modal), calls `ImGui::Render()`, clears the full window (`BlockCanvasRenderer::clearScreen`), submits ImGui + SDF callbacks to OpenGL (`ImGui_ImplOpenGL3_RenderDrawData`), and swaps the window buffer (`SDL_GL_SwapWindow`).
3. **Shutdown (`SDL_AppQuit`):**
   * Runs even if `SDL_AppInit` failed partway, tearing down editor resources (`cleanupEditor`), ImGui backends, OpenGL context, SDL window, and `AppContext` in exact reverse creation order.

---

## Project File Map

* `src/main.cpp` — SDL3 lifecycle callbacks, font loading, window creation
* `src/CuteeUtils.h` — Shared hex color, case-insensitive search, and UTF-8 path helpers
* `src/editor/Editor.h` — Shared `Block`, `GeneratedCodeCache`, and `EditorState` structs
* `src/editor/CuteeTheme.h/.cpp` — Twilight ImGui theme, C++ syntax colors, bold text helper
* `src/editor/BlockTree.h/.cpp` — Block spawning, tree links, snapping, deletion, pill measurement, variable collection
* `src/editor/CodeGenerator.h/.cpp` — Block tree to `main.cpp` text, pack dependency gathering, GCC error markers, Build & Run
* `src/editor/BlockCanvas.h/.cpp` — Camera zoom/pan, dot grid, SDF block commands, inline `InputText` pills, canvas input
* `src/editor/EditorUI.h/.cpp` — Top toolbar, Template sidebar, Generated C++ window, Status bar, Download modal, Docking layout
* `src/editor/VirtualInputs.h/.cpp` — Floating calculator keypad, QWERTY keyboard, and dropdown picker
* `src/editor/BlockCanvasRenderer.h/.cpp` — OpenGL SDF shader compilation, `glScissor` draw callback, `clearScreen`
* `src/editor/StarterGame.h/.cpp` — Default "Catch the Coin!" starter block stack
* `src/packs/Packs.h/.cpp` — Loads `*.pack.json` files (or embedded defaults) and builds `PackBuildRequirements`
* `src/compiler/Compiler.h` + `Compiler_Windows.cpp` / `Compiler_Web.cpp` — Downloads/trims `w64devkit` + Raylib and compiles/runs `Your Project/Game.exe`

---

## How Blocks Form a Tree

Every `Block` in `state.blocks` stores 4 integer ID links, where `-1` means nothing is connected:

* `prevId` — ID of the block directly above in the same stack
* `nextId` — ID of the block snapped directly below
* `parentId` — ID of the enclosing `Container` block (`while` / `if` / `for`)
* `firstChildId` — Container only: ID of the first block inside its `{ ... }`

Draw order is stored separately in `std::vector<int> zOrder` (back-to-front). Whenever a stack changes, `bringStackToFront` moves parent containers before their children so inner blocks always draw in front of their enclosing container. All chain loops in `BlockTree.cpp` enforce a step cap (`blocks.size() + 1`) so broken links cannot cause infinite hangs.

Each `Block` also carries a `tabId` linking it to one `ScriptTab` (`state.tabs`), so `Canvas` only renders/hits/snaps blocks on the active tab while each tab remembers its own camera position and zoom.

---

## Dragging and Snapping

```mermaid
flowchart TD
    A["Left Click on Canvas"] --> B["findTopBlockAt -> hitTestBlock"]
    B --> C{"Hit Block or Empty Canvas?"}
    C -- Empty --> D["Marquee Box Select (Shift adds to selection)"]
    C -- Pill --> E["startEditingArgument + Pill History + FieldPopup"]
    C -- Block --> F["Wait >= 5px drag -> beginDraggingSelection"]
    F --> G["Normal: drag selected stacks / Double-click: extract only selected"]
    G --> H["Mouse Up: Delete all dragged in Delete Zone OR snap primary root"]
    H --> I["commitDragUndoTracking (1 clean Undo step)"]
```

1. `handleCanvasInteractions` restricts hover and clicks to `state.canvasOrigin .. canvasSize` so clicking the `"Canvas"` header never grabs blocks behind it.
2. Left-dragging blank canvas draws a marquee box (`selectBlocksInBox`), testing Container Header/Spine/Footer so boxing inside a Container selects only the inner blocks. Holding `Shift` adds to your previous selection.
3. Grabbing a block inside a multi-selection moves all selected root stacks (`draggedRoots`) together on `ForegroundDrawList`. Normal drag moves each selected root's full attached stack; double-click-drag separates *only* the selected blocks and stitches unselected neighbors back together.
4. `findSnapTarget` checks `isInSubtree` and `isBlockBeingDragged` so stacks cannot snap to themselves or other dragged blocks. Only the primary root block under the cursor auto-snaps on drop, while dropping over `templatePaneRect` deletes all dragged stacks together.
5. `BlockTree.cpp` records 100-step snapshots (`blockUndoStack` / `blockRedoStack`) before block edits, completed drags, and finished pill edits (`Ctrl+Z`, `Ctrl+Shift+Z`, `Ctrl+Y`, top-left Undo/Redo buttons, and blank-canvas right-click menu).

---

## Rendering and OpenGL Scissor

1. Inside `drawBlockCanvasWindow`, `ImGui::PushClipRect(state.canvasOrigin, canvasMax, true)` clips the dot grid, resting SDF blocks, text overlays, and active `InputText` strictly below the `"Canvas"` title bar.
2. Each block pushes an `SdfDrawCallbackData` entry into `state.frameDrawCallbacks` (`std::deque`) and submits `BlockCanvasRenderer::renderCallback` followed by `ImDrawCallback_ResetRenderState` so ImGui restores its own GL state before drawing block text and pills.
3. Inside `BlockCanvasRenderer::drawItem`, ImGui's top-left `cmd->ClipRect` is converted to OpenGL's bottom-left `glScissor(clipX0, data.fbHeight - clipY1, scissorW, scissorH)`.
4. Because ImGui's OpenGL backend leaves `GL_SCISSOR_TEST` enabled after rendering a frame, `BlockCanvasRenderer::clearScreen` disables `GL_SCISSOR_TEST` before `glClear(GL_COLOR_BUFFER_BIT)` on the next frame.
5. Dragged blocks render on `ImGui::GetForegroundDrawList()` so they remain visible while gliding over the sidebar into the Delete Zone.

---

## Generating Code and Compiling

1. `rebuildCodeCacheIfNeeded` walks `state.tabs` in order (emitting `// === Tab: Name ===` markers when multiple tabs exist), finds all root `"On launch"` (`isEntry`) Hat blocks sorted top-to-bottom per tab, recursively walks `firstChildId` and `nextId` to emit indented C++ lines + `{` / `}`, collects used pack IDs for `#include` headers and linker flags, and updates `ImGuiColorTextEdit` so line numbers match `Your Project/main.cpp` 1:1.
2. Clicking Run (`Ctrl+R`) calls `triggerBuildAndRun`, which checks `checkToolchainStatus()`. If `g++.exe` or required libraries are missing, `Compiler_Windows.cpp` downloads and extracts them on a background SDL thread while `drawSetupPlaqueModal` shows progress.
3. Once compiled, `applyCompilerErrorMarkers` parses `main.cpp:<line>:<col>: error:` lines from GCC output into editor line markers; on success, `Game.exe` launches asynchronously side-by-side.

---

## Mouse-Only Inputs and Popups

1. `measureBlockParts` measures static code pieces and argument values at `zoom = 1.0` to cache `argumentLocalRects` pill hitboxes on each `Block`.
2. Clicking a pill (or choosing `Edit Value...` from the right-click context menu) calls `startEditingArgument`, which initializes `FieldPopupState` and calls `ensurePillTextInputActive()` so SDL3 delivers physical keyboard text input cleanly.
3. Both the active canvas pill (`BlockCanvas.cpp`) and the floating popup readout (`VirtualInputs.cpp`) render through `drawInteractiveReadout`, sharing the exact same `cursorPos`, `selAnchor`, `undoStack`, and `redoStack` (default `maxTextUndoSteps = 50`).
4. Physical keyboard input (`handleActivePillKeyboardInput`) and floating keypad/keyboard buttons push to the same undo history, supporting `Ctrl+Z`, `Ctrl+Shift+Z` / `Ctrl+Y`, `Ctrl+A/C/X/V`, arrow selection, and word jumps.
5. On the floating QWERTY keyboard, single-clicking `Shift` enables one-shot uppercase, double-clicking `Shift` locks `CAPS` until clicked again, and holding physical `Shift` syncs live (temporarily toggling back to lowercase when `CAPS` is already active).
# How CuteeBlocks Works Inside :3

An epic friendly guide explaining how Blocks connect together!

---
## Forming a Tree

Every `Block` stores 4 ID links, where a value of `-1` means *nothing is connected*:\
\
**`prevId`** — id of the block directly above in the same stack\
**`nextId`** — id of the block snapped directly below\
**`parentId`** — id of the parent Container block\
**`firstChildId`** — id of the first block inside`{ ... }`*( for Container block only)*

<p align="center">
  <img src="docs/images/c-block-anatomy.png" alt="C-Block Anatomy" width="600"><br>
  <em>Container block Anatomy</em>
</p>

---
## Visual Overview of what happens on Left Click Down / Up

```mermaid
flowchart TD
	A["Left Mouse Down"] --> B["findTopBlockAt -> hitTestBlock"]
	B --> C["startDraggingBlock"]
	C --> D["detachFromAbove -> setParentForChain(-1)"]
	C --> E["layoutAllBlocks (shrink old container)"]
	C --> F["bringStackToFront -> collectStackIds"]

	G["Left Mouse Up"] --> H["snapDraggedBlock"]
	H --> I["findSnapTarget -> isInSubtree"]
	H --> J["findLowestInChainId + setParentForChain"]
	H --> K["layoutAllBlocks (stretch container)"]
	H --> L["findRootId -> bringStackToFront"]
```

---
## Dragging a Block

1. `handleLeftMouseDown` calls `findTopBlockAt` (loops backwards so top blocks win).
2. `findTopBlockAt` calls **`hitTestBlock`** — for `Container` blocks (`while`), it only checks the Header, Left Spine, and Footer so clicking inside the empty middle grabs inner blocks cleanly!
3. `startDraggingBlock` calls:\
   **`detachFromAbove`** → cuts `prev->nextId` or `parent->firstChildId`, then runs **`setParentForChain(-1)`** so the block and its connected ones leave the container.\
   **`layoutAllBlocks`** → shrinks the old container immediately.\
   **`bringStackToFront`** (via **`collectStackIds`**) → moves the dragged stack to the end of `state.blocks` so it draws on top of everything else.
4. While dragging, `handleMouseMotion` moves only the top block and calls **`layoutAllBlocks`** so everything snapped below/inside it follows automatically!

---
## Dropping a Block to Snap

1. `handleLeftMouseUp` calls **`snapDraggedBlock`**.
2. `snapDraggedBlock` asks **`findSnapTarget`** for the closest valid magnet spot:\
   **`isInSubtree`** skips any block attached to the same dragged stack (preventing an infinite loop where a `while` block snaps inside itself).\
   Checks both **inside a Container** and **directly below any block**, keeping the closest match (`bestDist`).
3. If a match is found:\
   **`findLowestInChainId`** finds the bottom-most block of the dragged stack to insert an entire stack *in between* two existing blocks\
   **`setParentForChain`** updates `parentId` to match the target's container (if any).\
   **`layoutAllBlocks`** snaps coordinates and stretches any parent `Container`.\
   **`findRootId`** climbs to the very top of the new stack and runs **`bringStackToFront`** so children always draw on top of their Container parent : )

<p align="center">
  <img src="docs/images/snap-demo.gif" alt="Snapping Demonstration" width="600"><br>
  <em>Snapping Demonstration</em>
</p>

---
## Rendering & Generating Indented C++

**`drawBlocks`** draws each block (`Statement` = 1 rectangle, `Container` = 3 rectangles + 9-point `C` outline when selected) and draws the yellow snap preview bar using `findSnapTarget`.\
**`drawCodePane`** finds all root blocks (`prevId == -1 && parentId == -1`), sorts those roots top-to-bottom by `Y`, and calls **`collectCodeLines`** to emit indented C++ lines with `{` and `}` while mapping every line back to its block `id` in `state.codeOrder` : D
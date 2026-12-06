# Animation module (`src/animation`, library `flipx_animation`)

The page-turning engine: the geometry of a curling page, the turn state
machine, pointer-gesture classification, a CPU page-image cache and the Qt
Quick item that renders the open book with custom RHI shaders.

```
   QML BookView ── PageCurlItem (QQuickItem) ──────────────┐
                     │  reads state each frame              │ pulls images
                     v                                      v
              AnimationController  <── PageImageSource (reader's PageManager)
              (state machine, clock)        │
                     │ normalized curl point    └── PageTextureCache (LRU, CPU)
                     v
              PageCurlEngine (pure math: solve / deform / mesh / shadows)
                     │ CurlVertex + ShadowVertex buffers
                     v
   PageCurlMaterial / ShadowMaterial  ── shaders/pagecurl.*, shaders/shadow.*
```

| File | Role |
|------|------|
| `TurnTypes.h` | `Spread`, `turn::Direction`, `turn::Corner` (Q_NAMESPACE enums for QML) |
| `PageCurlEngine.{h,cpp}` | cylinder-curl math, mesh tessellation, shadow polygons |
| `AnimationController.{h,cpp}` | Idle/Dragging/Completing/Returning state machine, queue, clock |
| `GestureController.{h,cpp}` | press/move/release classification (corner, edge, click), velocity |
| `PageTextureCache.{h,cpp}` | byte-budgeted LRU of rendered page images with pinning |
| `PageImageSource.h` | interface the reader implements to supply page images |
| `PageCurlMaterials.{h,cpp}` | `QSGMaterial`/`QSGMaterialShader` pairs for the curl and shadows |
| `PageCurlItem.{h,cpp}` | the book view item: layout, snapshot, scene graph, input, hover peek |

## Threading

* `PageCurlEngine`, `GestureController`, `AnimationController` and
  `PageTextureCache` are GUI-thread objects (the engine is pure and reentrant
  except for its scratch buffers: one engine per owner).
* `PageCurlItem` does all CPU work on the GUI thread in `updatePolish()`
  (image snapshot, curl solve, mesh, shadows) into a `RenderData` struct.
  `updatePaintNode()` runs on the render thread while the GUI thread is
  blocked and only copies that snapshot into scene-graph geometry and creates
  textures. No locks are needed.
* `QQuickWindow::sceneGraphInitialized/Invalidated` (render thread) are
  queued to the GUI thread to re-evaluate curl support.

## Model space and the curl (PageCurlEngine)

Every turn is a *forward* turn of one page hinged at the spine: the flat page
is `[0,W]x[0,H]` (y down), a fully turned page lies mirrored on `[-W,0]`.
Backward turns are the same model played in reverse, so exactly one geometry
exists.

The user drags the grabbed point `C0` to `D`. With `u = normalize(C0 - D)`,
`dist = |C0 - D|` and curl radius `r`, the cylinder axis is the line
perpendicular to `u` through `A = C0 - u * (dist + pi r) / 2`. For a flat-page
point `p`, `d = dot(p - A, u)`:

* `d <= 0` flat, untouched (`n = (0,0,1)`);
* `0 < d < pi r` wrapped on the cylinder: `pos = p - u d + u r sin(d/r)`,
  `z = r (1 - cos)`, `n = (-u sin, cos)`;
* `d >= pi r` flat again, upside down: `pos = p - u d - u (d - pi r)`, `z = 2r`,
  `n = (0,0,-1)`.

With that axis offset the corner (`d = a`) maps exactly onto `D` once it has
rolled past the cylinder, so the grabbed corner follows the pointer. The
radius is `radiusFactor * W * sin(pi p)^0.6` (default factor 0.12), i.e.
exactly flat at progress 0 and 1. Deformation is continuous at `d = 0` and
`d = pi r` (verified by tests), normals are unit length.

**Spine constraint.** Paper does not stretch: `D` is projected onto the
intersection of the disc of radius `W` around the near spine end and the disc
of radius `sqrt(W^2+H^2)` around the far spine end (exact nearest point: test
the point, then each disc projection, then the two circle intersections,
which are the rest and turned corners). A grabbed corner also never moves
past the page's own horizontal edge. **Edge grabs** move only along their own
row (vertical fold) and are clamped to `[-W, W]`.

**Programmatic path.** `pathPoint(p)` has `x = W - 2Wp` (so
`progressFor(pathPoint(p)) == p`) and lifts the corner by
`min(0.20 H, 0.30 W) * sin(pi p)` toward the page centre, which tilts the fold
diagonally like a real hand turn.

**Mesh.** A `cols x rows` grid (low 16, medium 28, high 44 columns; rows
follow the page aspect, always < 65536 vertices for 16-bit indices). Every
vertex is deformed; each quad yields two triangles keyed by their mean `d`.
Because `z` is monotonic in `d`, sorting triangles by ascending key is a
correct painter's order on every RHI backend without a depth buffer (APIs
preserve primitive order within a draw). The sort runs per frame on a
pre-sized scratch vector (`std::sort` on ~5000 pairs, well under 0.1 ms);
output vectors are resized in place, so steady-state frames do not allocate.
`flatFrontIndexCount()` finds (binary search) the prefix of triangles on the
unlifted flat part, which lets the item draw the flap shadow *between* the
flat page and its lifted part.

**Shadows.** All shadow geometry is convex polygons with an alpha that is an
affine function of position, clipped with Sutherland-Hodgman against the
target rectangle (fixed-capacity polygons, no heap). Linear interpolation
along a clipped edge reproduces an affine function exactly, so alpha is
correct at every new vertex.

* *Fold shadow*: the lifted page shading the revealed page — a strip
  starting at `0.7 r` beyond the axis (hidden under the cylinder, so there is
  no seam) and fading over `0.55 r + 0.035 W + 4 px` in five bands following
  `(1 - t)^2`; strength fades in with the radius so a flat page casts
  nothing. Clipped to the revealed page.
* *Flap drop shadow*: the footprint of the turned-over part (page ∩
  `d >= pi r`, reflected about `d = pi r / 2`), offset away from an upper-left
  light by `0.1, 0.2 × z`, as a solid core plus an outward feather band per
  edge and a three-segment fan per corner (rounded penumbra). Clipped to the
  book.

## AnimationController

States `Idle → Dragging/Completing → Returning/Idle`. `progress()` is "how
much of the requested turn is done"; `modelProgress()` is the forward-model
progress (`1 - progress` for backward turns). The curl point is in normalized
model space (`x ∈ [-1,1]`, `y ∈ [0,1]`) and is constrained by an engine
configured with a `1 x aspect` page (`setPageAspect`).

* **Programmatic turns** follow the canonical path with a cubic ease-in-out
  over `650 ms / speed`. Resumed or reversed animations take time
  proportional to the remaining progress (floor 30 %).
* **Drag release** animates in a straight line from the released curl point
  to the turned or rest point with a cubic ease-out, duration proportional to
  the remaining distance (floor 18 %). It completes if
  `progress >= threshold` (default 0.35) or on a fling `>= 1.2` normalized
  units/s toward the spine; a fling away returns regardless of progress.
* **Rapid navigation**: a same-direction request while completing is queued
  (max 3; more requests are coalesced) and speeds the running turn up
  (`timeScale = 1 + 0.75 × queued`, ≤ 3.5); each queued turn starts as soon
  as the previous completes, at a rushed rate. An opposite request reverses
  the running turn (returns to rest, emits `turnCancelled`) and clears the
  queue; a request during `Returning` in the original direction is a change
  of mind and turns after all.
* **Instant mode**: `requestTurn` emits `turnStarted` and `turnCompleted`
  synchronously. `setCurrentSpread` while busy aborts without completion.
  `finishNow` completes the current and every queued turn synchronously.
* **Clock**: a `Qt::PreciseTimer` at 8 ms, with real deltas from
  `QElapsedTimer` (clamped at 100 ms after stalls). `setManualClock(true)` +
  `advance(ms)` gives deterministic tests.
* **Re-entrancy**: every start/end/abort bumps a generation counter; after
  emitting a signal the controller checks it and returns if a slot started,
  aborted or redirected a turn (e.g. `requestTurn` or `setCurrentSpread` from
  a `turnCompleted` slot).

`frameRequested` is emitted on every visual change.

## GestureController

Pure classifier fed with item-space pointer events. Right page (or right half
of a single page) → forward, left → backward. Corner squares of
`cornerSize × page width` at the outer corners grab Top/Bottom corners;
elsewhere (with `dragToTurn`) the grab is an Edge grab. A drag starts only
after `dragStartDistance` px *and* when the motion points toward the spine
(corners: `|dx| >= 0.2 |dy|`; edges: `|dx| >= 0.75 |dy|`), so vertical
scrolling and outward drags are never hijacked (the gesture is then rejected
— neither a drag nor a click). A press/release within the distance and
`clickMaxDurationMs` is a click. Velocity is exponentially smoothed with an
80 ms time constant, which is independent of the event rate.

## PageTextureCache

`std::list` (front = MRU) + `QHash<PageImageKey, iterator>`. Byte accounting
uses `QImage::sizeInBytes()`. Trimming walks from the LRU end and skips
pinned `(document, page)` pairs, stopping once within budget; pinned entries
may exceed the budget until unpinned. `best()` returns the exact width, else
the smallest wider image, else the widest narrower one. Hit/miss counters
feed the performance page.

## PageCurlItem

* **Layout**: pages keep their aspect ratio; double mode places two page
  boxes meeting at the centre spine, single mode one centred page. Boxes are
  snapped to device pixels. Empty slots still get a box (gestures there are
  "blocked turns").
* **Images**: the current spread is requested with `Visible` urgency, the
  turn's target spread too while busy, and both neighbour spreads with
  `Adjacent` urgency, at `page box × effectiveDevicePixelRatio`. `imageUpdated`
  re-queries that page; `sourceReset` drops everything.
* **Frame snapshot** (`updatePolish`): spreads A (before) and B (after) of the
  forward model — forward: A = current, B = target; backward: A = target,
  B = current. Double page: left static = `A.first`, revealed right =
  `B.second`, turning front = `A.second`, back = `B.first`. Single page:
  revealed = `B.first`, front = `A.first`, back = the same page mirrored and
  washed with paper colour (wash 0.82); the flap fades over the last 15 % of
  model progress.
* **Scene graph** (back to front): an almost transparent preload group that
  draws neighbour textures 1 px large under the pages (forces the upload
  before a turn starts, so turns never stall on texture uploads); static
  pages via `QQuickWindow::createImageNode()` (all backends, including
  software); spine gutter gradients; then, when a turn or peek is active and
  the curl is supported: fold shadow, the flat front part of the turning
  page, the flap shadow, the lifted part of the page. Two curl nodes share
  one mesh; the split index is the flat-front prefix.
* **Textures**: one `QSGTexture` per distinct `QImage::cacheKey()`, created
  with mipmaps on the render thread, linear + linear-mipmap filtering, and
  deleted as soon as a frame no longer references it. Every texture is owned
  by the root paint node, so they die with the node tree on the render
  thread (item destroyed, moved to another window, scene graph invalidated).
  Geometry objects only grow; unused index tails are degenerate triangles.
* **Curl support**: `graphicsApi != Software/OpenVG`, re-evaluated on scene
  change and scene-graph (in)validation; without it only static pages are
  drawn and drags/clicks turn instantly.
* **Input**: mouse and single-point touch go through the gesture controller;
  drag positions are mapped to normalized model space (double: spine = the
  right page's left edge, left page = `x ∈ [-1,0]`; single: spine = page left
  edge, backward drags shift by −1). Clicks call `requestTurn`, emitting
  `blockedTurn` when impossible. Hovering a grabbable corner shows a pointing
  cursor and a small animated "peek" curl (0.06 model progress, purely
  visual). `interactive = false` ignores input and cancels a drag.

## Shaders

GLSL 440 with explicit locations/bindings, compiled by `qt_add_shaders` for
D3D, Vulkan, Metal and GL. `pagecurl.frag`: front samples binding 1; back
(`normal.z < 0`) samples binding 2 at `(1-u, v)` mixed with paper by the
wash; Lambert diffuse normalised so a flat page has factor 1 (flat parts
match the static images exactly, keeping the start/end of a turn seamless);
specular sheen relative to flat plus a crest rim; ambient occlusion on the
front near the fold and crease darkening on the back; gutter shading at the
hinge in double mode; `fwidth` anti-aliasing of the free edges; premultiplied
output. Pipeline: `One, OneMinusSrcAlpha`, cull none. Both materials set
`Blending | RequiresFullMatrix`, which keeps them out of merged batches so the
item-space vertex positions are used with `qt_Matrix`.

## Tests

* `tst_animation_logic` (GoogleTest): engine math, gesture zones/rules,
  texture cache.
* `tst_animationcontroller` (Qt Test, manual clock): the state machine.
* `tst_pagecurlitem` (Qt Test, real window on the platform's graphics API):
  layout, idle and mid-turn frames via `grabWindow()`, single-page turn,
  pointer drag/click, resize/reset/close mid-turn. Curl assertions are
  skipped when the scene graph is on the software backend.

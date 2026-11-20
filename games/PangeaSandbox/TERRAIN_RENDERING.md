# Streamed terrain rendering

The Sandbox host opts into `PETerrain_SetStreamingDefault(true)` before loading
terrain. The canonical bounded sample grid stays resident for collision queries;
creating or changing visual density does not construct all chunk meshes. Legacy
engine consumers retain eager tessellation unless they explicitly enable streaming.

The renderer generates visible chunks on demand. A conservative camera cone
culls chunks outside the view; distance culling uses the chunk bounding sphere.
Bounds include the complete terrain height range, trading tighter culling for a
guarantee that mountainous chunks are not incorrectly removed. Distance-based
LOD halves density in successive bands. Every vertex samples the same canonical
triangle heightfield as collision. Chunk endpoints are exact, and vertical skirts
extend beneath the entire height range to cover gaps between different edge
densities. Collision density and simulation timing never depend on visual LOD.

```lua
engine.terrainRendering({
    viewDistance = 20000,
    lodDistance = 1500,
    maxCachedChunks = 64,
    maxCacheBytes = 16 * 1024 * 1024,
})
local rendering = engine.terrainRenderInfo()
-- rendering.drawnChunks, rendering.culledChunks, rendering.cacheBytes
```

All four options are required. Distances range from 1 to 20,000,000 world units,
cache capacity from 1 to 128 chunks, and retained mesh budget from 1 to 64 MiB.
Defaults are 100,000 view distance, 4,000 LOD distance, 64 cached chunks, 16 MiB.
The least recently used chunk is evicted when either capacity is exhausted.
GPU compatibility caches are invalidated before their source pointers are freed.
Eviction uses the explicit `COMPAT_GL_ReleaseCachePtr` API, which deletes cached
VAO/VBO/IBO objects; the older invalidation API deliberately retains their storage
for animated data and is insufficient for enforcing a memory budget.
If the requested density cannot fit one chunk in the budget, that chunk's visual
density is reduced until it fits. This prevents missing chunks under low budgets.

The budget accounts for retained CPU vertices/indices and the compatibility
renderer’s 14-float GPU vertex layout plus 32-bit indices. It excludes driver
overhead and the renderer’s bounded scratch upload buffers. This is heightfield
mesh streaming, not asynchronous disk asset streaming. Sample grids remain
resident and package validation retains the existing 512-chunk bound.

`terrainInfo().chunks` and host terrain geometry counters report the logical
requested full-density geometry. `terrainRenderInfo()` reports actual current
rendering activity and retained streamed mesh memory. Changing visual density,
terrain replacement, scene replacement and renderer shutdown invalidate caches.

The dedicated test checks camera and distance culling, deterministic LOD bands,
cache hits and eviction, budget density reduction, canonical heights across LOD
edges, unchanged collision heights after density edits, and a 512-chunk terrain
whose full-density geometry would exceed the eager mesh memory budget.

## Model GPU cache

Models use an independent fixed 128 MiB GPU reservation budget and a bounded
512-entry least recently used ledger. It covers RGBA texture uploads and static
mesh uploads using the compatibility renderer's 14-float vertex layout and
32-bit index upper bound. Evicting a texture deletes it; evicting geometry releases
its compatibility GPU objects. Releasing a model or scene clears its reservations
before source assets are freed. Texture reservations are pinned while their mesh
is drawn, so geometry eviction cannot delete the active material.

Animated or tinted meshes use immediate triangles, as do static meshes that
cannot fit beside their pinned texture. Immediate draws split into at most 4,096
triangles per batch, bounding the shared upload buffers rather than allocating
one transient VBO proportional to an entire asset. Texture and source asset size
bounds remain enforced by the asset decoder.

`engine.renderingInfo()` reports `modelCacheBytes`, `modelCacheLimit`, `textures`,
`meshes`, `evictions`, `immediateFallbacks`, and `geometryGPUBytes`. Reservations
are conservative: the compatibility layer may have evicted an entry earlier.
The geometry byte counter reports actual requested buffer storage across both
terrain and model cache objects, including invalid entries, on WebGL/Android.
Desktop compatibility OpenGL uses client arrays and reports zero geometry GPU
cache bytes. Texture bytes remain budgeted on both hosts. Driver overhead and
bounded immediate/upload scratch buffers are additional to retained cache budgets.

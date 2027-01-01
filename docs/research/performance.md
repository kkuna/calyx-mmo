# Why the Reach is GPU-bound, and what to test

Read-only research. Nothing was built or run, and no source was edited. Labels used below: **[measured]** from the numbers you supplied or `results/perf-*/perf.log`, **[code]** read from this project, **[engine]** read from UE 5.9 source or `BaseScalability.ini`, **[docs]** Epic or other web sources, **[inference]** my judgement, not tested.

Every gain estimate below is **[inference]** unless it says measured. Estimates overlap, so do not add them up.

## Diagnosis

1. **Most of the cost is per-pixel.** [measured] At 1440p the arena GPU goes from 11.7 to 7.55 ms at 67% screen percentage. Pixels fall to 0.45, so roughly 7.5 ms of the 11.7 scales with internal resolution and about 4 ms does not [inference from two points].
2. **Epic scalability is the other big lever.** [measured] Camp at 1080p: Epic 9.67 ms GPU, five groups at High 5.30 ms. [docs] Epic's Lumen guide says the Epic level targets 30 fps on consoles and High targets 60.
3. **Shadows and GI are each about 1.2 to 1.4 ms at 1080p.** [measured] Lumen reflections are about 0, the real-time sky capture about 0.2 ms.
4. **Raw triangle count is not the problem.** [code] The camera sees roughly 0.5 to 1.2 M foliage triangles after LOD and culling (table below).
5. **The unmeasured part** is volumetric fog, cloud, TSR, post process and base pass. Nobody has isolated them: an early run that listed `nofog` and `nocloud` was an editor run and gave no result lines [measured].

## What is in the scene

Placements, [code] from `assets/reach/layout/places.bin` (written by the current `EmeraldReach.cpp`; the game skips a few plants near the cart and sites):

| Kind | Count | Nanite | Casts shadow | Wind (WPO) within | Cull | LOD0 / last LOD tris |
|---|---|---|---|---|---|---|
| GrassA | 64,219 | no | no | 40 m | 64 m | ~230 / 7 |
| GrassSeed | 27,257 | no | no | 40 m | 64 m | ~600 / 30 |
| GrassShort | 6,819 | no | no | 25 m | 36 m | 90 / 11 |
| Clover | 10,919 | no | no | 20 m | 32 m | 390 / 40 |
| Fern | 7,022 | no | no | 30 m | 56 m | 306 / 40 |
| Daisy, Bell, Butter, Poppy | 1,689 | no | no | 30 m | 56 m | ~250 / ~40 |
| OakA, OakB | 231 | **no** | 52 | 45 m | none | ~17-19k / ~2.2k |
| PineA, PineB | 974 | **no** | 175 | 45 m | none | ~5.5k / ~430 |
| Bush | 1,096 | no | no | 30 m | 110 m | 392 / 28 |
| Boulders, blocks, crags, masonry, ground | ~500 | yes | yes (pavers no) | none | none | |

Approximate foliage in view [inference: simple distance and cone count, no occlusion]:

| View | Meadow instances / tris | Trees / tris | Oaks inside wind range (any direction) |
|---|---|---|---|
| arena | 24,000 / 0.62 M | 258 / 0.28 M | 10 |
| camp | 8,100 / 0.23 M | 293 / 0.36 M | 11 |
| west | 16,900 / 0.55 M | 293 / 0.50 M | 20 |

Other items, all [code]:
- **Grass materials** (`M_ReachPlant`): opaque, two-sided foliage shading, WPO. Not masked, so no alpha-test overdraw. Thin blades still cost quad overdraw [inference].
- **Leaves** (`M_ReachLeaf`): masked, two-sided foliage, WPO.
- **Translucency:** `M_VistaMist` (unlit, two-sided, depth fade, large sheets), `M_VistaFall` and `M_VistaSpray` (lit, surface translucency lighting), `M_ReachMote`. Water is opaque.
- **Sun:** static, contact shadows 0.03, atmosphere light (`EmeraldReach.cpp:995-1004`). **Sky light:** real-time capture (`:1016`). **Cloud:** engine simple cloud material (`:1008-1013`). **Volumetric fog:** 15 to 90 m (`:1033-1038`).
- **Local lights:** one shadowed spot (`WeaverBounce`, reach 14 m, drawn to 32 m, affects GI) in `ReachLighting.cpp`; the rest are unshadowed and out of volumetric fog.
- **Shadow invalidation:** pines and bushes are `Rigid` (`EmeraldReach.cpp:1111-1112`). **Oaks are not**, so oaks with wind redraw their pages every frame. `CastsShade` (`:707-709`) already limits tree casters to within 7.5 m of the walkable edge.
- **Ticks:** several components tick (road cart, relay trail, Reedbinder, signal post) and birds rotate. [measured] Game thread is ~1 ms, and the birds cast nothing. I did not check whether the moving cart invalidates many shadow pages.
- The log shows 251 ordinary (non-Nanite) meshes casting shadows, and `[VSM] Non-Nanite Marking Job Queue overflow` appears in several older route, stride and wardrobe logs.

## Important engine settings at Epic [engine]

| Setting | Epic | High |
|---|---|---|
| `r.Shadow.Virtual.ResolutionLodBiasDirectional` (and `...Moving`) | **-1.5** | 0.0 |
| `r.VolumetricFog.GridPixelSize` / `GridSizeZ` (in the **Shadow** group) | **8 / 128** | 16 / 64 (8x fewer cells) |
| `r.TSR.History.ScreenPercentage` | **200** | 100 |
| `r.Lumen.TraceMeshSDFs.Allow` | 1 | 0 |
| `r.Lumen.ScreenProbeGather.DownsampleFactor` | 16 | 32 |
| `r.Lumen.ScreenProbeGather.TwoSidedFoliageBackfaceDiffuse` | 1 | 0 |
| `r.LumenScene.Radiosity.ProbeSpacing` / `UpdateFactor` | 4 / 64 | 8 / 128 |
| `r.Lumen.TranslucencyVolume.GridPixelSize` | 32 | 64 |

[docs] A VSM bias of -1 doubles shadow resolution, so -1.5 is about 2.8x per axis over High. Fog voxel cost follows the grid ([volumetric fog docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/volumetric-fog-in-unreal-engine)).

## How to run the A/B tests

**Pitfall [code]:** the profiler restores old values with `ECVF_SetByConsole`, the highest priority. After a set changes `r.X`, a later `sg.*` set can no longer change `r.X`. Run `sg.*` sets in their own run, or first.

Also: the profiler starts at Epic and 100%. Unknown variables are reported in the log. Use 1440p (the default). Close builds and other GPU users while measuring.

Run 1, group attribution:
```
python scripts/check_perf.py --views "camp@300,-2240,-98" --sets "base@;shadowHi@sg.ShadowQuality=2;giHi@sg.GlobalIlluminationQuality=2;aaHi@sg.AntiAliasingQuality=2;ppHi@sg.PostProcessQuality=2;fxHi@sg.EffectsQuality=2;reflHi@sg.ReflectionQuality=2;base2@"
```
Run 2, single variables:
```
python scripts/check_perf.py --views "camp@300,-2240,-98" --sets "base@;fogHi@r.VolumetricFog.GridPixelSize=16,r.VolumetricFog.GridSizeZ=64;nofog@r.VolumetricFog=0;nocloud@r.VolumetricCloud=0;vsm05@r.Shadow.Virtual.ResolutionLodBiasDirectional=-0.5,r.Shadow.Virtual.ResolutionLodBiasDirectionalMoving=-0.5;vsm0@r.Shadow.Virtual.ResolutionLodBiasDirectional=0,r.Shadow.Virtual.ResolutionLodBiasDirectionalMoving=0;tsr100@r.TSR.History.ScreenPercentage=100;nosdf@r.Lumen.TraceMeshSDFs.Allow=0;probe32@r.Lumen.ScreenProbeGather.DownsampleFactor=32;noback@r.Lumen.ScreenProbeGather.TwoSidedFoliageBackfaceDiffuse=0;base2@"
```
Run 3, shadows, foliage and resolution (use `west` too):
```
python scripts/check_perf.py --views "camp@300,-2240,-98;west@-4200,-300,180" --sets "base@;coarse0@r.Shadow.Virtual.NonNanite.IncludeInCoarsePages=0;rays4@r.Shadow.Virtual.SMRT.RayCountDirectional=4;nocontact@r.ContactShadows=0;view08@r.ViewDistanceScale=0.8;tlv64@r.Lumen.TranslucencyVolume.GridPixelSize=64;sp77@r.ScreenPercentage=77;sp67@r.ScreenPercentage=67;base2@"
```
`base2` shows drift. Treat differences smaller than base-to-base2 as noise.

## (a) Global settings, ranked

| # | Change | Why | Expected gain at 1440p, confidence | Visual cost | Risk |
|---|---|---|---|---|---|
| A1 | Internal resolution 67 to 77% (the pending `CalyxScreen.cpp` default, `SetPreset` line 194, `TuneOnce` line 220). Test `sp67`, `sp77` | Most cost is per-pixel | **~4.2 ms at 67% (measured)**; ~2.9 ms at 77% | Softer grass and fine seeds, more shimmer | Low. The one-time tune only moves installs still at Epic and 100% |
| A2 | `t.MaxFPS` at refresh rate (pending fix), or VSync/FreeSync | Less GPU load and steadier pacing | No change to GPU ms; smoother [inference, medium] | None | Low. Forum reports say a cap above refresh with VSync can judder |
| A3 | Optional dynamic resolution: `r.DynamicRes.OperationMode=2`, `r.DynamicRes.FrameTimeBudget=8.3` | Absorbs heavy views | Holds a target instead of a fixed gain; not estimated | Resolution varies | Medium. Untested here; verify TSR behaviour in a packaged build |

## (b) Per-level overrides for a project `Config/DefaultScalability.ini`, ranked

The goal is to keep Epic's look where it shows and remove waste. Only override what an A/B confirms.

| # | Override | Section | Why | Expected gain, confidence | Visual cost | Risk |
|---|---|---|---|---|---|---|
| B1 | `r.VolumetricFog.GridPixelSize=16`, `r.VolumetricFog.GridSizeZ=96` (or 64). Test `fogHi` | `[ShadowQuality@3]` | 8x more cells than High for soft haze | 0.7-1.5 ms, medium-low | Slightly softer shafts through arches | Low. Check for flicker at thin geometry |
| B2 | `r.Shadow.Virtual.ResolutionLodBiasDirectional=-0.5` and `...DirectionalMoving=-0.5`. Test `vsm05`, `vsm0` | `[ShadowQuality@3]`; also `@2` if High looks too soft | -1.5 asks for far more pages, which also raises non-Nanite and invalidation cost | 0.3-1.2 ms and fewer spikes, medium | Softer contact edges; check masonry and characters | Low |
| B3 | `r.TSR.History.ScreenPercentage=100`. Test `tsr100` | `[AntiAliasingQuality@3]` | History is 5120x2880 at this output | 0.5-1.2 ms, medium | Slightly blurrier in motion; [docs] 200 improves stability | Low. Judge grass shimmer by eye |
| B4 | `r.Lumen.TraceMeshSDFs.Allow=0`. Test `nosdf` | `[GlobalIlluminationQuality@3]` | [docs] Global distance field tracing cost does not depend on instance count; detail traces add per-mesh work in a dense scene | 0.2-0.8 ms, medium-low | Less fine indirect shadow near masonry | Low |
| B5 | `r.Lumen.ScreenProbeGather.DownsampleFactor=24` or 32; `...TwoSidedFoliageBackfaceDiffuse=0`. Test `probe32`, `noback` | `[GlobalIlluminationQuality@3]` | Fewer probes; [engine] the backface gather "adds some GPU cost" | 0.2-0.7 ms, low | Noisier GI in shade; flatter backlit leaves | Check under the trees |
| B6 | `r.Shadow.Virtual.SMRT.RayCountDirectional=4`. Test `rays4` | `[ShadowQuality@3]` | [docs] 4-8 rays "works well" | 0.1-0.4 ms, medium-low | Noisier penumbra | Low |
| B7 | `r.Lumen.TranslucencyVolume.GridPixelSize=64`. Test `tlv64` | `[GlobalIlluminationQuality@3]` | Only mist, fall and motes use it | 0.1-0.3 ms, low | Negligible | Low |

The blunt alternative is to ship High for GI and Shadow (measured 4.4 ms at camp together with reflections, post and effects at High). The pending preset lowers every group, including View Distance, which sets `r.ViewDistanceScale=0.8` [engine]. Grass would then cull at about 51 m instead of 64 m [inference], so look at the meadow edge.

Not worth changing: Lumen reflections (`r.Lumen.Reflections.Allow=0` measured no gain) and sky capture (0.2 ms).

## (c) Content and code changes, ranked

| # | Change | Where | Why | Expected gain, confidence | Visual cost | Risk |
|---|---|---|---|---|---|---|
| C1 | Make oaks `Rigid` too | `EmeraldReach.cpp:1111`: add `OakA`, `OakB` | [docs] WPO invalidates cached pages every frame; Rigid suppresses it. Oaks are the largest non-Nanite casters | 0.1-0.8 ms in views with nearby oaks, and fewer spikes, medium-low | Oak shadows stop swaying (the dapple the design wanted). Alternative: Rigid only beyond the arena, or lower oak wind distance | Low |
| C2 | Skip non-Nanite in coarse pages: `r.Shadow.Virtual.NonNanite.IncludeInCoarsePages=0` (test `coarse0`, then `DefaultEngine.ini`) | config | [docs] Coarse pages are a known cost for non-Nanite geometry | 0.1-0.6 ms, low | Tree shadows may go missing in fog shafts or at far sample points | Medium. A forum-reported engine bug concerns invalidation on actor destroy |
| C3 | Nanite for trunks (bark sections) and, as a trial, whole pines and bushes | `reach_import.py:121-129` (`SOLID`, `nan`), mesh sections | [docs] "Non-Nanite geometry is much more expensive to render into VSMs". Addresses the queue overflow | Unknown; could be positive for shadows and **negative** for base pass with masked WPO leaves. Low | LOD look changes; thin foliage can thin out | High. Nanite Foliage was Experimental in 5.7; I did not check its 5.9 status. Do not start with this |
| C4 | Wider-spaced or shorter-range grass, only if `view08` shows a gain | `EmeraldReach.cpp:614` (`Cell`), `:731-734` (cull and wind distances) | Fewer thin triangles, less WPO and velocity work | 0.1-0.6 ms, low | Thinner meadow | Low |
| C5 | Drop or shrink the mist sheets if a test shows cost | `ReachVista.cpp:404` | Large translucent overdraw | 0.05-0.4 ms, low, view dependent | Less depth between ridges | Low |
| C6 | `WeaverBounce` without shadow | `ReachLighting.cpp` table | One local VSM | <0.2 ms, low, camp only | Terrace goes flat (design note) | Low. Probably not worth it |

## Spikes (p99)

**What the data can and cannot say.** [code] `CalyxPerfCheck.cpp` records GPU time only as a median (`:100-108`) over a 2.5 s window (`:152`), so p99 is the 3rd to 5th worst frame and cannot be attributed to GPU, game or render thread. [measured] At High, p99 is 12.1 ms against a 6.5 ms median; at High plus 67% it is 6.8 against 5.1. So the spikes shrink a lot when GPU load falls, which points to periodic GPU work or GPU contention [inference, low]. Builds or other GPU users running during measurement would also produce this.

**First do this:** in `CalyxPerfCheck.cpp`, add GPU p99 and max, a count of frames over 1.5x median, and lengthen `Measure` to 10 s. Then repeat `base` twice. Without that, spike fixes are guesses.

Candidates, most likely first [all inference]:
1. **Shadow page invalidation and non-Nanite marking overflow** (oak wind, wind near the camera). Logged warnings exist. Tests: `r.Shadow.Virtual.Cache.ForceInvalidateDirectional=1` shows the worst case; C1, B2 are the fixes. `r.Shadow.Virtual.NonNanite.NumPageAreaDiagSlots=8` lists the largest casters (development build).
2. **Lumen surface cache and radiosity updates**, heavier at Epic. Test: run `giHi` with the new p99.
3. **Real-time sky capture.** [engine] Time slicing defaults to on. [measured] Turning capture off moved p99 only 16.1 to 15.3 ms.
4. **Garbage collection.** Default interval is about 60 s, and a 2.5 s window rarely includes it. Game thread median is low, but its spikes are not recorded.
5. **Streaming pools.** TextureQuality@3 sets a 1000 MB pool with no VRAM limit [engine]; textures here are few on a 24 GB card. Unlikely. Confirm with `stat streaming` and `stat Nanite` streaming in a development build.

### Shader/PSO hitches (a different, first-run problem)

- [engine] `r.PSOPrecaching` defaults to 1. `r.PSOPrecache.ProxyCreationStrategy` defaults to 1, which delays a component until its PSOs are ready, so the likely symptom is pop-in rather than a hitch. `D3D12.PSO.DiskCache` and `D3D12.PSO.DriverOptimizedDiskCache` default to 0, so reuse relies on the driver's cache.
- [code] The project sets no PSO options (only the `-CalyxTwoWindows` mode turns precaching off, `CalyxTwoWindows.cpp:35-42`), ships no bundled PSO cache that I found, and builds the whole world at `BeginPlay`, with some meshes made at runtime. There is no dedicated PSO wait screen that I found.
- [measured] A user file `Calyx_PCD3D_SM6.upipelinecache` (119 KB) exists. The profiler waits 20 s before measuring, so the supplied p99 values are probably not PSO compiles.
- Test in a development build: `-clearPSODriverCache`, `stat PSOPrecache`, `r.PSOPrecache.Validation=2`. [docs] Misses can be covered with a [bundled cache](https://dev.epicgames.com/documentation/unreal-engine/manually-creating-bundled-pso-caches-in-unreal-engine). AGENTS.md already asks for shader precompilation.
- If pop-in or hitching shows, hold a loading screen until `FShaderPipelineCache::NumPrecompilesRemaining()` reaches 0 ([PSO precaching docs](https://dev.epicgames.com/documentation/unreal-engine/pso-precaching-for-unreal-engine)).

## Suggested order

1. Add GPU p99 to the profiler and run tests 1 and 2.
2. Put confirmed B1, B2, B3 in `DefaultScalability.ini`.
3. Keep the pending High/67% default and frame cap; decide between 67 and 77% by eye.
4. Try C1, then B4/B5, then C2.

## Sources

- [Virtual Shadow Maps](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine) (partly read through a summarizer)
- [Lumen Performance Guide](https://dev.epicgames.com/documentation/en-us/unreal-engine/lumen-performance-guide-for-unreal-engine)
- [PSO Precaching](https://dev.epicgames.com/documentation/unreal-engine/pso-precaching-for-unreal-engine)
- [TSR FAQ](https://dev.epicgames.com/documentation/en-us/unreal-engine/temporal-super-resolution-frequently-asked-questions-for-unreal-engine)
- [Volumetric Fog](https://dev.epicgames.com/documentation/en-us/unreal-engine/volumetric-fog-in-unreal-engine)
- [Volumetric Cloud](https://dev.epicgames.com/documentation/en-us/unreal-engine/volumetric-cloud-component-in-unreal-engine) (search summary only)
- [Unreal Engine 5.7 release](https://www.unrealengine.com/en-US/news/unreal-engine-5-7-is-now-available) (Nanite Foliage status, search summary)
- [Forum: frame cap above refresh with VSync](https://forums.unrealengine.com/t/4-27-frame-pacing-issue-with-vsync-and-maxfps-higher-than-monitor-refresh-rate/2690240)
- The Fortnite VSM tech blog could not be read (HTTP 403), so nothing here relies on its text.

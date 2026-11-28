# Nexia PC presentation workstream

The portable [presentation primitives](../../src/loader/gh_presentation.h) and [software split-screen compositor](../../src/loader/gh_split_compositor.h) are available for host testing. The Xbox compositor, display mode adapter, two-player session, and timing overlay still need integration.

## Split-screen contract

`SplitTwoPlayers` takes the output size in pixels and a common game projection aspect as a positive width and height. It returns an integer tile and a centered, aspect-fitted content rectangle for each player. The vertical divider is the default with players left and right. The horizontal divider puts players above and below. An odd split dimension leaves one clear pixel at the join so both players receive the same area. Content fits each tile without changing its source aspect. A zero or too-small size leaves the layout unavailable.

The compositor clears the output, clips each draw to its own tile, and samples the corresponding player's completed view into that tile's content rectangle. Both player sources need to use the same projection aspect for equal visible viewport dimensions. The title configuration adapter will own the per-game split preference and translate it into the typed layout setting.

### Host rendering

`ComposeSplitRgb` accepts two completed, tightly packed RGB pixel spans and a separate caller-owned output. Both source surfaces must use the same aspect ratio. Their dimensions may differ. The software reference clears black, then samples pixel centers within each player's content via nearest-neighbor filtering. It rejects invalid surface sizes, mismatched source aspects, and output aliasing before writing the destination.

```sh
toolchain/test_gh_split_compositor.sh
toolchain/test_gh_split_compositor.sh --render /tmp/nexia-vertical.ppm
toolchain/test_gh_split_compositor.sh --render /tmp/nexia-horizontal.ppm horizontal
```

The first command checks exact pixels in both layouts, odd dimensions, clear bars, and invalid inputs. The preview commands use independently generated grids and circular markers to make view placement and aspect fit visible. The PPM outputs use fixture surfaces and require a C++20 compiler. No game binaries or third-party images are used.

### CoreWindow integration boundary

The current graphics bridge creates one physical swapchain on its CoreWindow thread in `BuildBridgeOnUi`. A guest sees a proxy swapchain, and the bridge copies from its render target into the acquired physical back buffer in `GfxPresent`. A future gated compositor can replace the single-source copy step in the normal D3D11On12 path with two texture draws using the calculated viewports and tile scissors. Draw the launcher overlay after composition, then retain the existing wrapped-resource release, flush, and physical Present sequence. The plain D3D12 copy probe and the default single-view path keep their existing behavior. [Existing graphics path](graphics.md#5-the-present-path)

Start the console probe with two independently rendered fixture textures on the existing device. Before accepting guest surfaces, the producer must supply each texture's dimensions, format, fresh frame ID, and the queue fence value that makes it readable. Hold the texture until the compositor finishes sampling it, then signal when it can be reused. Preserve the bridge's `g_swapDance` then `g_d11Mutex` lock order and validate fence ordering, overlay rendering, and swapchain recovery on the console. The fixture proves composition geometry only. Controller routes, saves, and guest process state belong to the local multiplayer workstream. This host prototype uses no Xbox-specific swap API.

## Frame timing contract

`FrameCadence` accepts an increasing frame ID and monotonic timestamp in microseconds within one guest session. Observe successful presentations of new guest content. Repeated refreshes must use the same frame ID and dropped submissions should be skipped. The sampler returns FPS, 95th-percentile interval, and worst interval over up to 120 recent intervals. Reset when the source, session, or clock changes. Use one sampler per independently rendered stream. Hide or mark readings stale when presentations stop.

Existing `FRAMEDT` samples occur at entry to `GfxPresent`. Runtime integration must choose a point that identifies fresh content and successful presentation. If the adapter can observe submissions only, label the result as submission cadence. Display refresh stays separate. [Current present path](../../src/loader/guest_loader.cpp)

`AdaptiveFrameTarget` starts at 60 FPS. A verified 120 Hz display mode and 60 consecutive frames of measured work at or below 7.5 ms qualify the 120 FPS target. Three consecutive frames over the 120 FPS budget return it to 60 FPS. Missing measurements or display support also return it to 60 FPS. Feed frame critical-path work time including both views and composition, excluding deliberate pacing waits. Scene changes and device recovery reset the policy. The thresholds are starting values for hardware validation. The policy selects a target independently of cadence measurement and cannot establish achievable rates.

Run `toolchain/test_gh_presentation.sh` with a C++20 host compiler. The tests cover layout fit, odd dimensions, invalid sizes, repeated frames, interval rollover, and target transitions. Xbox composition, display pacing, and workload measurement remain unverified.

# Helm issue #36 · Full-chart regression evidence

[Tracking issue](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/issues/36) · [Source under test](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/tree/ee59fe3379fa9c843fcb107dd77758a2c983708ea902034ba2d241cd1fb36209)

**Experimental software. Do not use these simulated scenarios for navigation or emergencies.** The chart fixtures run on Debian Trixie amd64 with Xvfb, Mesa software Vulkan and SDL dummy audio. No live scanner, physical GNSS receiver, loudspeaker or vessel was used.

## Screen matrix

Each link opens a full-size PNG from the same build. The alarm and anchor fixtures use synthetic receiver input. Traffic uses a synthetic voyage replay. Guidance uses an offline two-leg route.

| Scene | Pixels | Day | Dusk | Night |
|---|---|---|---|---|
| Traffic chart | 800 × 480 | [Day](traffic/800-Day-chart.png) | [Dusk](traffic/800-Dusk-chart.png) | [Night](traffic/800-Night-chart.png) |
| Traffic list | 800 × 480 | [Day](traffic/800-Day-list.png) | [Dusk](traffic/800-Dusk-list.png) | [Night](traffic/800-Night-list.png) |
| Local approach | 800 × 480 | [Day](traffic/800-Day-approach.png) | [Dusk](traffic/800-Dusk-approach.png) | [Night](traffic/800-Night-approach.png) |
| AIS-MOB detail | 800 × 480 | [Day](traffic/800-Day-beacon.png) | [Dusk](traffic/800-Dusk-beacon.png) | [Night](traffic/800-Night-beacon.png) |
| Alarm list | 800 × 480 | [Day](alarms/alarms-800-Day.png) | [Dusk](alarms/alarms-800-Dusk.png) | [Night](alarms/alarms-800-Night.png) |
| Anchor circle | 800 × 480 | [Day](anchor/guard-800-Day.png) | [Dusk](anchor/guard-800-Dusk.png) | [Night](anchor/guard-800-Night.png) |
| Armed watch | 800 × 480 | [Day](anchor/watch-800-Day.png) | [Dusk](anchor/watch-800-Dusk.png) | [Night](anchor/watch-800-Night.png) |
| Active route | 800 × 480 | [Day](guidance/guidance-day-800x480.png) | [Dusk](guidance/guidance-dusk-800x480.png) | [Night](guidance/guidance-night-800x480.png) |
| Traffic chart | 360 × 640 | [Day](traffic/360-Day-chart.png) | [Dusk](traffic/360-Dusk-chart.png) | [Night](traffic/360-Night-chart.png) |
| Traffic list | 360 × 640 | [Day](traffic/360-Day-list.png) | [Dusk](traffic/360-Dusk-list.png) | [Night](traffic/360-Night-list.png) |
| Local approach | 360 × 640 | [Day](traffic/360-Day-approach.png) | [Dusk](traffic/360-Dusk-approach.png) | [Night](traffic/360-Night-approach.png) |
| AIS-MOB detail | 360 × 640 | [Day](traffic/360-Day-beacon.png) | [Dusk](traffic/360-Dusk-beacon.png) | [Night](traffic/360-Night-beacon.png) |
| Alarm list | 360 × 640 | [Day](alarms/alarms-360-Day.png) | [Dusk](alarms/alarms-360-Dusk.png) | [Night](alarms/alarms-360-Night.png) |
| Anchor circle | 360 × 640 | [Day](anchor/guard-360-Day.png) | [Dusk](anchor/guard-360-Dusk.png) | [Night](anchor/guard-360-Night.png) |
| Armed watch | 360 × 640 | [Day](anchor/watch-360-Day.png) | [Dusk](anchor/watch-360-Dusk.png) | [Night](anchor/watch-360-Night.png) |
| Active route | 360 × 640 | [Day](guidance/guidance-day-360x640.png) | [Dusk](guidance/guidance-dusk-360x640.png) | [Night](guidance/guidance-night-360x640.png) |

## Helm safety and operation

* On the revision after #35, a physical M keystroke reached the MOB tool while entering a connection address. With the fix, the fixture types `marine.local` and upper-case M and verifies focus, field contents and absence of a MOB mark. Outside editors, plain M remains available. Ctrl+Space, Pause and the MOB button are emergency controls.
* In a live radar session the baseline reset changed the camera when registration was missing. The regression fixture exercises R and the north arrow, including split view and the companion scanner. The view stays in place without a registered origin.
* A forced storage error previously only produced a log message. Compare [the baseline](storage/before.png), [unsaved MOB](storage/unsaved.png) and [failed removal](storage/removal.png). The fixtures restore storage, wait for verification, and test restart.
* Touch **Traffic**, **Alarms**, **Anchor watch** or **Guidance**. Keyboard shortcuts are F7, F8, F9 and F10. Tests cover list selection, filtering and locating a contact, silencing and acknowledging an active emergency, guard-circle changes, confirmed disarm, route pause and resume, stop confirmation and interruption by MOB. Advancing a leg obeys the navigation engine's existing arrival and passage checks.

## Reproduction

Use a full chart build with testing enabled and the repository's pinned sources. From the project root on Trixie with the CI dependencies installed, run

```sh
cmake -S . -B build -G Ninja -DHELM_FULL_CHART=ON -DHELM_RADAR_NETWORK=ON -DBUILD_TESTING=ON
cmake --build build --parallel 4
cmake --build build --target helm-assets
ctest --test-dir build --output-on-failure
export SDL_AUDIODRIVER=dummy BBN_CAPTURE_ALARMS=1
out=$(mktemp -d)
for scenario in chart-tools traffic anchor-watch guidance
do
  xvfb-run -a -s '-screen 0 1024x768x24' build/helm-tests "--$scenario" "$out/$scenario"
done
build/traffic-load-tests
```

## Test and load results

All 45 offline and loopback CTests passed on the combined code. The boat setup CLI, full-chart storage and reset regressions, traffic, route and anchor captures and Vulkan smoke test also passed. [CTest results](ctest.txt) include the radar emulator and the vessel, replay and connector fixtures.

The review regressions check radar marker placement during heading loss and recovery, target clearing on a replay rewind, and a change from tracking to lost within one timestamp. The encounter tests keep a close-range warning active when motion is unavailable. Two broadcasts within a single publication interval preserve the emergency status of an active AIS-MOB device even when the latest text changes to `ASSISTANCE`. The replay fixture checks this again after seeking.

**Load case** · Each of 100 steps updates 32 of 4,096 AIS targets, an independent radar track with an identical printed number, ownship and chart pan. Both proximity warnings stayed distinct. The ten simulated seconds produced two warning starts and one combined initial sound. Selection survived movement and a stalled-reader refresh. The radar warning became unavailable on withdrawal. A simulated seek removed earlier traffic warnings and preserved MOB.

The optional [Vulkan test patch](render-load.patch) draws the chart and contact overlays at 800 × 480. In a disposable checkout of the linked revision, apply it with `git apply`, rebuild `traffic-load-tests` and run the executable under Xvfb from a writable directory. The patch uses offline chart mode with an isolated `load-cache` directory. [Before density adjustment](traffic/before-density.png) and [after](traffic/dense.png) show the same synthetic grid. Rendering uses Mesa llvmpipe. These measurements include neither a physical display nor a real GPU.

### Optimized Linux measurements

Three Release runs used the same synthetic contacts and a four-CPU cloud environment. [Raw output](release-load.txt) records the median, 95th percentile and process peak resident memory per run. The Vulkan times include the chart, overlays and pan. They exclude the helm menus and instrument widgets. All three runs presented 100 frames. No overlays were limited on the last frame.

| Run | Update median | Update p95 | With rendering median | With rendering p95 | With rendering peak RSS |
|---|---:|---:|---:|---:|---:|
| 1 | 6.9 ms | 12.9 ms | 49.0 ms | 98.8 ms | 234,156 KiB |
| 2 | 5.5 ms | 8.4 ms | 44.1 ms | 126.8 ms | 233,200 KiB |
| 3 | 4.5 ms | 7.2 ms | 27.5 ms | 94.2 ms | 234,948 KiB |

At this artificial density, the slowest run had a software rendering time of 126.8 ms at the 95th percentile. Peak RSS describes these finite runs. Long-duration field performance on marine hardware remains unmeasured. An earlier trial with the chart engine's default network settings logged terrain tile read errors. These results use the helm's offline setting and a separate cache. All three reruns finished without those errors.

## Build and test records

The [optimized Trixie amd64 suite](release-ctest.txt) also passed 45 of 45 cases. GitHub Actions builds use Trixie amd64 and arm64, Windows MSVC x64 and ARM64EC on native Windows ARM64 runners, and separate runtime checks. See [SignalK Mini #95](https://github.com/bareboat-necessities/signalk-mini/pull/95) for upstream protocol tests.

| PR | Scope | Revision | Platform runs | Sanitizers and Valgrind |
|---|---|---|---|---|
| [#37](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/pull/37) | Helm safety | [f56da7e](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/commit/f56da7e4f6e31ebdf7e4ca77de73576863f7f1f8bb854dcd0bc30cb84d4eefe5) | [Build and release](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/actions/runs/53192804064) | [Runtime reliability](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/actions/runs/53192804058) |
| [#38](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/pull/38) | Local alarms | [9ca4a5b](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/commit/9ca4a5bb14ee226f1af1e4e712450da39990362a02ff2344425c95f8eb4cd320) | [Build and release](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/actions/runs/53193967957) | [Runtime reliability](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/actions/runs/53193967988) |
| [#39](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/pull/39) | AIS lifecycle | [189fcd8](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/commit/189fcd8dec2fabb51ff32cdc5c92e5ccaf81eccc0b138709d36b94535f10044f) | [Build and release](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/actions/runs/53194424668) | [Runtime reliability](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/actions/runs/53194424787) |
| [#41](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/pull/41) | Anchor watch | [c8943b8](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/commit/c8943b8b3a2251e88cb6ca758edb763d99457f5ecfc1f4522fe426901a46b51c) | [Build and release](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/actions/runs/53194028547) | [Runtime reliability](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/actions/runs/53194028531) |
| [#40](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/pull/40) | Active guidance | [ba47f40](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/commit/ba47f401258fbffb509705e03322e11416207025aea82699a0b722f239e48e51) | [Build and release](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/actions/runs/53194776094) | [Runtime reliability](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/actions/runs/53194776108) |
| [#42](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/pull/42) | Traffic and encounters | [ee59fe3](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/commit/ee59fe3379fa9c843fcb107dd77758a2c983708ea902034ba2d241cd1fb36209) | [Build and release](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/actions/runs/53201011634) | [Runtime reliability](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/actions/runs/53201011649) |

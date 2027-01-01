# Helm issue #36 · Full-chart regression evidence

[Tracking issue](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/issues/36) · [Source under test](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/tree/2fdb91de756132fe0a5178a2afb307ac1f4b8134d6b3e0bab8f3d922630aff1b)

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

**Load case** · Each of 100 steps updates 32 of 4,096 AIS targets, an independent radar track with an identical printed number, ownship and chart pan. Both proximity warnings stayed distinct. The ten simulated seconds produced two warning starts and one combined initial sound. Selection survived movement and a stalled-reader refresh. The radar warning became unavailable on withdrawal. A simulated seek removed earlier traffic warnings and preserved MOB.

The optional [Vulkan test patch](render-load.patch) draws the chart and contact overlays at 800 × 480. In a disposable checkout of the linked revision, apply it with `git apply`, rebuild `traffic-load-tests` and run the executable under Xvfb. [Before density adjustment](traffic/before-density.png) and [after](traffic/dense.png) show the same synthetic grid. Rendering uses Mesa llvmpipe. These measurements include neither a physical display nor a real GPU.

The initial local build used GCC with optimization disabled for rapid iteration. The 100-frame run presented every frame. Median elapsed time was 86.9 ms, p95 was 293.0 ms and process peak RSS was 350,584 KiB with other tests sharing the machine. This is a software-rendering stress result. Timing on installed helm hardware remains unmeasured.

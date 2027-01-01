# Active route instruments

**Experimental. Do not rely on this application for navigation or emergencies.**

Choose **Chart → Routes**, check a route, then choose **Start guidance**.
In **Chart**, **Chart + Gauges** or **Chart + Data**, tap **Guidance** at
the upper left of the chart or press **F10**. The panel and the route console
read the same active leg from the chart engine. Switching workspaces,
resizing the window and closing the panel leave that leg active.

## Reading the panel

The first line gives the leg number and target waypoint. **BRG** is the
bearing to that waypoint in degrees true. **Leg** is distance to the waypoint
in nautical miles. **VMG** is speed toward it in knots. A negative value
means the distance is increasing.

**XTE** gives the signed cross-track error in metres. Negative is port,
positive is starboard when looking along the leg. The indicator reaches
the end of its scale at ±25 m. The numeric value continues beyond that
range. The engine normally reports off track above 25 m and clears the
warning at 85% of that threshold. A narrower checked route corridor can
require **Recheck passage** sooner.

**TTG** shows minutes to the waypoint, rounded up. **WPT ETA** is the
estimated time there. The destination line gives distance left and estimated
arrival at the last waypoint. Times are UTC. **+1d** means the following
UTC day. The engine uses current closing speed for the waypoint, then
planned speeds, transit allowances and holds for later legs. Missing motion
or no closing speed can leave an estimate unavailable. A lost or expired
fix clears live values. A live fix expires after five seconds.

**UKC** and **Overhead** give the minimum under-keel and overhead clearances
available from the checked route in metres. They depend on chart coverage,
the boat profile and passage assumptions. They cannot replace current
depth, tide or bridge information. Treat missing clearances and **Recheck
passage** as reasons to review the route before proceeding.

## Actions

- **Pause** and **Resume** use the engine's guidance controls. The engine
  may require another passage check before resuming.
- **Next** asks for confirmation. The engine accepts an advance only after
  arrival, any required hold and its passage checks. It rejects an early
  skip or a missed waypoint. Review the route in the console if a waypoint
  was missed. Confirming the last arrival completes the route.
- **Stop** asks for confirmation before ending guidance. **Cancel** keeps
  the active leg. A change of leg or route cancels the pending confirmation.
- **Close**, **Esc** or **F10** dismisses the panel. **Tab** moves keyboard
  focus and **Enter** activates a focused control.
- **MOB** interrupts the panel. Use the red button or **Pause** key. After
  ending MOB, reopen **Guidance** to inspect the same route.

## Offline reproduction

Build the full chart with tests and the engine's chart test fixtures.
On Linux with a Vulkan driver, SDL2 and Xvfb, run from the repository root.

```sh
cmake -S . -B build -G Ninja -DHELM_FULL_CHART=ON -DBUILD_TESTING=ON
cmake --build build --target helm-tests route-touch-tests
ctest --test-dir build -R route-touch-tests --output-on-failure
out=$(mktemp -d)
SDL_AUDIODRIVER=dummy xvfb-run -a -s '-screen 0 800x640x24' build/helm-tests --guidance "$out"
ls "$out"/guidance-*.png
```

The fixture uses a synthetic harbor with two legs and generated GNSS
reports. It exercises touch, keyboard operation, workspace changes, MOB
recovery, stale fixes, arrival and confirmation. The chart console test
starts guidance through the editor and checks external pause, fix loss
and stop at both display sizes. No hardware or network is required beyond
a working graphics driver, which may be software Vulkan.

## Full-chart captures

These screenshots use Xvfb, Mesa software Vulkan and the offline test
harbor. The positions and arrival estimates are simulated. Select any
capture to inspect the original size.

| Mode | 800 × 480 | 360 × 640 |
| --- | --- | --- |
| Day | ![Day, landscape](guidance-day-800x480.png) | ![Day, portrait](guidance-day-360x640.png) |
| Dusk | ![Dusk, landscape](guidance-dusk-800x480.png) | ![Dusk, portrait](guidance-dusk-360x640.png) |
| Night | ![Night, landscape](guidance-night-800x480.png) | ![Night, portrait](guidance-night-360x640.png) |

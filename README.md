# BBN Chartplotter Front End

[Download the latest binaries](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/releases/latest) · [All releases](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/releases)

## Run the helm

The C++20 helm opens on Home in a resizable 800 × 480 SDL2 window.
Release builds use the Vulkan chart engine, local chart coverage and the
[radar scope, overlay and split views](docs/radar/README.md). Use **Radar**
and choose **Overlay** or **Split**. Narrow displays use tabs. Radar starts
with simulated returns until a server is selected. A Vulkan driver is required.

**Experimental. Do not rely on this application for navigation or emergencies.** Selecting a radar
server can connect to real equipment. The radar client starts read-only. Enabling
and confirming a command can change scanner settings or start transmission.

### Startup display

Use `--fullscreen` to fill the desktop at its current resolution. Use
`--page` to open a chart layout directly. Both options apply to the helm
for this run and take effect after setup if the wizard opens.

```sh
chartplotter-front-end --fullscreen --page gauges
```

| Option | Starting layout |
| --- | --- |
| `--page chart` | Chart |
| `--page gauges` | Chart + Gauges |
| `--page data` or `--page numeric` | Chart + Data (numeric instruments) |

You can also write `--page=gauges`. Press **Esc** to return to Home.

### Boats without optional equipment

Combine any of these options for one run, including with `--demo`. They leave
saved settings unchanged. This example hides the autopilot, wind instruments
and radar.

```sh
chartplotter-front-end --no-autopilot --no-wind-sensor --no-radar
```

| Option | Effect |
| --- | --- |
| `--no-autopilot` | Hide the Autopilot launcher and standby controls. |
| `--no-wind-sensor` or `--no-wind` | Hide wind instruments on both panels. |
| `--no-compass` or `--no-heading` | Ignore external heading and skip the Signal K heading subscription on both radar channels. Radar can still use true bearings supplied by the scanner. |
| `--close-nm`, `--cpa-nm`, `--tcpa-minutes` | Set [traffic warning thresholds](docs/traffic/README.md). Defaults are 0.1 NM, 0.5 NM and 15 minutes. |
| `--no-radar` | Hide Radar, disable **4** and skip radar connections, simulation and preference access. |

**Boat data** and **Instruments** also respect `--no-speed-through-water` (`--no-stw`) and
`--no-attitude`. Heading and attitude share a row while either is enabled.
The helm accepts `--no-engine-rpm` (`--no-rpm`), `--no-oil-pressure` and
`--no-fuel-gauge` (`--no-fuel`) for equipment without instruments yet.

GPS is always included. There is no `--no-gps` option. GPS position, speed
over ground and course over ground remain available with every combination.

### Settings

Tap **Settings** on Home, or the strip at the bottom of any page and then **Settings**.
Each row shows its value now. Tap it to change it. **Back** returns to where you were.

| Section | Rows |
| --- | --- |
| Charts | Manage charts, chart updates, downloads, storage used, soundings, import from USB |
| Display and units | Day, Dusk or Night, depth, distance and speed units, boat dimensions, size of symbols and text, instruments |
| Boat | Length, beam, draft, air draft, clearances for routes, antenna position |
| Devices | Connections, preferred sources, radar, autopilot |
| Alarms | Limits, sound test |
| System | Setup wizard, voyage recording, version, About |

Units apply at once everywhere: on the chart, in the gauges, in the alarm limits
and in the details of an object. Stored values stay in metres, nautical miles and
knots, so a change of unit never moves an alarm. Radar ranges stay in nautical miles.
Position accuracy, cross-track error and the calibration of a depth sounder stay in metres.

**Chart updates → Check** asks the publishers for newer packs. Nothing is checked or
downloaded by itself. With **Chart downloads** off, the row explains why it cannot
check and **Allow and check** turns them on. Updating needs the internet. Installed
charts never do. Charts are always drawn from installed packs, also when downloads are on.

Units, boat and downloads are kept in the setup profile that the wizard uses. A new
language or chart folder is the only change that needs a restart, and Settings says so.

### Setup wizard

The full application opens setup on first use. Choose **Settings → Setup wizard** or press **F6** to change a section later. Use `--setup` to walk through all five steps or `--skip-setup` to bypass setup and chart repair for this run. A completed viewer profile also works here.

1. **Welcome aboard.** Choose the language and units.
2. **My boat.** Tap a measurement on the picture to enter it. Leave anything unknown blank. The trash key on the keypad clears a value.
3. **Routes.** Enter cruising speed and clearance margins if known. The profile stores dimensions in metres and cruising speed in knots. The routing planner can use the boat without replacing existing named routing profiles. Clearance margins alone do not account for tide, datum or survey uncertainty.
4. **Charts.** Select, import, install or update packs with the [engine’s chart manager](https://github.com/bareboat-necessities/bbn-chartplotter/blob/main/docs/setup.md). The engine reads the [current v5 catalog](https://github.com/bareboat-necessities/bbn-charts-packs/releases/download/catalog-v5/catalog.json) and verifies downloaded packs.
5. **All set.** Review the settings, choose a starting view and tap **Start Chartplotter**.

Setup saves unfinished selections in the shared profile. The helm uses the same cache as the viewer and draws only installed charts. On Linux the cache is `$XDG_CACHE_HOME/chartplotter` or
`~/.cache/chartplotter`. On Windows it is `%LOCALAPPDATA%\bbn-chartplotter\cache`.

If you run the viewer with `--cache-dir DIR`, pass the same option to the helm.
The helm reads the pack directory from the viewer's completed setup profile.
Use `--config FILE` to select another profile or `--packs-dir DIR` to override
the pack directory. Without a custom pack directory, both use `packs` inside
the cache.

Before a GPS fix the chart opens at the viewer's saved position, scale, rotation
and tilt. Without a saved view it shows the latest installed pack or the world
overview. The first fix centers the chart on the boat unless you have panned.
Zoom out to the world map to see outlines of cached coverage and the shadow on the night side of Earth. The shadow follows the sun and fades as you zoom in. Zoom in for
local detail. Coverage outlines indicate available data and do not establish
navigable water.

To open a specific chart, set `BBN_CHART_FILE` to its local path. This skips
the viewer's startup view. Until a fix arrives the camera starts at the demo
location, so you may need to zoom out and pan to the chart.

### Voyage recording and playback

Use `--record voyage.jsonl` with a new filename. Review it offline with
`--replay voyage.jsonl` and open **Settings → Voyage recording → Replay** for playback
controls. Tap the status strip and choose **Recording → Start** to record from now on without
restarting. Files go to `voyages` beside the display preferences. **Stop** closes the file.
See [storage limits and format](docs/vessel-data.md#voyage-recording-and-replay).

### Onboard instruments

Choose **Settings → Connections → Add device**. Choose a cable or boat network
for NMEA 0183, AIS only, SeaTalk 1 or UBX. Choose GPS service for GPSD
discovery and pinning, or Signal K server to enter a discovery URL.
For USB devices on Linux, **Available ports** prefers stable
`/dev/serial/by-id/` links. **Baud rate** defaults to **Auto** for new
serial inputs. The suggested device name is editable.
**Save for later** keeps the input disabled. **Save & connect** opens a review
before applying. Choose a preferred receiver once per instrument in
**Settings → Preferred sources**.
For example, changing **GNSS** moves position and ground motion together
while **Depth sounder** keeps its own preference and calibration. Select
**Heading / AHRS / INS** to inspect magnetic heading and the true heading
calculated from GNSS position and the offline World Magnetic Model.
Use **Connections → Menu → Advanced** for numeric priority, independent motion
and the shared recovery delay. The [connection guide](docs/vessel-data.md#touch-setup)
describes the new v2 profile. Existing v1 profiles must be set up again.

### GNSS antenna position

Open **Settings → Antenna position** and choose the receiver. You can also open **Antenna position** from its connection details.
Set the position for each receiver, including backups. Saving keeps the
current source preference and the live connections running.

With boat length and beam set, tap or drag the antenna on the hull.
For precise entry, enter both distances and tap the direction buttons to
change sides. Measure from the bow or stern, or from midships when length
is unknown. Measure the lateral distance from the centerline. **Center** sets
both distances to zero. **Clear** removes both and leaves elevation alone.
Enter elevation above or below the waterline, or leave it blank if unknown.
Choose **Save**. A position outside the hull needs a second tap to confirm.

The reported fix stays at the antenna. The chart uses the offsets of the
receiver supplying position, including during automatic failover. An old
boat-wide offset cannot identify a receiver and is ignored. Enter it on the
appropriate receiver after upgrading.

### GPSD

[Touch connection settings](docs/vessel-data.md#touch-setup) are under **Settings → Connections**.

The helm checks `127.0.0.1:2947` and then looks for a single IPv4
`_gpsd._tcp` service on the local network using Avahi or Windows DNS-SD.
Discovery and reconnect run in the background. On an untrusted network or
when several services are present, set `BBN_GPSD=host:port` to pin the source.
For a daemon with several devices, set `BBN_GPSD_DEVICE` to the exact device
path reported by GPSD (for example `/dev/ttyACM0`). Without a pin, reports
from a second device suspend the fix as ambiguous. Restart after changing
the environment. Use `BBN_GPSD=off` to disable GPSD alone. GPSD's JSON connection is read-only
and unauthenticated. It needs no GPSD daemon on the display if the boat has
a network server.

A valid 2D or 3D fix supplies position, available speed in knots and true course.
Pan to stop following the boat. Tap the north arrow or press **R** to resume.
Fix loss or a disconnect clears live readings. A fix expires after five seconds.
Unavailable readings including wind and depth remain blank. GPS course is never
treated as radar heading. Radar registration still uses the scanner and its
time-aligned Signal K navigation data.

Use `--demo` to disable live vessel inputs and show simulated instruments. The
[earlier camera-only captures](docs/native/README.md) illustrate layout.
The [Vulkan captures](docs/radar/README.md#native-captures) show chart rendering.

Choose **Chart** for the full workspace, **Chart + Gauges** for up to four
gauges or **Chart + Data** for up to six numbers. Open **Settings → Instruments**
or tap any instrument to add, change, reorder or remove readings. Choose
**Save** to keep both layouts. The instruments move below the chart in portrait.
Switching layouts and resizing preserve the camera and readings.

See the [instrument guide and screenshots](docs/instruments/README.md) for
available readings, units, depth references and data quality indicators.

| Action | Touch or mouse | Keyboard |
| --- | --- | --- |
| Choose a layout | Tap a large launcher on Home | **1**, **2**, **3** |
| Open radar | Tap Radar on Home | **4** |
| Inspect [traffic](docs/traffic/README.md) | Tap Traffic on the chart or under Radar → Targets | **F7** |
| See what works and what does not | Tap the status strip at the bottom | None |
| Return Home | Tap the grid or title at top left | **Home** |
| Select Day, Dusk or Night | Tap the current mode in the header or Display Mode on Home | **D**, then **Tab** and **Enter** |
| Move focus and activate | Tap a control | **Tab** or **Shift+Tab** to highlight a control, then **Enter** or **Space** to activate it |
| Pan | Drag with one or two fingers or the left mouse button | Arrow keys |
| Zoom | Pinch, scroll over the chart or tap **+** or **−** | **+** or **−** |
| Rotate | Drag left or right with three fingers or the right mouse button | **Q** or **E** |
| Tilt | Drag up or down with three fingers or the right mouse button | **W** or **S** |
| Level, return north-up and recenter | Tap the north arrow | **R** |
| Open the route editor | Chart → Routes | **Ctrl+Alt+Q** |
| View the active leg | Tap **Guidance** in a chart layout | **F10** |
| Inspect or set an anchor watch | Home → Anchor Watch | **F9** |
| Mark a person overboard | Tap the red **MOB** button | **M** outside text entry, **Ctrl+Space** or **Pause** |
| Go back | Dismiss the panel or tap Home | **Esc**, **Backspace** or **Back** closes the panel, returns Home, then exits from Home |

The display mode applies to every workspace. The app saves it in the `mode`
file in SDL's per-user preference directory for `BBN/Chartplotter`. Missing
or unrecognized preferences start in Day. **Settings → Soundings** hides
chart soundings for this session.

### Status strip and Status page

The strip at the bottom of every page except Radar shows four facts:

- **Chart** under the center with its scale, and whether downloads are off. It warns
  about charts that are loading, hidden, missing or broken. Where no chart has detail it
  says **NO DETAILED CHART**. The coastline alone has no depths and no hazards.
- **Scale** of the view. Above twice the scale of the chart it shows the factor.
  **OVERZOOM** starts at 4× and **EXTREME OVERZOOM** at 10×. Enlarging a chart adds
  no detail and no accuracy.
- **Depth unit** of every chart in the view. Raster charts keep the unit printed on
  them. **MIXED UNITS** or **UNITS UNKNOWN** means you must check each sheet.
- **GPS** fix and position, and how long ago a lost fix was received.

The depth unit and the worst chart warning also appear on the chart itself.

Tap the strip to open **Status**. Each row shows the state, the source and the age of
one system, with a button to fix it: GNSS, heading, depth, wind, AIS, radar,
autopilot, charts, forecast, recording, storage and alarm sound. A check mark means
that it works. Anything unknown, missing or off says so.
**Charts → Manage** opens the chart manager and returns here when you close it.
**Alarm sound → Test** plays the tone once. Listen for it. The helm cannot tell
whether a speaker is connected.

### GRIB forecasts

On Chart choose **Weather** or press **F4**. Pan first to center the desired
area. Select the width of the square in degrees, GFS or regional NAM, wind or
air temperature, and forecast lead time. **Download** requests one field and
one forecast hour from NOAA NOMADS over HTTPS. The request includes the area
around the chart center. It uses a six-hour model cycle at least six hours old.
Check the valid UTC time and model coverage. Areas crossing the date line or
poles need a different center or width. **Cancel** stops the transfer.

To use a local GRIB1 or GRIB2 file, place it in the chart cache's
`forecasts` folder, then reopen Weather. Tap the filename to cycle through
files and choose **Open offline**. **Fit** frames the forecast. **Overlay**
toggles its visibility. Use **Previous**, **Play** and **Next** on multi-time
files. A failed load keeps the previous forecast available.

### Inspect and find chart objects

Tap the chart to ask what is there:

- **An object** opens a small card: *Green can buoy 7, Fl G 4s*, and its distance and
  bearing from the boat. A circle marks it on the chart. You need not hit it exactly.
  **Next** goes through the others within reach: traffic first, then hazards, aids to
  navigation, other points, lines and areas. **Details** lists everything that the chart
  knows, with the chart edition. You can move the chart while the card is open.
- **Open water** shows one line with the charted depth, its unit and datum, and the
  position. It goes away when you move the chart, or after 10 seconds.

Depths and clearances round to the safe side. **Depth unknown** and **datum unknown**
mean that the chart does not say.

**Hold** a finger on the chart to open **What's here**. It lists every object within
reach, and it can **Add waypoint**, **Measure from here** or **Center here**.
**Add waypoint** starts a new route there. An unfinished route stays among the saved ones.

**Search** finds objects by name, type or both in the installed charts, the nearest to
the chart center first. Tap a result to see it on the chart. This stops following the
boat. The results stay until the next search.

Tapping the chart does not ask anything while MOB, a route or the ruler is open, or while
you place an anchor. With a keyboard, **F3** reads the center of the chart.

## Routes and measurement

On **Chart**, tap **Routes**, then tap the chart to add waypoints. Tap the last point or press **Enter** to finish. Use **More** to save the draft or edit the boat, and **Check** to review the route. The ruler can also turn a measurement into a route with **Make route**. The engine draws the points and legs and performs the checks. See the [route editor guide](https://github.com/bareboat-necessities/bbn-chartplotter/blob/main/docs/user-guide.md#plan-a-route) for gestures and guidance.

Once guidance starts, tap **Guidance** in any chart layout to see the next waypoint,
cross-track error, closing speed, arrival estimates and available clearances.
See [active route instruments](docs/guidance/README.md) for controls, units and loss of fix.

### Man overboard

**MOB** opens the chart and records the first position and time. Repeated presses show the same mark. A lost or stale fix up to two minutes old is labelled with its age. With no usable fix, tap the chart to place the mark. **Move mark** corrects a position. **Show** brings it back into view. **End** asks for confirmation before deleting it. A live session saves the mark in the cache and restores it after a restart. Demo and replay leave live marks alone. While editing a connection, radar server or route, use the red button, **Ctrl+Space** or **Pause**. Plain **M** belongs to the editor.

**MOB unsaved** means the current mark or correction may be missing after restart. **Old MOB may return on restart** means removal has not been verified. Keep the helm open and check storage. The in-memory mark remains usable and the helm retries in the background every two seconds. The warning clears only after the new mark is read back or removal is verified.

**No distress alert is sent.** Keep watch on the person. Wind and current can carry them away from the mark. The direct line ignores land, depth and hazards.

### Anchor watch

On the full live chart, choose **Home → Anchor Watch** or press **F9**.
Choose a 5–500 m radius in 5 m steps. **Arm at GNSS** fixes the center at
the current position. To mark the point where the anchor was dropped,
use **Pick on chart**, pan and zoom under the crosshair, then tap
**Use crosshair**. Check the coordinates before **Arm at chart point**.
Both options require a fresh live position from an identified receiver.
A degraded fix or known error radius at least as large as the watch radius
blocks arming.
Demo and replay neither load nor change a live watch.

The chart shows the fixed center and guard circle. Tap the anchor readout
or press **F9** to inspect the distance from that center, true bearing to
the boat, reported accuracy and monitoring state. **Save radius** changes
only the radius. **Show circle** moves the camera. **Disarm…** requires a
separate **Disarm now** confirmation. Alarm acknowledgement and silence
never disarm or move the watch.

- Monitoring runs in every workspace. A breach requires five continuous
  seconds outside the radius plus the reported accuracy. If the accuracy
  interval crosses the boundary, the watch reports uncertainty. Without an
  accuracy estimate the display says so and uses the measured distance.
  A breach clears more than 1 m inside the boundary after accounting for
  accuracy. A lost fix cannot clear a breach.
- With both horizontal antenna offsets configured, the watch uses midships.
  Nonzero offsets require true heading. Otherwise it binds to the original
  GNSS receiver. Incompatible receiver changes interrupt monitoring until
  the original reference is available. They never move the center.
- **F6** and **Settings → Setup wizard** ask for confirmation if the watch is
  armed or alarms are open. **Cancel** stays at the helm. **Enter setup** keeps
  live inputs, anchor timing and audible alarms running. The footer shows the
  alarm count and highest-priority message. Tap it or press **F8** to return to the alarm list.
  **Ctrl+Space** or **Pause** interrupts setup for MOB. Setup is blocked during MOB.
  Completing or closing the wizard returns to the same helm. Restart when safe
  to apply profile changes, including hull dimensions and chart storage.
  First-run and command-line startup setup precede live monitoring.
- The live watch is stored in `mode.anchor.json` beside display preferences.
  After restart, check the **Monitoring gap** warning and verify fresh GNSS
  data. The same warning appears after a monitoring pause over five seconds.
  No monitoring takes place while the application is stopped. Storage errors
  need operator attention. Verify the actual arm state after any failure.

To reproduce on Debian with the full test build, run
`ctest --test-dir build -R anchor-watch --output-on-failure` and
`xvfb-run -a -s '-screen 0 800x640x24' build/helm-tests --anchor-watch "$(mktemp -d)"`.
The second scenario generates day, dusk and night watch and guard-circle
images at both 800×480 and 360×640, and simulates drift while on Home.

### Other controls

**Autopilot** in demo mode adjusts only the demo heading. In a live session
the helm uses the [Signal K v2 autopilot API](https://github.com/SignalK/signalk-server/blob/master/docs/develop/rest-api/autopilot_api.md).
Set `BBN_PILOT_SERVER` to an HTTPS origin (or a local emulator at
`http://127.0.0.1:port`) and `BBN_PILOT_IDS` to a comma-separated list of
explicit provider device IDs. A provider must bridge the installed device,
whether SeaTalk1, NMEA 0183, NMEA 2000 or Pypilot. Check that the provider
reports offline devices promptly and authorizes each request. The helm has
no direct bus driver. Never expose unauthenticated pilot control on a network.

Optionally append the protocol to each ID, for example
`BBN_PILOT_IDS=wheel:SeaTalk1,backup:NMEA0183,drive:NMEA2000,tiller:Pypilot`.
While Pypilot reports disengaged, **Calibrate…** guides you through the
[Pypilot calibration sequence](https://github.com/pypilot/pypilot_doc/blob/master/pypilot/docs/index.en.md#calibration-instructions).
Follow the device manual and confirm each step locally. The guide sends no
commands and cancels on lost status or engagement. SeaTalk and NMEA device
commissioning depends on the specific hardware and must be done on the pilot.

Tap **Select pilot** and cycle the ID while disengaged. Verify the displayed
ID, compass mode, target and steering state at the physical pilot. **Engage…**
opens a separate confirmation for up to eight seconds. A fresh position and
heading are required. Use **−1°** or **+1°** to adjust a steering pilot.
**Standby** requests disengagement. Check the reported state after every
command. **Close** leaves the physical pilot unchanged. Keep a watch and be
ready to take manual control. On lost communication or an unconfirmed
command, use the physical controls immediately. Reconnection only reads
status. The helm never retries an unconfirmed command.


**Power Off** lets you cancel or simulate shutdown. Tap **Wake display**
to return. The operating system stays on.

### AIS report age and replay

The vessel service keeps up to 4,096 MMSIs and 64 trail points per vessel.
A receiver or local/remote position source change starts a new trail.
A report without coordinates is available to inspectors but never drawn at
an invented position. All categories (A/B, base, aid, SAR aircraft and
locating devices) use the same conservative **display** retention. Mark a
position stale after 180 s, and evict a target after 600 s without any report
or earlier under capacity pressure. A static change does not refresh a fix.
Reports with no position use last receipt for the stale flag. Use the
individual position, speed and course times for predictions. Solid arrows
show true heading and outlined arrows show COG. Each expires independently
after 30 seconds. A dot means neither is current.

New voyage records include target category, static details, quality flags,
motion times, remote field ownership and the latest received safety text.
Older recordings have unknown values for missing fields. Replay advances
from recorded ticks. A seek rebuilds traffic from the log. Provider-specific
source IDs are meaningful only in that session. Missing or remote accuracy
flags remain unknown. Local safety broadcasts have a 95-character limit.

## Install a release

Choose **arm64** for a Raspberry Pi running 64-bit Debian Trixie or a
Windows 11 on Arm device. Windows Arm uses Arm64EC with x64 dependency DLLs
and requires the [Visual C++ Redistributable for Arm64](https://aka.ms/vc14/vc_redist.arm64.exe).
Choose **amd64** for an Intel or AMD 64-bit PC.

- **Debian 13 Trixie** — download the matching `.deb`. From its directory, run
  `sudo apt install ./bbn-chartplotter-front-end_*.deb` with only that package
  present. Launch `chartplotter-front-end`.
- **Windows** — extract the matching ZIP and run `bin/chartplotter-front-end.exe`. Keep the entire directory together.

Each release includes `SHA256SUMS`. Check your download with
`sha256sum --ignore-missing -c SHA256SUMS` on Debian or compare the output of
`Get-FileHash -Algorithm SHA256 <filename>` with the listed hash in PowerShell.

## Build

Use Git, CMake 3.25 or newer and a C++20 compiler. A full build needs an engine with the public `CHART_API::ChartTools` target. CMake downloads the pinned engine revision and verifies its SHA-256 checksum. To use a matching local checkout pass `-DFETCHCONTENT_SOURCE_DIR_CHART_API=/path/to/bbn-chartplotter`. To use an installed SDK pass `-DHELM_INSTALLED_SDK=ON -Dchart_api_DIR=/path/to/lib/cmake/chart_api`. The SDK build also uses the pinned wizard source for its live status footer. Use the source override above for offline builds. Build the SDK with `-DCHART_API_TEST_FIXTURES=ON` to run the synthetic route tests against it.

The front end uses public headers under `chart_api/` and exported CMake targets. It provides the boat and route settings pages to the engine wizard. The same engine controls handle pack selection, installation, measurement and waypoint overlays in both applications. To use a local widgets checkout, pass `-DFETCHCONTENT_SOURCE_DIR_UWD=/path/to/ui-widgets-depot`.

### Debian 13 (amd64 or arm64)

```sh
sudo apt-get install build-essential ca-certificates git cmake ninja-build libsdl2-dev nlohmann-json3-dev libcurl4-openssl-dev libevent-dev libavahi-client-dev python3-websockets \
  fonts-dejavu-core glslang-tools pkg-config libgdal-dev libeccodes-dev libarchive-dev liblzma-dev \
  libcairo2-dev libgeos-dev libproj-dev liblua5.4-dev libpng-dev libpango1.0-dev libfribidi-dev \
  librsvg2-dev libsqlite3-dev libssl-dev libvulkan-dev libxml2-dev libzstd-dev mesa-vulkan-drivers
cmake -S . -B build -G Ninja
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
./build/chartplotter-front-end
```

### Native Windows (MSVC)

Install Visual Studio with Desktop development with C++ and a Windows SDK.
Use Ninja and micromamba in PowerShell. The build script uses the pinned
engine's Windows packaging helper. It checks the DLL closure, copies runtime
data and licenses and creates a portable ZIP. Use `arm64ec` in place of `x64`
when building on Windows 11 Arm with the Arm tools installed.

```powershell
$env:CONDA_SUBDIR = "win-64"
micromamba create -y -p C:\helm-env -f tools/windows-environment.yml
./tools/windows.ps1 C:\helm-env x64
```

### Source layout

- `src/app` owns the SDL event loop, state and chart navigation updates.
- `src/chart` owns chart interaction and Vulkan composition.
- `src/ui` owns Home, boat and GPS setup, MOB, route editing and guidance, instrument layout, panels and themes.
- [`src/vessel_data`](docs/vessel-data.md) owns GPSD, simulation, selection and expiry. `src/chart/vessel.cpp` maps selected values to the engine.
- `src/network` provides discovery and UTC parsing for multiple data sources.
- `src/radar` owns Signal K radar, controls, registration and the scope.

### Troubleshooting and CI

GitHub Actions builds and tests both architectures on Debian and Windows.
Pushes to `main` publish one release after all four packages pass. Pull requests
and manual runs of **Build and release** provide Actions artifacts only.
Linux also uploads `captures-trixie-<architecture>` with a log,
PNG captures of Home, the selector and all three workspaces, portrait and
larger-window examples, and a nine-second MP4 of layout and mode changes.

To reproduce the capture on Debian, run the application in a private Xvfb
display. The script uses a temporary preferences directory, checks the dimensions
of each capture and verifies that a click changes the chart after resizing.

```sh
sudo apt-get install ffmpeg xauth xdotool xvfb
timeout 180s xvfb-run -a -s '-screen 0 1280x800x24 -noreset' bash tools/capture.sh
```

Results go to `build/captures/`. Pass an executable path and output directory
as the first and second script arguments to override the defaults.

Release jobs also launch the packaged Vulkan renderer and exercise the scope,
overlay and split views with Mesa lavapipe on Linux and Windows. Windows on Arm can also run
the same checks with SwiftShader if translating Mesa instructions fails. These
software drivers are test dependencies. The sanitizer workflow explicitly uses
`-DHELM_FULL_CHART=OFF` for camera-only tests.

CTest uses SDL's dummy driver for the window smoke test and deterministic
mouse, touch and keyboard interactions. The tests exercise layout and camera
state, mode persistence, resizing, idle rendering and demo actions. CTest
also runs the chart API's worker, camera and navigation tests. The runtime reliability
workflow runs independent ASan/UBSan (including leaks), TSan and Valgrind
Memcheck jobs. To instrument a local Linux build, configure a fresh build
directory with `-DFRONTEND_SANITIZER=address-undefined` or
`-DFRONTEND_SANITIZER=thread`, then build and run CTest as above.

### Record the demo video

Run **Actions → Demo video → Run workflow**. Review the
[NOAA ENC User Agreement](https://charts.noaa.gov/ENCs/Agreement.shtml)
and check the acceptance box for that run. The workflow verifies and installs
the latest released amd64 Debian package, then records its Vulkan window.
The demo shows Home, boat setup, NOAA East chart installation, tilt and
rotation in New York Harbor, and Auto route from Haverstraw on the Hudson
to western Long Island Sound.

Every successful recording produces a `demo-video` artifact. Runs on `main`
also replace [demo-video.mp4](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/releases/download/demo-video/demo-video.mp4)
in the `demo-video` prerelease. The latest binary release stays unchanged.

To reproduce it on Debian Trixie with the helm installed, run the following
only if you accept the agreement. Allow about 4 GB of downloads and 12 GB of
temporary space. The recorder uses a fresh profile with GPSD off.

```sh
sudo apt-get install ffmpeg fonts-dejavu-core mesa-vulkan-drivers python3 x11-xserver-utils xauth xdotool xvfb
xvfb-run -a -s '-screen 0 800x480x24 -noreset' python3 tools/demo_video.py --accept-noaa-enc /usr/bin/chartplotter-front-end
```

The recorder cuts out long waits and checks the installed packs and saved
passage before writing `build/demo-video.mp4` (H.264, under one minute and
10 MiB). Chart updates can change the route or block a proposal. This demo
is for evaluation only. Do not use it for navigation.

## Project vision · Draft

**BBN Chartplotter Front End is the full marine chartplotter.** It owns the interface for setting up and operating the boat. [BBN Chartplotter](https://github.com/bareboat-necessities/bbn-chartplotter) provides the chart engine and a lightweight standalone chart viewer.

Our goal is to run the full chartplotter on a small onboard computer with a touchscreen. A skipper should be able to plan a passage at home, follow it at the helm and keep watch at anchor using the same familiar charts, instruments and controls.

## The chart is the workspace

Consider the approach to an unfamiliar harbor. The skipper wants to see the next turn, check the tide, identify a vessel crossing the entrance and compare the charted depth with the depth sounder. All of that should be possible while keeping the approach in view.

The chart should take as much of the screen as the skipper wants. A small helm display might show just the next waypoint, speed and depth. A larger display could keep wind instruments, nearby AIS targets and route details alongside the chart. A dedicated instrument view should also be available. Day, dusk and night settings should carry across the entire display.

## Built around the boat

A vessel profile gives the application context for the passage. Draft and air draft matter when reviewing a shallow channel or a bridge crossing. The active GNSS receiver supplies the antenna location for the close-range boat outline.

The plotter should make it easy to see what a suggested route depends on, where clearance is uncertain and which information is missing. A charted depth, a live sounder reading and a tide prediction should each be clearly identified. If a sensor stops reporting, the skipper should be able to tell at a glance.

## Independent of internet access

Skippers should be able to prepare the boat for a trip while connected, then use installed charts, saved routes and onboard instruments after leaving coverage. The world basemap provides a starting point. Regional charts, 3D relief and tide and current data can be added as needed. A local vessel network should be enough for live instruments and AIS.

## How the projects fit together

Both applications use the chart engine’s public interface. SignalK Mini connects to onboard devices and sends readings to the front end. The front end supplies the engine with the vessel data it needs to draw overlays and calculate routes.

```mermaid
flowchart TD
    OSEA["OSM Chart Tiles"] -->|"OSEA charts"| Packs["BBN Charts Packs"]
    Sources["Other chart sources"] --> Packs
    Packs -->|"Catalog and prepared packs"| Engine["BBN Chart Engine"]
    OSEA -->|"On-demand charts"| Engine
    Devices["Onboard instruments"] --> Server["SignalK Mini"]
    Server -->|"Vessel data"| App["BBN Chartplotter Front End"]
    Viewer["Standalone chart viewer"] -->|"Chart tools and pack management"| Engine
    App -->|"Chart actions and vessel state"| Engine
    Engine -->|"Chart view and query results"| App
    Widgets["UI Widgets Depot"] -->|"Controls and instruments"| App
    Widgets -->|"Shared controls"| Viewer
```

### Responsibilities and boundaries

| Project | Responsibilities |
| --- | --- |
| **BBN Chartplotter Front End** | All boat-related screens and actions, including boat setup, the man overboard (MOB) button and response, the route and waypoint manager, active navigation, tracks, instrument displays and alarms. The front end saves vessel profiles and routes and selects which sensor readings to use. |
| [BBN Chartplotter](https://github.com/bareboat-necessities/bbn-chartplotter) | The **standalone viewer** has a minimal UI for displaying and inspecting charts, panning, zooming, measuring distances and managing chart packs. The **chart engine** handles chart storage, rendering, overlays, geographic queries and route calculations. |
| [UI Widgets Depot](https://github.com/bareboat-necessities/ui-widgets-depot) | Reusable components for both applications, including on-screen keyboards, host, IP address and port fields, icons, buttons, menus, forms, gauges and themes. Widgets display supplied values and report user input. Each application decides how to act on that input. |
| [SignalK Mini](https://github.com/bareboat-necessities/signalk-mini) | Connects to onboard devices, handles marine protocols and publishes vessel data. The front end flags stale or missing readings across its screens. |
| [OSM Chart Tiles](https://github.com/bareboat-necessities/osm-chart-tiles) | Defines the OSEA format and generates nautical charts from OpenStreetMap and supporting datasets for direct use by the engine or inclusion in prepared packs. |
| [BBN Charts Packs](https://github.com/bareboat-necessities/bbn-charts-packs) | Prepares and publishes portable chart packs and their catalog. The skipper can choose coverage in either application. The engine downloads, verifies and installs the selected packs. |

### Where a feature belongs

- **Distance and routes.** The viewer’s distance tool lets the skipper measure between two points on the chart. In the front end’s route manager, the skipper can save points as waypoints, name a route and activate it. UI Widgets Depot supplies the on-screen keyboard for entering the name.
- **Man overboard.** UI Widgets Depot supplies the icon and button. The front end decides where the MOB button appears, records the position when the skipper presses it and manages the alert. The engine draws the marker at the recorded position.

### A route through the harbor

During boat setup, the skipper enters the vessel’s draft and air draft. When the skipper selects a destination in the route manager, the front end sends those values, the current position and the destination to the chart engine. The engine calculates a candidate route and reports gaps in chart coverage and uncertain clearances.

The front end presents the result for review. The skipper decides whether to activate it. Once underway, the front end uses the same Signal K position for the chart’s ownship symbol, the instrument display and progress along the active leg. If the fix goes stale, all three should reflect that loss of information while the chart remains available.

## Where it should run

The primary targets are **Linux and Windows on ARM64 and AMD64**. Raspberry Pi 4 and 5 set the benchmark for how responsive the application should feel on modest hardware. Touch, mouse and keyboard should all be practical ways to operate it.

The longer-term vision includes Android phones and tablets, iPhones and iPads. The controls should feel familiar across devices, with layouts suited to the screen and the task at hand.

Community OSEA charts are for evaluation only and are unsuitable for navigation. A suggested route cannot establish safe passage.

### Local alarms

Tap **Alarms** beside the display mode or press **F8**. Previous and Next step through
open conditions in priority order. History shows the last 128 transitions in the
current session. **Silence all** stops current tones. **Acknowledge** records local
awareness of the displayed event. Neither action clears a mark, changes a watch,
sends a command, nor acknowledges an instrument. Only the source resolves an event.
Escalation and recurrence sound again. Unacknowledged warnings repeat every 12 s.
Use **Test sound** before relying on the speakers. A device or queue failure shows
**Sound failed**. The application cannot detect muted speakers.

Open **Settings → Alarm limits** to edit proximity, CPA, TCPA and corrected
depth. Tap a row, enter the number on the keypad and tap **Done**. The keypad
uses the distance and depth units from Settings. The file always holds nautical
miles and metres, like the launch options. Use **Off**
on the depth keypad to disable shallow warnings. **Back** discards the keypad
entry. **Defaults** stages the factory settings. **Cancel** discards the draft.
**Save** writes `mode.alarms.json` beside the display preferences and applies
the limits on the next monitoring tick. A failed save leaves the running
limits unchanged. A damaged file raises a storage warning and loads defaults.

| Limit | Default | Allowed | Run-only option |
| --- | --- | --- | --- |
| Immediate proximity | 0.1 NM | >0 to 20 NM | `--close-nm` |
| Closest point of approach | 0.5 NM | >0 to 20 NM | `--cpa-nm` |
| Time to CPA | 15 min | >0 to 60 min | `--tcpa-minutes` |
| Shallow depth | Off | Off or >0 to 1,000 m | `--shallow-metres` |

Explicit launch options take precedence for this run. Rows marked **CLI**
show the effective value and keep their saved preferences even on reset.
Use `--shallow-metres=off` to temporarily disable a saved depth alarm.
The [encounter limits](docs/traffic/README.md#local-calculation) apply to
both AIS and radar contacts and never change scanner settings.

Use `--shallow-metres=2.5` to alert at or below 2.5 m on the selected corrected
sounder reading (transducer plus the configured signed offset). The threshold is off
by default. Recovery needs 0.3 m of clearance above the threshold. Missing depth
is reported separately and does not clear a shallow condition. The monitor checks
GNSS, depth, the active leg, MOB and mark storage between bounded input batches,
including while hidden. GNSS loss is immediate and recovery needs two seconds of continuous fixes. In a live session, configured primary and overlay channels have separate read-only
radar notification streams, including on Home, while choosing a source, asleep or
hidden. These never open spokes or issue commands. Replay and simulation are excluded.
A disconnect or deselection leaves scanner alarms open and marks monitoring
unavailable. Reselect the original channel to receive its clears. Only a newer
explicit normal or null notification (UTC within 30 seconds, at most 0.5 s ahead)
clears an alarm. Active alarms with missing or excessively fast timestamps use
the local receipt time. The helm retains up to 512 alarm names per channel,
replacing old clears first. If more alarms are active, a monitoring warning
stays on for the rest of the run. Check scanner clocks and verify conditions at the scanner if
notifications are missing. A connected stream cannot prove the scanner is transmitting
or detect all silent upstream failures.
Alarms and acknowledgements are local to this run. A restored MOB alarms again.
This experimental software is not a substitute for certified marine alarms.

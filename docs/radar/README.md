# Radar in the helm

[Helm plan #5](https://github.com/bareboat-necessities/bbn-chartplotter-front-end/pull/5) ·
[Engine plan #360](https://github.com/bareboat-necessities/bbn-chartplotter/pull/360) ·
[Engine implementation #362](https://github.com/bareboat-necessities/bbn-chartplotter/pull/362) ·
[SDK contract and timings](https://github.com/bareboat-necessities/bbn-chartplotter/blob/f60d790c41d753bea6ec72fa7352e6d7c023c5d8/docs/facade/radar.md)

**Experimental.** The helm looks for GPSD independently of radar. The radar simulator has a fixed test origin. Radar can connect to real equipment when you select a server. Do not use this demo for navigation or emergencies. Transmitting can expose people to RF energy. Verify the scanner, installation and safe operating conditions on the vessel before enabling commands.

## View a scanner

1. Open **Radar** on Home or press **4**. The first run uses the built-in simulation. **SIM** also identifies a Mayara emulator. **REPLAY** identifies a channel advertised as replay. **TX** reflects reported power.
2. Tap **Source**. **Local** queries Mayara at `http://localhost:6502`. **Browse** uses Avahi for IPv4 `_mayara-http._tcp` services when compiled in. To enter a server manually, type a service root such as `https://boat.example/bridge`, tap **Find**, then choose the radar and range channel. Use **Sim** to return to the local demo.
3. **Radar** shows the standalone plan position indicator. **Overlay** uses the full chart renderer. Press **R** or tap the north arrow to centre on the latest registered antenna for the channel on the chart. In **Split**, this may differ from the scope channel. Without a current registration the camera stays in place and the status line explains why. A live session cannot reset to simulation or replay. After recovery press **R** again. Pan and zoom operate on the chart. **Scan** is the physical range of the spoke samples. **Set** is the provider's range setting. They can differ.
4. **Split** places the chart beside the scope. Open **Controls** and cycle **Overlay** to compare against a second channel on that server, reuse the scope channel, or leave the chart clear. A shared channel uses one spoke socket. In portrait, switch between tabs. The compact controls keep a live scope visible while you adjust markers, select a target or confirm an action.
5. **EBL / VRM** sets the electronic bearing line and variable range marker. **R** after a bearing means relative to the bow, **T** means true. Select head-up, north-up or course-up. Course-up falls back to north-up without fresh course. Missing true heading can leave a relative head-up view. Opacity, rings, orientation and the palette affect only local presentation.

The selection, overlay channel, opacity, orientation and rings are saved alongside the helm mode in `mode.radar`. No authority to command a scanner is saved. Opening the server picker, hiding the last view, minimising or leaving Radar closes spoke subscriptions. Mayara can use listener counts for automatic standby. The live helm keeps separate read-only [scanner alarm subscriptions](../../README.md#local-alarms) for the selected and overlay channels. Read-only target subscriptions keep local predictions running independently of the display. These subscriptions never open spokes, acquire targets or command transmission. See [traffic monitoring](../traffic/README.md) for registration requirements.

## Commands and alerts

**Tune** shows the selected scanner's advertised controls. Use the top stepper to select a control. Range, gain, rain, sea and Doppler shortcuts use confirmed values. Unsupported and read-only fields cannot be written. To make a change, choose **Enable commands**, select a new value, review the channel and proposed action, then explicitly **Confirm**. Standby and transmit are separate actions. The sector editor uses degrees and metres. The protocol uses radians. Settings with incompatible value units stay read-only.

Pending commands are checked against HTTP and application status and subsequent state. A timeout triggers a readback or reconnection. The client never retries a write. A failed or unconfirmed action needs operator verification. Locking controls cancels a queued command. A command already sent still needs verification. Reconnection returns to read-only. An advertised replay channel cannot be unlocked.

**Targets** lists provider tracks and their state. Use the target button to cycle through them. Open **Traffic · AIS + radar** for the shared list. Provider CPA and TCPA arrive in metres and seconds. [Traffic details](../traffic/README.md) show them in nautical miles and minutes, separate from local estimates. Use a true EBL / VRM to acquire a track when tracking is available. If the navigation inputs fail, the helm blocks new acquisitions and activation of guard zones and Doppler auto-tracking. You can still cancel an existing track and switch these features off. A provider without tracking can still supply echoes, scanner controls and notifications. **Ack locally** affects the helm indicator only. Provider notifications remain authoritative. A withdrawal removes the track or alert.

## Native captures

Mayara 3.20.0 supplied sparse emulated returns at 42.3344° N, 70.995° W. The emulator used land and buoy geometry from NOAA ENC US5BOSCD. The chart engine read the same local cell offline with its built-in symbols. These 800 × 480 captures come from the Vulkan composition, including the native UI. The emulator reported a 0.50 NM setting with samples out to 0.75 NM.

![Simulated radar over Boston Harbor ENC](radar-overlay.png)

![Standalone radar with confirmed emulator settings](radar-ppi.png)

![Side-by-side chart and PPI with shared controls](radar-split.png)

[Dusk](radar-dusk.png) · [Night](radar-night.png) · [360 × 640 portrait](radar-portrait.png) · [Server selection](radar-source.png)

[Compact controls](radar-controls.png) · [Target selection](radar-targets.png) · [Simulated MOB marker after closing the panel](chart-mob.png)

## Build

The [default build](../../README.md#build) and release binaries use Vulkan and support the PPI, overlay and split views. The optional test build with `-DHELM_FULL_CHART=OFF` uses the lightweight camera and PPI only. Both builds use chart_api contract v1 from engine commit `f60d790c41d753bea6ec72fa7352e6d7c023c5d8`, verified with SHA-256 in CMake. The full build requires the [engine build dependencies](https://github.com/bareboat-necessities/bbn-chartplotter/blob/f60d790c41d753bea6ec72fa7352e6d7c023c5d8/docs/facade/getting-started.md) and a Vulkan device.

```sh
cmake -S . -B full -G Ninja -DHELM_FULL_CHART=ON -DHELM_RADAR_NETWORK=ON
cmake --build full --parallel 4
ctest --test-dir full --output-on-failure
BBN_CHART_FILE=/path/to/US5BOSCD.000 ./full/chartplotter-front-end
```

To use a matching installed SDK, add `-DHELM_INSTALLED_SDK=ON -Dchart_api_DIR=/path/to/lib/cmake/chart_api`. Install both Development and ChartAssets. Chart loading remains offline. A graticule alone indicates no local chart coverage at that view.

The transport needs libcurl 7.86 or newer built with WebSocket support. CMake enables radar networking by default. Use `-DHELM_RADAR_NETWORK=OFF` for radar simulation only. GPSD also uses libcurl. Avahi is optional. For an authenticated provider set `BBN_RADAR_ROOT` to the exact HTTPS service root without a trailing slash and supply the bearer token via `BBN_RADAR_TOKEN`. Credentials in URLs are rejected. TLS verification stays enabled.

## Data policy

- Discover [Radar API 3.x](https://github.com/SignalK/signalk-server/blob/master/docs/develop/rest-api/radar_api.md) channels, using 3.4.0 as reference. Subscribe before taking snapshots. Apply buffered updates after snapshots. Recheck capabilities and the radar list every five seconds while continuing to receive spokes. Reconnect with backoff from 250 ms to 8 s. The client never installs or starts Mayara.
- Decode on a worker with a 2 MiB frame limit, 512 rows per message, at most 8,192 slots, 4,096 bytes per row and an 8 MiB maximum grid per source. The queue holds up to a revolution plus 512 rows. WebSocket compression is not negotiated. Each ordered WebSocket supplies capture order within a session. Drop regressing timestamps. A replay timestamp moving backwards by at least one second resets the generation. A new scale, reconnect or changed capabilities clears old rows. A future-dated live spoke or navigation update outside the 500 ms clock tolerance cannot block the next correctly timed batch.
- Preserve per-spoke antenna position and true bearing independently. Zero is north, a quarter-turn is east. Fill missing fields only with UTC-aligned Signal K data from the configured endpoint. Deriving the antenna requires known forward and starboard offsets in metres, true heading and a GPS position. Course is never used as heading. Navigation must be under two seconds old and within 500 ms of the observation. Echoes expire after four seconds. Explicit heading or position withdrawal invalidates dependent chart returns on the next display update, even if the input recovers before that update. A provider reporting `navigation.gnss.fixValid=false` can leave coordinates in place. The helm discards those coordinates and course, blocks new tracking actions and requires a valid fix and fresh returns for GPS-derived registration. Changing the GPS offset also invalidates derived origins. Only fresh observations can restore them. Relative returns can outlive registration. Age is measured from receipt in the status strip.
- The helm renders raw PPI returns. The SDK renders geographic returns and managed symbols. No scanner driver or vendor multicast runs in the helm.

## Reproduce the checks

The headless registration test covers navigation withdrawal, recovery and expiry with a deterministic clock. With Python and `websockets` 14 or newer, CTest also registers loopback lifecycle, reconnect, range, seek, command and failure tests. They bind ephemeral loopback ports. A mock verifies uninterrupted reception during delayed metadata reads, gain changes, revoking queued commands, target acquisition and cancellation, refusals, and readback without retry after a dropped reply. No physical scanner is required.

The [SignalK Mini fixture](../../tests/fixtures/signalk-mini.jsonl) contains three WebSocket messages captured from [revision 42ec3ff](https://github.com/bareboat-necessities/signalk-mini/tree/42ec3ffcfc362bce72f97bf9684c245f80a36694) on loopback. The inputs were synthetic NMEA 0183 sentences for 90° true heading (HDT), a valid fix and 84.4° course (RMC), and loss of fix (GSA). The registration test replays these messages through the helm and checks that a delayed fix cannot restore the chart echoes. The server emitted timestamps at whole seconds. If an observation falls outside the 500 ms alignment window the helm keeps relative returns and skips deriving a position. The selected Radar API server must expose any navigation used by the helm on its Signal K stream. SignalK Mini alone does not implement the Radar API.

For an isolated verification, start Mayara's built-in emulator only. Use a separate directory for captures. The optional land and mark files below can be exported from the local cell with `ogr2ogr -f GeoJSON land.geojson US5BOSCD.000 LNDARE` and the same command with `marks.geojson` and `BOYLAT`.

```sh
mayara-server --brand emulator --emulator --parent $$ --no-mdns --no-telemetry \
  --stationary --static-position 42.3344 -70.995 38 --port 16502 \
  --navigation-address tcp:127.0.0.1:16503 --emulator-sparse-spokes \
  --emulator-land land.geojson --emulator-marks marks.geojson --transmit &
emulator=$!
./full/radar-connection http://127.0.0.1:16502 emulator
mkdir -p captures
BBN_CHART_FILE=/path/to/US5BOSCD.000 ./full/radar-layout captures --emulator
kill "$emulator"
```

Allow the simulator to start before connecting. Add `--targets none` to the Mayara command to test with tracking disabled. Mayara 3.20.0 returns HTTP 400 from the targets snapshot in that case. The client also supports the Radar API's HTTP 501 response for unavailable tracking. On a cold chart cache, repeat the capture after preparation completes. Without `--emulator`, `radar-layout captures` uses the built-in simulation.

On Debian 13 amd64 the camera build passed 21 checks and the installed SDK build passed 18 checks. Mayara's ordinary feed delivered 4,480 registered spokes and 4,766,034 binary payload bytes over approximately 5.5 seconds. Sparse mode delivered 1,120 registered spokes and 1,191,548 bytes. A repeated sparse run with tracking disabled registered all 1,120 spokes. All three runs had zero observed drops and decode rejections. Equipment writes were exercised only with the mock.

Remaining checks include live vessel navigation, physical scanners, mDNS on a vessel LAN, authenticated TLS deployments, compressed transport, hardware-accelerated overlays on Windows and Debian arm64, physical high DPI, and sustained Pi 4/5 performance including display latency. Rectangular exclusion zones and vendor-specific buttons have no editor. The helm uses provider track identities and does not fuse AIS tracks or send provider acknowledgements.

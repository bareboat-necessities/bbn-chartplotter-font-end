# VesselDataService

The helm embeds SignalK Mini 0.4.0 at `319c5f52ac01ffc09ffe4ef6f827c6cac1f9bf7a`
and ArduinoJson 7.4.3. CMake checks both archive hashes. Their MIT notices
are installed with the helm. No Signal K server or publisher is started.
Local instruments work offline. All additional receivers start disabled.

## Try it

Run the helm normally to prefer 127.0.0.1:2947 and fall back to a single
DNS-SD service. Set `BBN_GPSD=192.168.1.2:2947` to skip discovery and
`BBN_GPSD_DEVICE=/dev/ttyACM0` to request just that device on the daemon.
Use a trusted network. WATCH requests JSON reports only. If several servers
or devices are observed the helm shows an ambiguity until the next
unambiguous connection or a restart with a pin. Use `BBN_GPSD=off` to
disable GPSD, or `--demo` to use simulated readings without GPSD.
Radar has separate permissions and data alignment.

## Embed

Link the C++20 target `VesselDataService` and include
`"vessel_data/api/service.hpp"`. One instance belongs to each helm.

```cpp
using namespace helm::vessel;
Service service;
service.start({.endpoint = "127.0.0.1:2947"});
auto chart = service.subscribe();
// On a consumer tick
chart.poll([](const Update& u) {
    auto knots = u.snapshot->value(Q::SpeedOverGroundKn); // optional<double>
    const auto& p = u.snapshot->data[Q::Position];
    if (p.valid) {
        auto lat = p.value, lon = p.longitude_deg;
        auto age = p.age_us(u.snapshot->data.now_us);
        auto receiver = p.receiver();
    }
});
service.stop();
```

- Serialize start, cancel, stop, snapshot and subscribe on the application
  thread. Start waits only for initial state. The optional wake function runs
  on the owner thread and must be short, nonthrowing and safe until stop joins.
  Use it to signal the main loop. Do UI work only in the consumer. An injected
  clock must return monotonic and UTC time together and must not throw.
- Each subscription is single-reader. Poll or take the latest shared immutable
  snapshot. Poll invokes the callback synchronously outside locks. Destroying
  the subscription inside the callback is safe. Stop joins and detaches readers.
  Restart creates fresh state. A retained snapshot is historical.
- Frames coalesce. Each reader starts at cursor zero and receives up to 256
  retained Mini events in sequence. Check `Update::missed` for earlier losses
  and refresh from the snapshot. Source and publisher overflow counters are
  in `data`. No unbounded per-reader queues.
- Quantities carry units in their names. Check validity before reading a
  number. Quality and horizontal accuracy come from the selected receiver.
  UTC is microseconds since Unix epoch or negative when unknown. Source ID
  and peer identify the receiver within a session. Independent motion is
  flagged separately. Age is monotonic at capture. Add elapsed time since
  `captured` when displaying a retained live frame. A fix expires at five
  seconds including its age at receipt. Partial reports cannot extend it.
  The chart adapter rechecks age on delivery. Historical coordinates must
  never drive live guidance.

## Test without a display

Install CMake 3.25+, Git, a C++20 compiler, libcurl development files (7.86+),
Python 3 for loopback tests and optionally Avahi development files on Linux.
Windows uses DNS-SD. For offline configuration provide local copies with
`-DFETCHCONTENT_SOURCE_DIR_SIGNALK_MINI=/path/to/signalk-mini` and
`-DFETCHCONTENT_SOURCE_DIR_ARDUINOJSON=/path/to/ArduinoJson`. Use the
revisions above. The build applies the receiver preference patch to a
private build copy and leaves the supplied sources untouched.

```sh
cmake -S src/vessel_data -B build-vessel -DCMAKE_BUILD_TYPE=Release
cmake --build build-vessel --config Release
ctest --test-dir build-vessel -C Release --output-on-failure --no-tests=error
```

The normal application build adds the TPV and chart-engine integration suites.
Use `ctest --test-dir build -R 'gpsd|vessel' --output-on-failure`.
The tests run offline with loopback sockets. The release workflows retain
the full Vulkan application, packages and installation smoke tests.

## Additional receivers in the embedded library

Build with libevent development headers. The optional remote client requires
libcurl 8.14+ with AsynchDNS and WebSocket support. The offline inputs
remain usable if the loaded libcurl cannot stream Signal K.

Choose **Settings → Connections → Add device** to enable a serial,
TCP or UDP receiver. For Signal K choose **Signal K server**, enter a
discovery URL such as `http://192.168.1.20:3000/signalk`, enable it and
save. A remote source can run alongside local receivers. To stay offline
leave Signal K disabled. To run remote-only, disable all local inputs
including GPSD. The same choices are available in the C++ interface.

```cpp
Options options;
options.endpoint = "off";  // only disables GPSD
options.inputs = {
    {11, Protocol::nmea0183, Transport::tcp, "127.0.0.1", 10110, 100},
    {12, Protocol::nmea0183, Transport::udp, "0.0.0.0", 10111, 50},
    {13, Protocol::ubx, Transport::serial, "/dev/ttyACM0", 9600},
    {14, Protocol::seatalk, Transport::serial, "/dev/ttyUSB0", 4800}
};
options.recovery = std::chrono::milliseconds(1500);
options.signalk = "https://boat.example/signalk";  // omit for local-only operation
service.start(options);
```

Use COM names such as COM7 on Windows. Serial input requires permission to
open the port. SeaTalk requires a suitable interface. Supply up to 16 local
inputs with distinct IDs 11–199. The trailing fields are priority
(higher wins), independent motion override and signed depth correction in cm. UDP uses the sender address
and port as a peer identity. Use 0.0.0.0 to receive IPv4 broadcasts. The TCP
connector is a client. NMEA lines including AIS require checksums. The
registry has no transmit interface. Remote IDs start at 200. The client takes
a discovery URL without embedded credentials or query parameters. Omit local
inputs and disable GPSD for remote-only use. `Snapshot::connections` provides
connection status, local accepted messages, errors and last read times.

### Upstream compatibility check

```sh
cmake --build build-vessel --target mini-compatibility
build-vessel/mini-compatibility
```

CTest runs this regression on every supported platform. It checks invalid
VTG, same-tick invalid depth offsets and delayed Signal K scalar updates.
The loopback test checks the REST snapshot, exactly one subscription per
connection, reconnect and the absence of echoed messages.

## Touch setup

Open **Settings → Preferred sources**. Choose an instrument to see its measurements,
the receivers supplying them and their ages. When several receivers supply
the same instrument, the overview shows **Multiple sources**. **Connections**
lists the physical and network inputs. Demo and replay data stay separate
from live equipment.

| Device | Readings and controls |
| --- | --- |
| GNSS | Position, antenna position per receiver, speed over ground and course over ground. A preferred receiver must supply a valid fix. |
| Depth sounder | Depth and the reference for the selected local transducer. |
| Speed transducer | Speed through water, independent of GNSS ground speed. |
| Wind transducer | Apparent and true wind speed, angle and direction where available. |
| Heading / AHRS / INS | Magnetic heading, true heading, rate of turn, roll and pitch. |
| AIS receiver | Combined traffic and input diagnostics. All enabled AIS feeds contribute. |
| Autopilot | Opens [Signal K pilot controls](../README.md#other-controls) in live sessions. Demo adjustments stay local. |

**GNSS → Antenna position** lists saved receivers independently of the source
preference. Serial, TCP and pinned GPSD inputs with a known host and device
can be set up offline. A discovered GPSD device, UDP sender or Signal K feed
needs a live fix for initial identification. Each
saved entry in the optional `antennas` array in the connections profile
uses the connection ID and, on shared links, the GPSD endpoint and device,
UDP peer or Signal K source label. Feed numbers may change between sessions.
A new identity starts without offsets. Removing a connection clears its entries.

`forwardMeters` and `starboardMeters` are a pair measured from midships and
the centerline. `elevationMeters` is independent and positive above the
waterline. Zero is a known measurement. Missing values are unknown. The
helm updates chart vessel geometry on live position changes and clears
receiver offsets on fix loss. Demo and replay never use live antenna settings.

**View details** shows bytes, accepted messages, mean rate, errors and
recent events for that input where available. Signal K exposes errors
but no byte or message totals. The helm keeps at most 256 events. A silent
AIS channel can be normal. Check power, the sender and its destination
port. If bytes arrive without accepted messages, check format and baud.
AIS target counts are fleet totals across the chart.

In **Add device**, choose **USB or serial cable** for a serial input.
Choose **Boat network** for a TCP client or IPv4 UDP listener. Pick the format
and check the endpoint. TCP and manual GPSD accept a host name such as
`deck.local`, an IPv4 address or bracketed IPv6 such as `[::1]`. Enter
the port separately. For UDP, enter a local IPv4 address or leave
`0.0.0.0` to listen on all IPv4 interfaces. The name field starts with a
suggestion based on the instrument, port or host.
Change it once to keep your own label while editing other fields.

The connection form uses UI Widgets Depot’s `HostInput`, `IPv4Input` and
`PortInput`. The Signal K URL field uses `HostInput::valid_server` for
the authority. The front end handles URL policy, discovery and the GPSD
`off` sentinel. The standalone service builds without any UI library.

On Linux, **Available ports** lists stable `/dev/serial/by-id/` links first.
The picker follows the links to remove duplicates and skip broken links.
It saves the link itself so an adapter can reconnect on a different tty.
A manually entered tty is matched to its by-id link when available. Ports
without a persistent ID remain selectable. Windows lists COM ports.

New serial inputs default to **Baud rate → Auto**. Auto tries 4,800 first
for NMEA 0183 and SeaTalk, 38,400 for AIS and 9,600 for UBX. The worker
tries each supported rate for 1.8 seconds and locks on an accepted message
of the selected format. Live inputs keep searching until a match and
start again after disconnect. **Connections** shows the current rate and
scan status. For a device that rarely transmits, select its fixed rate.
Serial `portOrBaud` is 0 for Auto. TCP and UDP require a nonzero port.

**GPS service** and **Signal K server** reuse their saved configuration.
Environment pins take precedence. Unsupported Signal K builds show **Setup only**.

**Test input** runs one Auto scan (up to about 20 seconds) in an isolated
decoder and reports the detected baud rate. Fixed rates and network inputs
use a five-second byte check. Neither test passes data to navigation.
Bytes alone do not establish a valid fix. Demo, discovery
and server forms offer validation only. **Save for later** disables the
input. **Save & connect** enables it. Review interruptions before applying.
Cancel discards the draft. Use **Connections → Menu** to disable or remove
a receiver. Confirm removal by name.

The test skips ports already used by the helm and known GPSD devices.
It requires a free UDP bind, an exclusive Windows COM handle or a Linux
serial lock. Linux file locks are advisory. If an unrelated application
uses a serial device without locking it, stop that application before
testing. A cancelled serial test releases the lock and restores the prior
terminal settings on Linux.

Choose a device type, select a receiver and tap **Review preference**.
**In use now** identifies a live source. The radio mark shows the proposed
preference. Choosing **Automatic** restores the ordinary receiver priorities
for this device. A GNSS change leaves depth, wind, heading and water speed
alone even when all readings arrive over one cable. Removing or replacing a
local input clears its preferences. Disabling it allows fallback.

Mini checks eligibility on a copy of the live state. Its fix, wind pairing,
depth offset, expiry and recovery rules still apply. A failed source drops
out immediately and must meet the shared recovery delay before taking over
again. **Connections → Menu → Advanced** lets a local input supply ground
motion independently of the selected fix. The build uses Git to patch the
pinned Mini archive with the preference ranking used for both preview and
live selection.

### Heading and magnetic variation

The helm adds east-positive magnetic declination to the selected magnetic
heading and wraps the result to 0–360°. **True heading (derived)** requires
a fresh compass and GNSS fix. It uses the fix date, or the session or
recorded UTC when the fix has no date. Course over ground never supplies
heading. When derivation is unavailable a receiver's direct true heading
can still be shown as **True heading**. An explicitly preferred true-only
gyro takes precedence over a backup magnetic sensor. `Snapshot::heading()` returns the
resolved result and its origin. Raw measurements remain available for
diagnostics and recording.

The offline [NOAA/BGS WMM2025 coefficients](https://www.ncei.noaa.gov/products/world-magnetic-model/wmm-coefficients)
are evaluated at zero WGS84 ellipsoidal height for 2025 through 2029. The
helm suppresses derivation in the [weak-field caution and blackout zones](https://www.ncei.noaa.gov/products/world-magnetic-model/accuracy-limitations-error-model)
below 6,000 nT. Regression tests use the published [WMM2025 test values](https://www.ncei.noaa.gov/sites/g/files/anmtlf171/files/2025-02/WMM2025testvalues.pdf).

### Depth reference

For live, raw depth from a local receiver, open **Depth reference**.
**Transducer** clears the correction. **Below keel** subtracts the distance
from the transducer to the keel. **Below surface** adds the distance from
the transducer to the surface. Enter metres with up to two decimal places.
A raw 5.0 m with the sensor 0.8 m above the keel gives 4.2 m. The helm
uses the raw measurement once, even if a corrected value is also on the
wire. The preview pauses on expiry or a different receiver. New offsets
are saved in centimetres with the UDP sender identity when applicable.
To replace a sender, choose **Transducer** and confirm clearing the old
correction before calibrating the new sender. Use separate inputs to keep
two different corrections.

### Saved connections

**Set up older profiles again.** Only version 2 is accepted. Its
`preferredSources` object maps `gnss`, `depth`, `speed`, `wind` and
`heading` to connection IDs. Zero selects automatic priority. There is
no migration. The first manual save replaces any rejected file.

IDs 11–199 identify local receivers. Signal K uses 200. GPSD uses ID 10. Environment pins
take precedence over the saved endpoint and device. The version 2 JSON file
is stored beside the display preferences as `mode.connections.json`. The
helm checks addresses, IDs, ports, baud rates and file size, and renames a
completed temporary file into place. No credentials are accepted. An invalid
file is left untouched until a manual Save. Signal K requires
explicit activation even if a URL was previously stored.

Native SDL captures from the touch regression:

![Boat data with local instrument fixtures](connections/boat-live.png)
![GNSS selection](connections/boat-prefer.png)
![Heading and attitude](connections/boat-heading.png)
![Depth reference](connections/boat-depth.png)
![Connection choices](connections/add-Day.png)
![Serial setup](connections/serial-Dusk.png)
![Network setup](connections/network-Night.png)
![Boat data at 360×640 in Night mode](connections/boat-data-night.png)

## Measurement history

Each subscription can query a selected measurement at a UTC time with
`reader.sample(Q::HeadingTrueDeg, when, std::chrono::seconds(1))`. The last
argument bounds the distance between adjacent samples. Unknown UTC uses
the wall time corresponding to monotonic receipt. Queries outside recorded
coverage return no value. Receiver changes, loss, missed events and time
resets break continuity. Bearings cross north by the short arc and longitude
wraps across the antimeridian. Codes and counts require exact observations.

The history limits each series to 4,096 points. Heading and attitude retain
two minutes, position and ground motion ten minutes, and other quantities
thirty minutes. Radar retains a separate two-second series for its existing
time-stamped Signal K feed. A delayed sweep uses an interpolated position
and heading when available. Supplied scanner bearings remain authoritative.
Chart + Gauges and Chart + Data read the same apparent wind speed, and
the numeric depth is in metres. It uses the selected transducer calibration
and labels the reference as below keel or surface when configured. Missing readings
display as unavailable.

## AIS traffic

In **Settings → Connections → Add device**, select **AIS only**, choose
Serial (typically 38400 baud), TCP client or UDP, set the endpoint,
enable and save. This input passes only !AIVDM and !AIVDO to Mini.
It cannot select a GPS or supply depth on a multiplexed stream. No sentences are sent.

Tap a target on the chart to inspect its identity, origin, speed (knots)
and course (true degrees). A diamond indicates no direction report.
Targets turn grey after three minutes of silence and expire after ten
minutes. Ownship is omitted once Mini identifies its MMSI. No collision
alarm or equipment command is generated by these symbols.

A subscription returns immutable changes in `update.traffic.changes`.
Index by MMSI, replacing each record or erasing it for a null target.
Clear the index first on `reset`, including after a reader falls behind
the 4,096-change log. The table holds up to 4,096 vessels. Targets include
separate static and dynamic receipt times in monotonic microseconds,
remote position provenance and up to 64 trail positions.

## Voyage recording and replay

Start the helm with `--record voyage.jsonl` and a **new** path on local
storage. The service opens it exclusively. REC indicates recording and
REC ERR indicates that writing could not start or continue. A connection
reload starts another file, appending .2, .3 and so on to the name.
Locations and equipment names are sensitive. Keep recordings private.
Recording is off by default. To start or stop it at sea, tap the status strip
and use **Recording**. The sensors stay connected. These files are named
`voyages/voyage-YYYYMMDD-HHMMSS.jsonl` beside the display preferences.

Use `--replay voyage.jsonl` to review a voyage with all vessel inputs,
radar, autopilot and persistent emergency marks isolated. The REPLAY
indicator stays visible. Settings → Voyage recording → Replay provides Pause / Resume,
Speed (¼× through 16×) and 30-second skips. To go back after the end,
skip backwards. Replaying a simulation recorded with `--demo --record`
shows its single static frame. Replay cannot be combined with recording or
demo mode. Exit and restart without the option for live navigation.

![Native replay controls](connections/replay.png)

Library callers set `Options::record` or use `Mode::replay` with
`Options::replay`, then read the usual subscriptions. Use `pause(bool)`,
`speed(double)`, `seek(microseconds)` from the start and `playback()`.
The owner reads one frame ahead. Seek scans from the beginning and
rebuilds traffic, discarding previous history and pending events. No
data is sent to instruments. A malformed file yields an unavailable
snapshot and the playback error flag.

Version 1 uses UTF-8 JSON Lines, one selected snapshot per change, up to
64 MiB per file and 8 MiB per complete line. A lower `limitBytes` is
supported. Recording stops at the cap. The writer flushes each line
on the service thread and never writes from the render loop. A write
failure stops recording and attempts to truncate the file to the last
flushed line. Replay ignores an unterminated final line after a crash.
Complete malformed lines still cause a playback error. Use local
storage because a slow filesystem can delay input polling. Raw transport
bytes, credentials and connection profiles are excluded.

* `v` is 1. `offset` is elapsed microseconds from the first frame,
  `utc` is Unix microseconds and `tick` is the original monotonic clock
  in microseconds. `status`, `endpoint` and `device` describe the fix.
* `selected` tuples contain Mini quantity index, value, longitude, receipt
  tick, measurement UTC (−1 if unknown), revision, source, independence
  and peer. Missing quantities are invalid. Units and enum order follow
  the pinned Mini navigation header.
* `events` tuples contain sequence, tick, kind, source, quantity, MMSI
  and peer. Replay re-numbers events within each seek interval.
* `reset` clears traffic before applying `ais`. Each entry contains MMSI
  only for a deletion, otherwise MMSI, name, remote and stale flags,
  dynamic and static ticks, optional speed, course and heading, and
  optionally a latitude, longitude and tick tuple. New writers append a
  details array after the tuple (null for missing position). It records
  category, call sign, destination, safety text, IMO, ship type, navigation
  status, aid type, accuracy and RAIM flags, turn, length, beam, individual
  motion, status, turn, safety and last-seen ticks, position, name and safety
  sources, safety recipient and remote ownership mask and sources. The final
  two optional fields preserve the latest locating-device activation state
  and observation tick separately from general safety text. Missing
  values stay unknown when reading earlier recordings.

## Measuring the helm

On Linux, configure a Release camera-only build and build the optional
`vessel-bench` target. Run `python3 tests/vessel_data/bench.py build/vessel-bench`.
It launches SDL with the dummy driver, 800×480 Chart + Data and an
unavailable GPSD endpoint. For a baseline, build the same bench.cpp against
the earlier helm without the MEASURE_SNAPSHOT definition. Pass both binary
paths to the script. The driver polls 300 times at a 16 ms interval. The
second scenario alternates pan gestures every sixth poll and sends 45
bursts of 128 AIS reports across 4,096 MMSIs on loopback UDP.

A single run on a shared Trixie amd64 host produced the following values.
CPU is process time divided by wall time, relative to one core. Memory is
peak RSS. Render times cover event handling through SDL presentation for
frames actually drawn. The baseline lacks an AIS receiver, so it handles
only the pan gestures and GPSD retry. These results describe the software
test harness. They cannot predict Pi or Vulkan performance.

| Scenario | CPU | Peak KiB | Frames | Median ms | P95 ms |
|---|---:|---:|---:|---:|---:|
| d51ff8a, idle | 3.7% | 15,568 | 2 | — | — |
| Integrated, idle | 4.2% | 16,356 | 1 | — | — |
| d51ff8a, pan and UDP sender | 38.8% | 15,692 | 51 | 27.6 | 145.7 |
| Integrated, pan and AIS | 74.0% | 23,352 | 88 | 31.4 | 94.5 |

For the 45 changed frames in the AIS run, median capture-to-presentation
latency was 42.2 ms, P95 132.7 ms. The original helm had no corresponding
snapshot API. The software renderer draws a synthetic chart. Managed
overlays are exercised through the engine facade, with separate Vulkan
checks in the release workflow. Compare repeated runs on target hardware
before using these observations as a performance budget.

# VesselDataService

The helm embeds SignalK Mini at `62f2a496c7d2269b04dc39d4a219c599ceb291e2`
and ArduinoJson 7.4.3. CMake checks both archive hashes. Their MIT notices
are installed with the helm. No Signal K server or publisher is started.
This first integration supports live GPSD and a fixed demonstration. Other
live protocols affected by [Mini #91](https://github.com/bareboat-necessities/signalk-mini/issues/91)
are not enabled.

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

Install CMake 3.25+, a C++20 compiler, libcurl development files (7.86+),
Python 3 for loopback tests and optionally Avahi development files on Linux.
Windows uses DNS-SD. For offline configuration provide local copies with
`-DFETCHCONTENT_SOURCE_DIR_SIGNALK_MINI=/path/to/signalk-mini` and
`-DFETCHCONTENT_SOURCE_DIR_ARDUINOJSON=/path/to/ArduinoJson`.

```sh
cmake -S src/vessel_data -B build-vessel -DCMAKE_BUILD_TYPE=Release
cmake --build build-vessel --config Release
ctest --test-dir build-vessel -C Release --output-on-failure --no-tests=error
```

The normal application build adds the TPV and chart-engine integration suites.
Use `ctest --test-dir build -R 'gpsd|vessel' --output-on-failure`.
The tests run offline with loopback sockets. The release workflows retain
the full Vulkan application, packages and installation smoke tests.

# Radar in the BBN helm

**Planning draft.** The front end will speak the [Signal K Radar API](https://github.com/SignalK/signalk-server/blob/master/docs/develop/rest-api/radar_api.md), using [Mayara](https://github.com/MarineYachtRadar/mayara-server) as the reference provider. The paired [chart engine plan](https://github.com/bareboat-necessities/bbn-chartplotter/blob/docs/radar-overlay-plan/docs/radar/README.md) specifies geographic rendering. This proposal adds no live connections or equipment controls.

A skipper should be able to select a scanner, compare a chart overlay with a relative radar picture and immediately see when heading, position or echoes stop updating. Ordinary chart and instrument views must remain available without a radar server or internet access.

## Responsibilities and prerequisites

| Component | Responsibility |
| --- | --- |
| Mayara or another compatible provider | Discover scanner hardware, translate manufacturer protocols, expose capabilities, stream echoes, process controls, trails and tracking. |
| SignalK Mini | Supply the vessel's selected navigation data. Verify real heading, position, course and speed paths with the provider before relying on them. Avoid looping returned navigation back into its source. |
| BBN front end | Own connections, decoding, time and source policy, normalized batches, helm layouts, standalone plan position indicator (PPI), control intent, target state, warnings and alarms. |
| Chart engine | Provide the public C++20 service and render georeferenced returns in Vulkan. Use its managed overlays for host-supplied target and guard-zone geometry. |
| UI Widgets Depot | Supply reusable native controls, icons, keyboard and themes. Keep network and vessel decisions in this application. |

At planning time [CMake](../../CMakeLists.txt) pins the engine in `CHART_API_CAMERA_ONLY` mode. Preserve the lightweight smoke build and any intervening native helm work. Enable live chart overlay only in a full engine build with the public rendering adapters and a verified SDK revision. Use the project's pinned dependency and checksum approach. Never include private engine headers. A camera placeholder must not masquerade as a chart with live radar. Test the adapter and PPI independently while that integration is pending.

## Operator workflow

1. **Connect.** From Radar settings, select a discovered server or enter its address. Display server, scanner, range channel and connection state. Support a local Mayara instance and an onboard LAN server. Save selection and presentation preferences. Reconnection never implies a command to change scanner state.
2. **View.** Offer chart overlay, full PPI and a chart/PPI split. Allow independent source choice and opacity. Show current range, orientation, units, data age and heading source. Keep the chart usable with the overlay off. Support dual ranges without silently changing the scanner's range on chart zoom.
3. **Compare.** Provide PPI range rings, electronic bearing line and variable range marker. Distinguish true and relative bearings. Support head-up with fresh relative data, north-up with true registration, and course-up when course is also valid. Clearly mark replay and simulation in every view.
4. **Operate.** Keep scanner controls separate from local palette, opacity and display filters. Use large native touch controls, keyboard and mouse. Keep alarms and MOB accessible. Check day, dusk and night at 800 × 480 and 360 × 640. On narrow screens allow fast switching between views when a split would obscure readings.
5. **Degrade visibly.** Distinguish disconnected, searching, standby, warming, transmitting, stale, missing navigation and incompatible API. Display confirmed provider state. Never present a blank or frozen radar screen as clear water. Preserve the chart on every failure.

## Radar display mockups

These day-mode concepts use simulated data and follow the [BBN helm layout](https://github.com/bareboat-necessities/bbn-chartplotter-font-end/pull/4). They illustrate the controls and screen layout. Use the shared fixtures to check chart registration and range accuracy.

### Radar overlay

![Radar echoes over a day chart with opacity, range, gain, sea clutter and range rings](radar-overlay.png)

Adjust **Opacity** and **Range rings** locally to compare the echoes with charted features. The range stepper changes scanner range independently of chart zoom.

### Standalone radar

![North-up radar scope with range, gain, sea and rain clutter sliders and Doppler](radar-ppi.png)

The PPI fills the working area beside the tuning panel. **Gain**, **Sea** and **Rain** show confirmed settings. Show **Doppler** only for a capable scanner and reflect the modes it actually supports.

### Chart and radar split

![Chart and radar side by side with one shared strip for range, gain, sea clutter and more controls](chart-radar-split.png)

Compare an unobstructed chart with the radar scope. The lower strip keeps range, gain and sea clutter accessible. **Controls** opens the full tuning panel without resetting the chart, changing the selected source or starting a second stream.

Keep Home, display mode and MOB in the same positions across all three views. Switching tabs preserves tuning and selection. **TX** indicates reported transmit status. Place transmit and standby commands behind a separate deliberate action. Disable equipment controls when read-only, disconnected or replaying. Keep local presentation controls available.

## Protocol and connection lifecycle

Start from Radar API 3.4.0. Read the radar list's API version separately from the Mayara release. Validate compatible versions and capabilities, ignore unknown optional fields and explain unsupported major versions. Preserve configured mount prefixes and secure transports. Allow manual selection even when mDNS is unavailable. Mayara advertises `_mayara-http._tcp` and normally listens on port 6502. Keep server installation and process management optional and outside the initial client work.

Use `R = /signalk/v2/api/vessels/self/radars` relative to the configured service root.

| Interface | Client behavior |
| --- | --- |
| `GET R` | Read the version and radar map. Reconcile additions, removals and dual-range IDs. Never switch silently to a different scanner. |
| `GET R/{id}/capabilities` | Validate angular resolution, maximum length, legend, sparse flag, supported ranges and controls. Bound allocations before decoding. |
| `WS R/{id}/spokes` | Decode binary Protobuf RadarMessage batches off the UI thread. Apply frame, decompressed size, batch and queue limits. Discard malformed or superseded data with visible counters. |
| `WS /signalk/v1/stream` | Subscribe to the selected control, target and radar notification paths. Apply metadata changes throughout the session, including read-only transitions. Handle cached state and withdrawals. |
| `GET R/{id}/controls` and `GET R/{id}/targets` | Establish snapshots and resynchronize after reconnect. Reconcile concurrent deltas without overwriting newer values. |
| `PUT R/{id}/controls/{cid}`, `POST R/{id}/targets`, `DELETE R/{id}/targets/{tid}` | Issue only deliberate supported actions. Check transport status and application result. Show pending, confirmed or failed state. Reconcile ambiguous timeouts by reading state. Never replay a write automatically. |

**Visibility affects automatic standby.** Share one upstream spoke connection per displayed source across the PPI and chart. Open on the first visible consumer, close on the last hide, minimize, source removal or shutdown. Do not keep spokes open just for a settings page or background alarm list. Mayara counts listeners when deciding whether a scanner can stand down. Closing a display sends no standby command. Show when monitoring becomes unavailable.

Use bounded reconnect backoff with cancellation. Recheck capabilities on reconnect, expire old sessions, cancel pending callbacks and keep input responsive. Start read-only. Require explicit operator intent for transmit, standby and installation changes. Never send scanner commands on startup, selection, page change or replay. Keep credentials out of logs and respect configured authentication and certificate checks.

## Shared contract for radar overlays

Proposed version 1 of the BBN contract. It is independent of the upstream API version. Both repositories must agree on these semantics before the front end pins the engine. The engine owns the public C++20 types. The front end translates into them once. Neither side should maintain a second wire schema for this boundary.

| Item | Agreement |
| --- | --- |
| Identity | The host assigns a source ID scoped to server, radar and range channel. Each session has an increasing generation. Reconnect, replay seek, range, grid or legend change starts a new generation. Clear old rows before the first new one. Reject late work from retired generations. |
| Source description | Angular slots per turn N, maximum samples per spoke, sparse sampling flag, indexed legend and live or replay mode. Carry normal return levels, transparent no-return, approaching, receding, history and target border when available. |
| Each spoke | Relative slot in [0, N), optional true-bearing slot in the same grid, range to the last sample in metres, actual sample count and owned bytes. Slot zero means bow or true north respectively. Angles increase clockwise. A present zero is valid. |
| Ordering | Each spoke carries a positive sequence number that increases in capture order within its source generation. The observation time may be absent. |
| Time and place | Optional observation time in Unix milliseconds, local monotonic receipt time, optional WGS84 antenna position in named latitude and longitude degrees, and provenance for supplied or derived values. The host supplies a monotonic validity deadline bounded by echo and navigation age. Never extend it on repaint. |
| Display | Per-source visibility, opacity from 0 to 1, palette and order. A published batch owns its data or shares immutable storage through consumption. No reference into a decoder buffer may escape. |
| Lifecycle | Configure, submit batches, invalidate, clear and release. Report rejection, expired or dropped rows and source state. Bound outstanding bytes and work. A delayed callback must never restore a cleared picture. |

**Ordering.** On an ordered stream the host numbers spokes in message order, then in payload order, before dispatching work. For unordered input require a reliable capture sequence from the source. Reject batches if capture order cannot be established. Use local receipt time only for age and continuity checks.

For each source, generation and true-bearing slot, drop a sequence less than or equal to the highest accepted sequence. Also drop a spoke whose observation time predates the last known observation time for that slot. Keep both checks across expiry. For example, when sequence 12 arrives before 11 for the same slot and neither has a timestamp, retain 12. A new generation starts with empty slots and no ordering history.

**Registration.** Prefer the spoke's true bearing and corrected antenna position independently. Convert a slot to degrees with `360 × slot / N`. Add true heading only to a bow-relative angle. Only the host may fill a missing field, using fresh time-aligned navigation with known clock alignment and a known antenna offset. Rotate the GPS-to-scanner offset once when deriving the origin from a GPS fix. Never treat COG as heading. Never assume the boat centre is the antenna. A chart echo requires a valid origin and true bearing. On loss of registration, invalidate affected chart imagery and show the reason. A clearly labelled relative head-up radar view can still use fresh bow-relative spokes.

**Common acceptance fixtures.** Run each case independently with a fixed monotonic clock. Start source A in generation 1, visible at full opacity. Use 2,048 slots, a 1,000 m range and 1,024 samples per spoke. Set the first 1,023 bytes to 0 (transparent) and the last to 2 (approaching). Use consecutive sequences starting at 1 for each source generation in the listed order. Receive at t = 0 with no observation timestamp and expire at t = 4 s unless specified otherwise.

Use WGS84 pairs in (latitude, longitude) degrees. Default to antenna (0, 0) and heading 90° true. For supplied true slots, set the relative slot to (true slot − N/4) modulo N unless specified otherwise. Compare bin centres to the geographic references within 1 mm before projection and one framebuffer pixel after projection.

| Input | Expected outcome |
| --- | --- |
| **Cardinals.** Supply true slots 0, 512, 1024 and 1536. | The final samples land at (0.00904369477, 0), (0, 0.00898315284), (-0.00904369477, 0) and (0, -0.00898315284) respectively. Heading must leave these true bearings unchanged. |
| **Antenna offset.** Supply relative slot 0 without true bearing or antenna. Use live GPS (0, 0), heading 90° and a scanner 10 m forward, 0 m starboard. Set the GPS, heading and spoke timestamps and the wall clock to 100,000 Unix ms. Run again with the corrected antenna supplied directly. | Both runs yield true slot 512, origin (0, 0.0000898315284) and final echo (0, 0.00907298437), 1,000 m east of that origin. Apply the offset once. |
| **Turn and translation.** Use relative slot 0 for both observations. First supply antenna (-0.00904369477, 0), heading 0° and true slot 0. Then supply antenna (0, -0.00898315284), heading 90° and true slot 512. | Both final samples coincide with the buoy at (0, 0) within the tolerances above. Keep the first pose when the second arrives. |
| **Sparse sweep.** Set N = 8192 and enable sparse sampling. Supply true slots 8184, 8188, 0, 4 and 800. | Cover the four-slot intervals through north. Count one gap from 4 to 800 and leave slot 400 empty. Never bridge a range change, timeout or discontinuity. |
| **Range change.** Give A and B one spoke each at true slot 0 and 2,000 m in generation 1. Configure A generation 2 at 500 m and submit slot 0. Resubmit A's generation 1 batch. | Clear A on reconfiguration and reject its late batch. A retains only the 500 m return. B retains its 2,000 m return. |
| **Loss and recovery.** Start from the derived offset case. In separate runs at t = 1 s withdraw heading, invalidate GPS or disconnect. In a fourth run freeze all input from t = 0. | Remove affected chart echoes by the next frame on withdrawal or disconnect. On silence, derived registration expires at 2 s. Relative echoes expire by 4 s. Restoring navigation alone cannot restore old echoes. Require a new, valid spoke. |

## Normalization and targets

- Convert angle and bearing from spoke slots, independently of other API angles expressed in radians. Check all four cardinals against the provider. One upstream schema comment describes a quarter-turn as west. Mayara's heading-plus-angle implementation implies east. Resolve any mismatch in a fixture before enabling the overlay.
- Preserve actual byte count, legend semantics, observation time and antenna origin for every row. Use the same decoded batch for both views. A fresh application fix must not refresh a stale echo. Define and test explicit navigation, sweep timeout and clock-skew limits. Reject uncertain registration while keeping valid relative returns.
- Treat intensity, Doppler, history and borders as distinct categories. Render ordinary sparse intervals without bridging transport gaps. Keep per-source caches bounded. Publish immutable batches on the agreed service boundary and show engine rejection or unavailable state.
- Use provider tracking and guard notifications. Distinguish acquiring, tracking, lost and withdrawn targets. Remove a withdrawn target on `null`. An acquiring echo alone must not trigger a confirmed-target alarm. Show CPA/TCPA only when valid with units. Keep AIS and radar identities distinct. Deduplicate confirmed alerts across views and avoid double counting merged provider tracks. A local acknowledgement must not imply a provider-side acknowledgement.
- Build gain, clutter, filter, range and zone controls from advertised capabilities and live metadata. Respect limits, auto/manual states, unit conversions and read-only changes. Display unknown settings safely. Avoid model-specific driver branches.

## Implementation order and acceptance

1. Prove read-only discovery, subscriptions, bounded decoding and normalization with a mock server and shared fixtures. Verify two visible views use one connection, hiding one retains it and hiding both closes it. Confirm no control writes in this path.
2. Exercise standalone PPI and full chart integration with an isolated [Mayara emulator](https://github.com/MarineYachtRadar/mayara-server/blob/main/USAGE.md) or recording. Test range changes, sparse spokes, dropped messages, disabled sensors, malformed payloads, unknown fields, reconnect, server restart, backgrounding and replay seek. Prove a fixed target stays registered through a turn. Check SignalK Mini interoperability separately with real message traces.
3. Test controls, metadata changes, failures, target transitions and notifications against a mock provider. Verify no automatic retransmission, alarm duplication or commands to real hardware. Distinguish tested features from model-specific gaps.
4. Provide screenshots for affected layouts and palettes, automated client tests, camera-only smoke coverage and a full SDK integration run. Exercise Debian amd64/arm64 and Windows builds. On Pi 4 and Pi 5 compare idle, single, split and dual-source views at 800 × 480. Report receive-to-present latency, frame times, CPU, memory, dropped rows and bandwidth with and without compression. Label emulated measurements and untested configurations.

## Prompt for a future implementation PR

Use this prompt only when implementation is requested.

```text
Work in bareboat-necessities/bbn-chartplotter-font-end on a new implementation branch based on current main. Read docs/radar/README.md from this planning PR and the paired engine specification. Inspect the current native helm, dependency pins and chart integration. Preserve existing layouts, controls and unrelated changes. Verify the engine revision exposes the agreed radar API before enabling live chart overlay. If it is pending, develop the client and PPI against fixtures and report the integration gap explicitly.

Implement a Signal K Radar API client with Mayara as the reference provider. Deliver the discovery, subscription lifecycle, normalization, native displays, capability-driven controls and target handling specified here. Use only the engine's public facade for charts. Keep scanner protocols out of BBN. Verify the read-only path before testing command handling against a mock or isolated emulator. Never operate real equipment during automated tests.

Use the three mockups in docs/radar/ as native UI references. Preserve touch target sizes and the status and warning requirements in the specification. Do not embed the mockups as application screens.

Exercise the shared fixtures, reconnects, hidden views, stale navigation, malformed frames, layout sizes and palettes. Keep camera-only smoke coverage. Show screenshots, test results, engine revision, performance measurements and remaining hardware gaps. Open a separate implementation PR linked to both plans. Leave it open for review.
```

## References

- [Mayara API, metadata and target lifecycle](https://github.com/MarineYachtRadar/mayara-server/blob/main/docs/api/README.md)
- [Mayara spoke conversion](https://github.com/MarineYachtRadar/mayara-server/blob/main/src/lib/radar/spoke.rs) and [antenna handling](https://github.com/MarineYachtRadar/mayara-server/blob/main/src/lib/radar/mod.rs)
- [SignalK Mini](https://github.com/bareboat-necessities/signalk-mini) and [OpenCPN Mayara client](https://github.com/opencpn-radar-pi/mayara_pi)

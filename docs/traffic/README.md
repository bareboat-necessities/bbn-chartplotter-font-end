# Traffic and encounter estimates

**Experimental aid. Keep a lookout, verify reports independently and use proper watchkeeping equipment.**
A calculated closest point of approach (CPA) assumes constant ground velocity. It cannot predict manoeuvres or advise on right of way.

On the chart, tap **Traffic**. On Radar, choose **Targets** then **Traffic · AIS + radar**.
**F7** opens the same list. Tap **All sources** to cycle through AIS and radar. Tap
**Danger** to sort by range or time to CPA (TCPA). These controls affect the list only.
The monitor runs between input batches even when the list is closed or the chart is zoomed out.

Tap a row or a target. **Next** cycles overlapping picks. **More** shows source and report
details. **Locate** centres the chart on a known position and stops following ownship.
The selected contact keeps its identity across updates. On the chart, a selection has a
larger symbol, a label and a trail of up to 64 reported points. Fresh motion gives a
six-minute ground vector. Solid AIS arrows show true heading. Outlined arrows with a dark
center show course over ground (COG) when heading is unavailable. Each angle
is usable for 30 seconds inclusive on the live or replay clock. Then its
detail reads “—”. A dot means neither bearing is current. Heading alone
never supplies a ground vector. Radar tracks use diamonds.
Where more than 32 reports share roughly 64 × 64 pixels, ordinary symbols
shrink. Zooming in restores detail. Each symbol keeps its own picking ID.
Selected, dangerous and lost symbols remain full size. A cross means a lost report. Dangerous contacts get
priority above ordinary contacts. Labels and vectors are limited to 32 dangerous contacts
plus the selection. The list retains every contact.

## Data and monitoring

* The vessel service owns AIS reports. One MMSI names one AIS contact. See the
  [vessel data notes](../vessel-data.md) for retention and receiver selection.
* Radar owns scanner updates. A track belongs to a provider, scanner, channel, connection
  generation and track number. Reconnecting starts a new generation. Each channel holds
  up to 512 targets. A matching number or nearby position never joins two contacts.
* The radar scope retains native distance and bearing returns. Only explicit geographic
  positions with valid chart registration can appear on the chart or get a local estimate.
  A tracking return is lost after 30 seconds and expires after 180 seconds without updates.
  Provider CPA and TCPA retain their own values in metres and seconds, with provider UTC
  when present. Details label the converted nautical miles and minutes separately.
  Only explicit ground speed and true ground course qualify for local prediction.
* The live helm monitors the selected and overlay radar channels on every page,
  including during source selection, display sleep and while minimized. Only the
  active Radar view needs spokes. Predictions require timestamped geographic
  tracks with aligned true heading, GNSS and antenna offsets. Missing registration,
  a lost feed or unsupported tracking shows as unavailable in Alarms.
  Scanner simulation and replay are excluded from live traffic. Voyage replay disables
  radar and uses recorded AIS and ownship time. Acquire and cancel remain in the scanner's
  Targets controls with the existing authorization checks and confirmation.
* Danger and source filters do not suppress alerts. An existing warning with a lost fix
  becomes unavailable until valid data returns. When a source removes an active threat,
  its plot disappears immediately. Its warning remains unavailable for ten minutes or
  until a new report with that identity. This retention covers up to 5,120 identities.
  Use **F8** for local silence, acknowledgement and history.

## Local calculation

Use the full chart build for WGS84 estimates. The camera-only build omits geographic
predictions. On each evaluation, advance both fixes independently to the evaluation
time along COG at SOG using the chart library's direct geodesic. Inverse geodesy then
gives range and true bearing, including across the dateline. Project this displacement
into local east and north metres at ownship. Subtract ownship ground velocity from
target ground velocity in the same local axes. With displacement `r` and relative
velocity `v` in m/s, `t = -dot(r,v) / dot(v,v)` seconds and `CPA = |r + v*t|` metres.

Reject stale fixes or motion older than 30 seconds, missing motion, speeds above 150 kn,
relative speed below 0.1 m/s, ranges above 20 NM, latitudes of 80° or more, past CPA
and times beyond 60 minutes. Zero speed needs no course. Range can still be shown for
fresh positions without usable motion. Displayed motion and true heading are separate
reported values. Accuracy, manoeuvres, latency, current and the local frame limit precision.
The helm also applies its normal ownship fix timeout.

Edit these shared AIS and radar limits in [Settings → Alarm limits](../../README.md#local-alarms).
Explicit launch options override individual saved values for one run.

| Launch option | Default | Behaviour |
| --- | --- | --- |
| `--close-nm` | 0.1 | Warn on immediate proximity even without velocity. |
| `--cpa-nm` | 0.5 | Warn if predicted separation falls within this limit and TCPA qualifies. |
| `--tcpa-minutes` | 15 | Future window for the CPA warning. |

Limits must be positive and within 20 NM and 60 minutes. Recovery requires exceeding the
relevant threshold by 10%, a passed CPA or confirmed negligible relative motion. A new
encounter then re-arms the warning. Immediate proximity and future CPA are independent.

## Distress reports

AIS-SART, AIS-MOB and EPIRB-AIS appear separately from collision predictions. A device
identifier alone leaves activation uncertain. Navigation status 14 or a decoded broadcast
such as `MOB ACTIVE` identifies an active device. Status 15 or an explicit test broadcast
identifies a test. Newer recognized broadcast text takes precedence over older status.
A later unrelated safety message updates the displayed text without changing
the last recognized activation. Uncertain devices prompt a check. Tests are notices. Active devices trigger emergency
alerts. Inspect each device's safety text, last known position and age. Range and bearing
need an ownship fix but no ownship motion. Receiving these reports leaves the skipper's
MOB mark unchanged and sends no message.

## Reproduction

Run `ctest --test-dir build -R 'encounters|traffic-load|radar-registration|vessel-chart'`
in a full chart test build. The load test pans and updates ownship while evaluating 4,096
AIS contacts and an independent radar track. It reports elapsed time without rendering.
Run `build/helm-tests --traffic NEW_DIRECTORY` on a Vulkan-capable display to generate
day, dusk and night screenshots at 800×480 and 360×640 using a synthetic replay.

## References and limits

* [ITU-R M.1371-6](https://www.itu.int/rec/R-REC-m.1371/en), Annex 1 §2.1.5 and Annex 8 §6, describes the three optional alphanumeric identity characters after a locating-device broadcast. The helm recognizes that suffix and older text without it. OFF and CANCEL prompt verification. They cannot clear a local MOB. Status 15 also means undefined outside the locating-device context.
* [IMO SN.1/Circ.322](https://wwwcdn.imo.org/localresources/en/OurWork/Safety/Documents/IMO%20Documents%20related%20to/SN.1-Circ.322.pdf) describes devices that use the older SART wording. The helm uses the MMSI prefix to identify the type even with that wording. Test reports are visible as silent notices, a departure from request-only presentation.
* [IMO MSC.191(79) §6.4](https://wwwcdn.imo.org/localresources/en/KnowledgeCentre/IndexofIMOResolutions/MSCResolutions/MSC.191%2879%29.pdf) describes target data, danger, loss and association. This experimental display uses simplified symbols and separate tracks. It deliberately omits automatic AIS/radar association. Retention of lost warnings is limited to existing threats.
* The [radar contract](../radar/README.md) governs subscriptions and command permissions. Radar tracks and AIS data remain distinct. A stalled reader resynchronizes without re-announcing unchanged threats. Seeking a recording discards traffic warnings from the previous playback interval.

### Alarm controls on small screens

| Display | Alarm limits | Numeric entry |
| --- | --- | --- |
| 800 × 480 | [Settings](alarm-limits-800.png) | [Keypad](alarm-keypad-800.png) |
| 360 × 640 | [Settings](alarm-limits-360.png) | [Keypad](alarm-keypad-360.png) |

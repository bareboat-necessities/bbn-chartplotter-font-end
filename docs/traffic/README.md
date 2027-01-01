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
six-minute ground vector. AIS arrows use true heading when available and otherwise
course. Radar tracks use diamonds. A cross means a lost report. Dangerous contacts get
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
* Radar monitoring requires a live channel on the Radar page. Overlay and split views
  can show AIS and radar together. Leaving Radar, opening Source, hiding the window or
  losing the stream stops monitoring that channel. Alarms indicates the unavailable source.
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
Uncertain devices prompt a check. Tests are notices. Active devices trigger emergency
alerts. Inspect each device's safety text, last known position and age. Range and bearing
need an ownship fix but no ownship motion. Receiving these reports leaves the skipper's
MOB mark unchanged and sends no message.

## Reproduction

Run `ctest --test-dir build -R 'encounters|traffic-load|radar-registration|vessel-chart'`
in a full chart test build. The load test pans and updates ownship while evaluating 4,096
AIS contacts and an independent radar track. It reports elapsed time without rendering.
Run `build/helm-tests --traffic NEW_DIRECTORY` on a Vulkan-capable display to generate
day, dusk and night screenshots at 800×480 and 360×640 using a synthetic replay.

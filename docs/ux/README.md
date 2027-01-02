# Helm UX design

The plan for the six steps that restructure the helm. It is the reference for
each of them. When a step proves a part of it wrong, that step changes this page.

| Step | Scope | State |
| --- | --- | --- |
| 1 | Status strip, Status page, overzoom, depth units, coverage | Done |
| 2 | Settings and chart maintenance | Done |
| 3 | One touch to query the chart | This change |
| 4 | Header, Home and chart toolbar | Planned |
| 5 | Gauge editing in place | Planned |
| 6 | Layers, charts here, safety depth, tides and currents, orientation, relief | Planned |

## Principles

1. **The chart states its own limits.** Scale, magnification, depth unit and missing
   coverage are on the screen without a tap.
2. **Unknown is not OK.** A reading without a source says "Unknown", "No data",
   "Stale 12 s" or "Off". It is never blank and never green.
3. **Three ways to say it.** Words first, then a shape, then a color. Night mode and
   color blindness remove the last one.
4. **One touch, 48 pixels.** No function needs a keyboard, a long press, or a drag.
   Those are shortcuts to something that also has a button.
5. **Nothing moves under a finger.** Status changes repaint. They never replace
   widgets, so they cannot cancel a press or a drag.
6. **MOB stays put.** Top right corner, on every page, panel and edit mode.
7. **Back goes where you came from.** A page opened from Status or Settings returns
   there.

## Menu map

Names in parentheses are the step that adds or moves an entry.

```text
Header (every page)
├─ Home
├─ Alarms, with GPS state (4)
├─ Display mode: Day → Dusk → Night → Dusk → Day, one tap per step (4)
└─ MOB

Status strip (every page except Radar, which keeps its own controls there)
└─ Status page (1)
   ├─ GNSS, heading, depth, wind, AIS ─→ Boat data
   ├─ Radar ─→ Radar page            ├─ Autopilot ─→ Autopilot panel
   ├─ Charts ─→ Chart manager        ├─ Forecast ─→ Forecast panel
   ├─ Recording: start or stop       ├─ Storage ─→ Chart manager
   └─ Alarm sound: test

Home (4)
├─ Chart  [ Full | + Gauges | + Data ]
├─ Radar · Anchor watch · Autopilot
├─ Status · Settings
└─ Power off (demo only)

Chart page
├─ Toolbar (4): Search · Routes · Traffic · Weather · Measure · More
│  └─ More: Layers (6) · Charts here (6) · Tides and currents (6) · Settings
├─ Tap an object: card with its name ─→ Details, Next (3)
├─ Tap water: one line with depth and position (3)
├─ Long press: What's here, with all objects (3)
│  └─ Add waypoint · Measure from here · Center here
├─ Search: by name or type ─→ the object on the chart, with its card (3)
└─ Compass: north up, course up, heading up, reset (6)

Gauges (5)
└─ Long press or Edit: drag, tap to replace, X to remove, + to add, Done, Cancel

Settings (2)
├─ Charts: Manage · Updates · Downloads · Storage used · Soundings · Import from USB
│          Layers (6) · Sources (6) · Safety depth and contours (6)
├─ Display and units: Day/Dusk/Night · Depth · Distance · Speed · Boat dimensions
│          Symbols and text · Instruments
├─ Boat: Length · Beam · Draft · Air draft · Clearances · Antenna position
├─ Devices: Connections · Preferred sources · Radar · Autopilot
├─ Alarms: Limits · Sound test
└─ System: Setup wizard · Voyage recording · Version · About
```

From the chart, updating charts takes three taps: the strip, **Settings**, and the
button of **Chart updates**. Step 4 adds **More → Settings** for the same count.

## Wireframes

One character is about 10 pixels wide and 24 high.

### Chart, 800 × 480

```text
┌────────────────────┬─────────────────────────────────────┬──────┬───────────┐   0
│ ▦  Chart           │     Alarms 1 · GPS fix              │  ☀   │ (o)  MOB  │
├────────────────────┴─────────────────────────────────────┴──────┴───────────┤  48
│ ┌──────┬──────┬───────┬───────┬───────┬──────┐                         ┌──┐ │
│ │Search│Routes│Traffic│Weather│Measure│ More │                         │N │ │
│ └──────┴──────┴───────┴───────┴───────┴──────┘                         └──┘ │
│                                                                             │
│                              chart                                          │
│                                                                             │
│                                                                        ┌──┐ │
│ ┌──────────────────┐                                                   │+ │ │
│ │ ▲ OVERZOOM 5.2×  │                                                   ├──┤ │
│ └─Depths in metres─┘                                                   │− │ │
├────────────────────┬──────────────────┬───────────────────┬────────────┴──┴─┤ 432
│ ✓ US5BOSCD 1:12 000│ ▲ OVERZOOM 5.2×  │ ✓ Depths in metres│ ✓ GPS fix       │
│   Offline, dow…    │   View 1:2 300   │   All charts      │   42°21.4'N …   │
└────────────────────┴──────────────────┴───────────────────┴─────────────────┘ 480
```

### Chart, 360 × 640

```text
┌────────┬───────────┬──────┬────────┐   0
│ ▦ Home │ Alarms 1  │  ☀   │ (o)MOB │
├────────┴───────────┴──────┴────────┤  48
│ ┌──────┬──────┬───────┬──────┐ ┌─┐ │
│ │Search│Routes│Traffic│ More │ │N│ │
│ └──────┴──────┴───────┴──────┘ └─┘ │
│                                    │
│               chart                │
│                                ┌─┐ │
│ ┌─────────────────┐            │+│ │
│ │ ▲ OVERZOOM 5.2× │            ├─┤ │
│ └Depths in metres─┘            │−│ │
├─────────────────┬──────────────┴─┴─┤ 592
│ ✓ US5BOSCD 1:1… │ ✓ GPS fix        │
│ ▲ OVERZOOM 5.2× │ ✓ Depths in met… │
└─────────────────┴──────────────────┘ 640
```

### Status page, 800 × 480

```text
├─────────────────────────────────────────────────────────────────────────────┤  48
│ ‹ Status                                                                    │
├─────────────────────────────────────────────────────────────────────────────┤ 104
│ ✓ GNSS            GPS fix                                   ┌─────────────┐ │
│                   0.4 s ago · GPSD                          │ Receivers   │ │
│ ? Heading         No data                                   ├─────────────┤ │
│                   No receiver · Add device                  │ Receivers   │ │
│ ▲ Charts          NO CHARTS INSTALLED                       ├─────────────┤ │
│                   Basemap only, no depths                   │ Manage      │ │
│ – Recording       Off                                       ├─────────────┤ │
│                   Nothing is saved                          │ Start       │ │
│                              scrolls                                        │
└─────────────────────────────────────────────────────────────────────────────┘ 480
```

At 360 × 640 the state moves under the name and the buttons keep their size.

### Settings, 800 × 480 (step 2)

```text
├─────────────────────────────────────────────────────────────────────────────┤  48
│ ‹ Settings                                                                  │
├───────────────┬─────────────────────────────────────────────────────────────┤ 104
│ Charts        │ Charts                                                      │
│               │ Manage charts                                             › │
│ Display and … │ 3 chart packs                                               │
│               │ Chart updates                                 ┌───────────┐ │
│ Boat          │ 2 updates  140 MB                             │  Update   │ │
│               │ Chart downloads                               ├───────────┤ │
│ Devices       │ Only when you ask                             │ (●) On    │ │
│               │ Storage used                                  └───────────┘ │
│ Alarms        │ 1.4 GB charts · 210 MB cache   12 GB free                 › │
│ System        │ Soundings                                     [ (●) On    ] │
└───────────────┴─────────────────────────────────────────────────────────────┘ 480
```

### Object card, 800 × 480 and 360 × 640 (step 3)

```text
Landscape: beside the point              Portrait: at the bottom of the chart
┌──────────────────────────────┐         ┌──────────────────────────────┐ ┌─┐
│ Green can buoy 7, Fl G 4s  ✕ │         │ Green can buoy 7, Fl G 4s  ✕ │ │+│
│ Harbour Channel Buoy 7       │         │ Harbour Channel Buoy 7       │ ├─┤
│ 0.24 NM · 118° T from boat   │         │ 0.24 NM · 118° T from boat   │ │−│
│ [  Details  ] [ Next · 1/3 ] │         │ [  Details  ] [ Next · 1/3 ] │ └─┘
└──────────────────────────────┘         └──────────────────────────────┘

Open water, above the finger
┌──────────────────────────────────────────────────┐
│ Depth 10–20 m below MLLW · 42°21.15'N 071°01.6'W │
└──────────────────────────────────────────────────┘
```

### What's here (step 3)

```text
                                        ┌──────────────────────────────────┐  48
                                        │ What's here                    ✕ │
                                        │ Depth 10–20 m below MLLW         │
        chart, with the spot            │ 42°21.15'N 071°01.6'W            │
               ✕                        │ ┌──────────────────────────────┐ │
                                        │ │ Green can buoy 7, Fl G 4s  › │ │
                                        │ ├──────────────────────────────┤ │
                                        │ │ Restricted area            › │ │
                                        │ └──────────────────────────────┘ │
                                        │ [Add waypoint][Measure][Center]  │
                                        └──────────────────────────────────┘ 432
```

The sheet takes the side that the finger did not touch. In portrait it is at the top or
at the bottom.

### Editing gauges, 800 × 480 (step 5)

```text
│                                        │ ┌──────────────┐ ┌──────────────┐ X │
│                                        │ │ SOG      6.4 │ │ Depth    8.2 │   │
│              chart                     │ └──────────────┘ └──────────────┘   │
│                                        │ ┌──────────────┐ ┌ ─ ─ ─ ─ ─ ─ ─┐   │
│                                        │ │ Wind   ◁  ▷  │ │       +      │   │
│                                        │ └──────────────┘ └ ─ ─ ─ ─ ─ ─ ─┘   │
│                                        │ [ Cancel ]              [ Done ]    │
```

## The status strip

One control, 48 pixels high. It replaces the footer that always said "Offline charts".

| Cell | Says | Warns with |
| --- | --- | --- |
| Chart | Name, compilation scale, and whether downloads are off | LOADING, NO DETAILED CHART, NO CHARTS INSTALLED, CHART FAILED, CHARTS HIDDEN, CHARTS DROPPED, NO CHART DISPLAY |
| Scale | Scale of the view, and the magnification above 2× | OVERZOOM from 4×, EXTREME OVERZOOM from 10× |
| Depth | The unit of every depth in the view | MIXED UNITS, UNITS UNKNOWN |
| GPS | Fix and position | NO GPS FIX, GPS STALE 12 s, SEARCHING, GPS OFF, and more |

The most urgent chart or zoom problem is also on the chart, together with the depth
unit. The eyes are there, and the radar page has no strip. The notice sits at the lower
left. It moves to the top while a console for MOB, a route or the ruler needs that
place. It takes no touches, so the chart under it still pans.

Day, Dusk and Night: the chart before, the chart after, and the Status page.

![Status strip and Status page at 800 by 480](images/1-status-800x480.png)

[The same at 360 × 640](images/1-status-360x640.png). Without charts and GPS, before and
after: [800 × 480](images/1-no-charts-800x480.png), [360 × 640](images/1-no-charts-360x640.png).

Step 2, in Day, Dusk and Night: the old Settings card, the top of the Settings page, its
units further down, and the chart manager that opens from it. The manager keeps its own
look. The chart library draws it.

![Settings at 800 by 480](images/2-settings-800x480.png)

[The same at 360 × 640](images/2-settings-360x640.png).

Step 3, in Day, Dusk and Night: what a tap on a buoy did before, and does now, a tap on
open water, What's here, and Search.

![One touch at 800 by 480](images/3-query-800x480.png)

[The same at 360 × 640](images/3-query-360x640.png).

### Where each fact comes from

| Fact | Source |
| --- | --- |
| Chart under the center | `Layers::chartStack()` for names and editions |
| Charts across the view | `Layers::painted()`, added to the engine for this. `chartStack()` covers the center only, so a raster chart with other units at the edge went unnoticed |
| Overzoom | `navigation::magnification(nativeScale, displayedScale, previous level)` |
| Depth unit | `navigation::Units`: printed unit of each raster, otherwise the selected unit |
| Coverage | `Layers::status(nauticalCharts)`, `ChartFailed`, `ChartReady` |

`ChartEntry::nativeScale` is the compilation denominator. `displayScale` is the
denominator of the view, so the magnification is *native ÷ displayed*.
`ChartEntry::overzoom` is already true just above 1×. It is not the warning.

The engine's hysteresis (3 %) keeps a level from flickering. It restarts when
another chart comes under the center, as in the engine's own viewer.

A failed chart is reported where it matters: under the center, still requested, or
when no other chart is shown.

## Gap table

What the engine offers, what the helm used before step 1, and what happens to it.
The list follows `engine->options().descriptors()` and the public headers.
**P1** is required for safe use, **P2** is useful at sea, **P3** is left out on purpose.

| Engine feature | Public API | In helm before | Place | Priority |
| --- | --- | --- | --- | --- |
| Overzoom | `magnification()`, `chartStack()` | No | Strip, chart (1) | P1 |
| Depth unit in view | `navigation::Units`, `painted()` | No | Strip, chart (1) | P1 |
| Coverage and failures | `LayerStatus`, `ChartFailed` | No | Strip, chart, Status (1) | P1 |
| Chart packs and updates | `Storage`, `PackManager` | Ctrl+K only | Settings → Charts (2) | P1 |
| Cache size | `Storage::cacheStatus()` | No | Settings → Charts (2) | P2 |
| Network mode | `NetworkOptions::offline`, `packsOnly` | Forced off | Settings → Charts (2) | P1 |
| Sounding unit | `DisplayOptions::soundingUnits` | Wizard only | Settings → Display (2) | P1 |
| Object at a point | `Inspector`, `Queries::pick` | 8 px, modal | Chart (3) | P1 |
| Find objects | `Queries::findObjectsAsync` | Inside Objects | Toolbar → Search (3) | P2 |
| Layer switches and reasons | `Layers::status/show/hide` | Soundings only | More → Layers (6) | P1 |
| Charts here | `chartStack()`, `quilt`, `isolate`, `hideChart`, `restoreAutomaticSelection` | No | More → Charts here (6) | P2 |
| Safety depth and contours | `PortrayalOptions::safetyDepth`, `safetyContour`, `shallowContour`, `deepContour` | Wizard only | Settings → Charts (6) | P1 |
| Depth shades, shallow pattern | `PortrayalOptions::depthShades`, `shallowPattern` | No | Settings → Charts (6) | P2 |
| Isolated dangers in shallow water | `PortrayalOptions::shallowWaterDangers` | No | Settings → Charts (6) | P1 |
| Tides and currents | `Layer::tides`, `Layer::currents`, `Environment` | No | More → Tides and currents (6) | P2 |
| North, course, heading up | `Navigation::setOrientation` | Radar only | Compass (6) | P2 |
| Range rings, predictor | `setRangeRings`, `setPredictor` | No | More → Layers (6) | P2 |
| Edition and update date | `ChartEntry::edition/update/issueDate` | No | Charts here (6) | P1 |
| 3D relief | `TerrainOptions`, `Layer::underwaterRelief` | Tilt only | More → Layers (6) | P2 |
| Symbol and text size, density | `DisplayOptions::symbolScale` (2), `declutter`, `PortrayalOptions::labelScale` (6) | No | Settings → Display | P2 |
| Chart providers | `Layers::providers/enableProvider` | Wizard only | Settings → Charts → Sources (6) | P2 |
| Night shadow, graticule | `Layer::nightShadow`, `Layer::graticule` | Shadow on | More → Layers (6) | P2 |
| Data quality zones | `PortrayalOptions::dataQuality` | No | Settings → Charts (6) | P2 |
| Saved views | `previousView`, `rememberHome` | No | – | P3, more buttons than it saves |
| Raster scaling, samples, GPU and CPU limits | `ChartOptions`, `ResourceOptions` | No | – | P3, tuning for developers |
| Date range portrayal, plain boundaries, simplified symbols | `PortrayalOptions` | No | – | P3, no plain words for the effect |
| Light direction, exaggeration, LOD of relief | `TerrainOptions` | No | – | P3, no effect on navigation |
| Relief and tide providers, harmonics file | `TerrainOptions`, `HydroOptions` | No | – | P3, chosen with the packs |
| Batch processing, routing preparation | `Storage::submit`, `prepareForRouting` | Through the tools | – | P3 |

## Decisions

Step 1:

- The strip takes 8 pixels more than the old footer. A 40-pixel control would be
  too small to touch.
- Depth units are words, "Depths in metres", and not "m". On a chart a lone "m"
  reads like a sounding.
- Without soundings in the view the selected unit is still shown, because contour
  labels and object details use it too. A raster chart always shows its printed unit.
- The demo and the software preview say "NO CHART DISPLAY". The drawing in the
  background is not a chart.
- Radar keeps its own controls at the bottom. The warning on the chart and the
  header carry the state there.
- MOB ACTIVE takes the depth cell of the strip. The unit is still on the chart.
- "No data" is amber with a question mark, and "Off" is grey with a dash. Off is a
  choice. Missing data is not.
- A chart that cannot be read says CHART FAILED even when other charts cover the
  place, because the skipper expects that chart.
- The Status page speaks the language of the setup, like the connections do. The
  rest of the helm follows step by step.
- Recording can start and stop from the Status page without reconnecting the
  sensors. Before, `--record` was the only way.

Step 2:

- Units, boat and downloads stay in the setup profile. The wizard, the viewer and
  Settings then show the same values. Every change reads the file again first, so it
  never writes over a change of another program. If the file cannot be written, the
  change stays in use and is saved with the next one.
- `mode.settings.json` beside the display mode holds only what the profile has no
  place for: the size of symbols, and the units when there is no profile.
- Downloads on means "packs only". The chart itself never fetches anything while
  sailing. Only the chart manager does, and only when asked. Before, the helm forced
  the network off, so updates could not work at all.
- "Allow and check" changes the download setting and starts the check in one tap. It
  says both things it does.
- A change of unit never changes a stored limit. A limit typed in feet is stored in
  metres with all its digits and shows the same feet again.
- Radar ranges stay in nautical miles, as on the scanners. Cross-track error, position
  accuracy and the offset of a depth sounder stay in metres, and say so.
- One keypad serves the alarm limits and the boat. It takes no negative numbers,
  and it names the range.
- The chart manager works only on the bare Chart page. Settings opens it there and
  comes back to the same row when it closes. While MOB, a route or the ruler is
  open, the rows are off and say which to close.
- Size changes symbols and text together, as the engine ties them. Density and text
  alone come in step 6.
- Chart sources moved to step 6, next to the layers they belong to.
- An open list of units covers the page. A tap on MOB still marks at once. It does not
  only close the list.
- The wind dial is the helm's own. The one in the widget library always says knots.
- "Clear" is offered only for a value that is set. An unknown clearance stays
  unknown. It never turns into zero.

Step 3:

- Before, a tap needed to be within 8 pixels of a symbol, and depth areas counted as
  objects. So a tap on a buoy often missed it, and a tap on water opened a large panel
  with a depth area. Both are gone.
- A tap reaches 24 pixels for symbols and 12 for lines. An area counts only under the
  finger.
- A symbol that the finger is right on, within 6 pixels, comes first. Then the order is
  traffic, hazards, aids to navigation, other points, lines and areas, each by distance.
- A light, a fog signal or a daymark belongs to the buoy or beacon that carries it. The
  chart has separate records for them. The skipper sees one object. If the chart does not
  draw the light, the app looks for one on the same spot, so the card never names a lit
  buoy without its light.
- Areas alone never open a card. Their names stand under the depth in the same line.
- Depths round to the shallow side and clearances to the low side. "Datum unknown" and
  "Depth unknown" are said, never left out.
- A depth that a model made says so, in the same place where the datum would be.
- The card marks its object on the chart. It stays while the chart moves. The line for
  open water goes with the first drag or zoom, the next tap, or after 10 seconds.
- The card keeps clear of the finger, the boat and the buttons. The notice about the depth
  unit makes room for it.
- A long press counts after 0.6 seconds without moving. The time comes from the touch
  events, so a slow screen does not turn a tap into a long press or the other way.
- **Add waypoint** starts a new route. The planner saves an unfinished one first. While a
  route is being followed the button is off, so nothing replaces that route by accident.
  While a route is being planned a tap adds a point anyway, as before.
- "Go to" left the card. It would start guidance without the route checks. **Add
  waypoint** leads to them.
- Search keeps its results, so that one can look at one after the other.
- **F3** still reads the center of the chart, for keyboards. No button does.
- On Radar a tap still picks targets only. The chart is not drawn there.

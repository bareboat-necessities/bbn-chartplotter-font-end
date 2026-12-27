# BBN Chartplotter Front End

**Draft development plan**

BBN Chartplotter Front End is a planned marine chartplotter application for planning passages ashore and following them aboard. The chart will be the main workspace, with vessel position, instruments, route information and alerts available alongside it.

The application should work offline, respond well on a Raspberry Pi and be comfortable to use with touch, a mouse or a keyboard.

## Architecture

The front end will bring together five Bareboat Necessities projects.

| Project | Role |
| --- | --- |
| [bbn-chartplotter](https://github.com/bareboat-necessities/bbn-chartplotter) | Chart engine, rendering and geographic queries |
| [ui-widgets-depot](https://github.com/bareboat-necessities/ui-widgets-depot) | User interface controls and marine instruments |
| [bbn-charts-packs](https://github.com/bareboat-necessities/bbn-charts-packs) | Downloadable chart collections for offline use |
| [osm-chart-tiles](https://github.com/bareboat-necessities/osm-chart-tiles) | OSEA chart format and generation of OpenStreetMap-based charts |
| [signalk-mini](https://github.com/bareboat-necessities/signalk-mini) | Marine protocol libraries and onboard vessel data server |

The front end will own the screens, user preferences, vessel profiles and voyage workflows. For example, when planning a passage, the operator will choose waypoints and review the proposed route in the front end. The chart engine will handle geographic queries and route calculations. Underway, the chart and instruments will draw on the same vessel data from Signal K.

## From setup to underway

### First launch and offline charts

A setup wizard will offer language selection, collect vessel dimensions and draft, and record the GPS antenna position relative to midship and the centerline. The operator will install the required world basemap and choose regional charts, optional 3D relief, and tide and current data. Installation progress and storage requirements should be visible throughout.

After setup, the application will open offline by default. Additional packs and updates can be requested on demand. Chart browsing and passage planning should remain available without a live vessel connection.

### Passage planning

Operators will be able to inspect chart objects, save waypoints, create and edit routes, and review tides and currents. Assisted routing should use the vessel profile and available chart data to highlight depth and bridge clearance constraints. The application should clearly identify gaps in coverage and uncertain clearances.

### Underway

The chart will show ownship, the active route, recorded track and nearby AIS targets. Configurable instrument panels will display readings such as speed, heading, wind and depth. Operators should be able to switch between day, dusk and night modes and reach essential actions such as centering on the vessel or marking a man overboard directly from the chart.

If a sensor or vessel connection drops out, the display should distinguish the last known reading from a current one.

## Platforms

Initial targets are **Linux and Windows on both ARM64 and AMD64**. Raspberry Pi 4 and 5 will be the reference devices for responsiveness and memory use. Android, iOS and iPadOS are longer-term targets, so layouts should accommodate smaller screens and changes in orientation from the start.

## Proposed development phases

1. **Offline chartplotter** — Deliver the chart view, touch controls, setup wizard and chart pack management.
2. **Connected vessel** — Add live Signal K data, ownship tracking, instrument dashboards and recorded voyage replay for testing.
3. **Voyage planning and navigation** — Add waypoints, routes, tracks, tides, currents and assisted passage planning.
4. **Underway tools** — Add AIS monitoring, anchor watch, alarms and man-overboard workflows, and validate them against recorded scenarios.

Community OSEA charts are for evaluation only and are unsuitable for navigation. A proposed route cannot establish safe passage.

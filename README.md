# BBN Chartplotter Front End

**Project vision · Draft**

Our goal is to make a small onboard computer and a touchscreen into a full marine chartplotter. A skipper should be able to plan a passage at home, follow it at the helm and keep watch at anchor using the same familiar charts, instruments and controls.

## The chart is the workspace

Consider the approach to an unfamiliar harbor. The skipper wants to see the next turn, check the tide, identify a vessel crossing the entrance and compare the charted depth with the depth sounder. All of that should be possible while keeping the approach in view.

The chart should take as much of the screen as the skipper wants. A small helm display might show just the next waypoint, speed and depth. A larger display could keep wind instruments, nearby AIS targets and route details alongside the chart. A dedicated instrument view should also be available. Day, dusk and night settings should carry across the entire display.

## Built around the boat

A vessel profile gives the application context for the passage. Draft and air draft matter when reviewing a shallow channel or a bridge crossing. The GPS antenna location matters when showing the boat’s position at close range.

The plotter should make it easy to see what a suggested route depends on, where clearance is uncertain and which information is missing. A charted depth, a live sounder reading and a tide prediction should each be clearly identified. If a sensor stops reporting, the skipper should be able to tell at a glance.

## Independent of internet access

Skippers should be able to prepare the boat for a trip while connected, then use installed charts, saved routes and onboard instruments after leaving coverage. The world basemap provides a starting point. Regional charts, 3D relief and tide and current data can be added as needed. A local vessel network should be enough for live instruments and AIS.

## How the projects fit together

The front end is the application the skipper operates. It combines two views of the voyage. The chart engine describes the waters around the boat. Signal K reports what is happening aboard. The front end uses both to guide the skipper through planning, navigation and watchkeeping.

```mermaid
flowchart TD
    OSEA["OSM Chart Tiles"] -->|"OSEA charts"| Packs["BBN Charts Packs"]
    Sources["Other chart sources"] --> Packs
    Packs -->|"Catalog and prepared packs"| Engine["BBN Chart Engine"]
    OSEA -->|"On-demand charts"| Engine
    Devices["Onboard instruments"] --> Server["SignalK Mini"]
    Server -->|"Vessel data"| App["BBN Chartplotter Front End"]
    App -->|"Chart actions and vessel state"| Engine
    Engine -->|"Chart view and query results"| App
    Widgets["UI Widgets Depot"] -->|"Controls and instruments"| App
```

### Responsibilities and boundaries

| Project | Owns | Where responsibility passes on |
| --- | --- | --- |
| **BBN Chartplotter Front End** | Screens, settings, vessel profiles, saved waypoints and routes, active voyage, tracks and alarm policies. | Requests chart operations through the engine’s public interface. Uses shared controls and receives vessel data through Signal K. |
| [BBN Chartplotter](https://github.com/bareboat-necessities/bbn-chartplotter) | Chart installation and storage, rendering, overlays, geographic queries and chart-based route calculations. | Returns results and coverage limitations to the application. Receives vessel state from the application without connecting to onboard devices. |
| [UI Widgets Depot](https://github.com/bareboat-necessities/ui-widgets-depot) | Reusable controls, gauges, icons, themes and input behavior. | Displays supplied values and reports user actions. The application decides what each action means and when to raise an alarm. |
| [SignalK Mini](https://github.com/bareboat-necessities/signalk-mini) | Marine protocols, device connections and publication of vessel data. | Delivers readings to the application, which selects the sources to use and flags stale or missing values consistently across screens. |
| [OSM Chart Tiles](https://github.com/bareboat-necessities/osm-chart-tiles) | The OSEA format and generation of nautical charts from OpenStreetMap and supporting datasets. | Supplies charts for direct use by the engine or inclusion in prepared packs. |
| [BBN Charts Packs](https://github.com/bareboat-necessities/bbn-charts-packs) | Preparation, packaging and publication of portable chart collections and their catalog. | The front end lets the skipper choose coverage. The engine downloads, verifies and installs the selected packs. |

### A route through the harbor

The skipper selects a destination using a control from UI Widgets Depot. The front end sends the destination, current position and vessel constraints to the chart engine. The engine uses available charts to calculate a candidate route and report uncertain clearances.

The front end presents the result for review. The skipper decides whether to activate it. Once underway, the front end uses the same Signal K position for the chart’s ownship symbol, the instrument display and progress along the active leg. If the fix goes stale, all three should reflect that loss of information while the chart remains available.

## Where it should run

The primary targets are **Linux and Windows on ARM64 and AMD64**. Raspberry Pi 4 and 5 set the benchmark for how responsive the application should feel on modest hardware. Touch, mouse and keyboard should all be practical ways to operate it.

The longer-term vision includes Android phones and tablets, iPhones and iPads. The controls should feel familiar across devices, with layouts suited to the screen and the task at hand.

Community OSEA charts are for evaluation only and are unsuitable for navigation. A suggested route cannot establish safe passage.

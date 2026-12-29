# BBN Chartplotter Front End

**Project vision · Draft**

**BBN Chartplotter Front End is the full marine chartplotter.** It owns the interface for setting up and operating the boat. [BBN Chartplotter](https://github.com/bareboat-necessities/bbn-chartplotter) provides the chart engine and a lightweight standalone chart viewer.

Our goal is to run the full chartplotter on a small onboard computer with a touchscreen. A skipper should be able to plan a passage at home, follow it at the helm and keep watch at anchor using the same familiar charts, instruments and controls.

## The chart is the workspace

Consider the approach to an unfamiliar harbor. The skipper wants to see the next turn, check the tide, identify a vessel crossing the entrance and compare the charted depth with the depth sounder. All of that should be possible while keeping the approach in view.

The chart should take as much of the screen as the skipper wants. A small helm display might show just the next waypoint, speed and depth. A larger display could keep wind instruments, nearby AIS targets and route details alongside the chart. A dedicated instrument view should also be available. Day, dusk and night settings should carry across the entire display.

## Built around the boat

A vessel profile gives the application context for the passage. Draft and air draft matter when reviewing a shallow channel or a bridge crossing. The GPS antenna location matters when showing the boat’s position at close range.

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
| [UI Widgets Depot](https://github.com/bareboat-necessities/ui-widgets-depot) | Reusable components for both applications, including on-screen keyboards, icons, buttons, menus, forms, gauges and themes. Widgets display supplied values and report user input. Each application decides how to act on that input. |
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

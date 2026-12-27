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

This repository brings the Bareboat Necessities projects together into the application the skipper operates. It defines how charts, instruments, route planning, tracks, anchor watch, alarms and man-overboard controls work together.

| Project | Role |
| --- | --- |
| [bbn-chartplotter](https://github.com/bareboat-necessities/bbn-chartplotter) | Chart engine, rendering and geographic queries |
| [ui-widgets-depot](https://github.com/bareboat-necessities/ui-widgets-depot) | User interface controls and marine instruments |
| [bbn-charts-packs](https://github.com/bareboat-necessities/bbn-charts-packs) | Downloadable chart collections for offline use |
| [osm-chart-tiles](https://github.com/bareboat-necessities/osm-chart-tiles) | OSEA chart format and generation of OpenStreetMap-based charts |
| [signalk-mini](https://github.com/bareboat-necessities/signalk-mini) | Marine protocol libraries and onboard vessel data server |

## Where it should run

The primary targets are **Linux and Windows on ARM64 and AMD64**. Raspberry Pi 4 and 5 set the benchmark for how responsive the application should feel on modest hardware. Touch, mouse and keyboard should all be practical ways to operate it.

The longer-term vision includes Android phones and tablets, iPhones and iPads. The controls should feel familiar across devices, with layouts suited to the screen and the task at hand.

Community OSEA charts are for evaluation only and are unsuitable for navigation. A suggested route cannot establish safe passage.

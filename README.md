# BBN Chartplotter Front End

**Draft project outline**

The goal is a complete marine chartplotter that brings offline charts, live vessel data, instruments and passage planning together in a touch-friendly application.

## Architecture

The front end will manage the user experience, from initial setup and chart selection to navigation underway. It will build on five Bareboat Necessities projects.

| Project | Role |
| --- | --- |
| [bbn-chartplotter](https://github.com/bareboat-necessities/bbn-chartplotter) | Chart engine, rendering and geographic queries |
| [ui-widgets-depot](https://github.com/bareboat-necessities/ui-widgets-depot) | User interface controls and marine instruments |
| [bbn-charts-packs](https://github.com/bareboat-necessities/bbn-charts-packs) | Downloadable chart collections for offline use |
| [osm-chart-tiles](https://github.com/bareboat-necessities/osm-chart-tiles) | OSEA chart format and generation of OpenStreetMap-based charts |
| [signalk-mini](https://github.com/bareboat-necessities/signalk-mini) | Marine protocol libraries and onboard vessel data server |

## Development direction

Initial targets are Linux and Windows on ARM64 and AMD64, with particular attention to Raspberry Pi 4 and 5. Android, iOS and iPadOS are longer-term targets.

Start with chart viewing, first-run setup and offline chart installation. Then add live instruments, route planning, tracks, AIS and alarms.

Community OSEA charts are for evaluation only and are unsuitable for navigation.

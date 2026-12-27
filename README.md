# BBN Chartplotter Front End

BBN Chartplotter Front End is a planned full marine chartplotter application for touchscreens, keyboards and mice. It will bring offline charts, live vessel data, instruments, route planning and alarms together on one display. Raspberry Pi 4 and 5 are priority targets alongside Debian amd64 and Windows amd64.

**Status** — Planning. This repository describes the intended application. There is no runnable front end here yet.

## A first trip through the application

On first launch, choose a language, enter the vessel’s dimensions, draft and air draft, and locate the GPS antenna relative to midship and the centerline. Install the required world basemap, then choose regional charts, optional 3D relief and tide and current data. Show download size, available space and installation progress. Allow an interrupted setup to resume.

After setup, open the chart offline by default. Let the operator request additional packs on demand. Chart browsing and planning should work without an internet connection or a live vessel feed. When a local Signal K server is available, show ownship and instruments with a clear indication of fix quality and data age.

## How the projects fit together

| Project | Responsibility |
| --- | --- |
| **This application** | Own the window, input, screen layouts, settings, vessel profiles and workflows. Coordinate chart actions, live data and alerts. |
| [bbn-chartplotter](https://github.com/bareboat-necessities/bbn-chartplotter) | Provide the C++20 chart engine, rendering, chart queries, layers, overlays, storage and routing capabilities through its public API. |
| [ui-widgets-depot](https://github.com/bareboat-necessities/ui-widgets-depot) | Supply touch controls, marine instruments, icons and day, dusk and night themes. |
| [bbn-charts-packs](https://github.com/bareboat-necessities/bbn-charts-packs) | Publish the catalog and portable prepared chart packs. Offer downloads from published revisions and retain access to installed packs when the catalog is unavailable. |
| [osm-chart-tiles](https://github.com/bareboat-necessities/osm-chart-tiles) | Define and generate BBN’s OpenStreetMap-based nautical vector format, `.osea`. The chart engine reads these charts. |
| [signalk-mini](https://github.com/bareboat-necessities/signalk-mini) | Provide marine protocol libraries and a lightweight shipboard data server that publishes Signal K updates. |

## Integration design

Start from the engine’s [custom UI example](https://github.com/bareboat-necessities/bbn-chartplotter/tree/main/examples/custom-ui) and [SDK documentation](https://github.com/bareboat-necessities/bbn-chartplotter/blob/main/docs/facade/README.md). Pin compatible dependency revisions while the SDK evolves.

- **Display.** Use C++20, SDL2 and Vulkan. Link `BBN::ChartEngine` and `BBN::ChartEngineSDL`. Compose widgets over the chart in one application window. Give open controls first access to input so dragging a slider cannot pan the chart.
- **Charts.** Send actions through the engine facade and handle progress, completion and errors asynchronously. Keep chart decoding, pack storage and rendering in the engine. Extend the public API upstream where needed.
- **Vessel data.** Initially connect to a separate signalk-mini server over Signal K WebSocket. Track source, timestamp, units and validity for each reading. Feed instruments and engine navigation updates from the same state. Keep device connections and marine protocol parsing in signalk-mini.
- **Loss of data.** Mark stale readings, distinguish a last known position from a current fix and reconnect in the background. Keep the chart responsive during reconnects and pack installation.

## Development roadmap

| Milestone | What to demonstrate |
| --- | --- |
| 1. Chart and controls | Open an installed chart, pan and zoom, inspect an object and switch day, dusk and night modes. Verify touch and mouse input on the same screen. |
| 2. Setup and offline use | Complete the wizard, recover an interrupted installation and restart with networking disabled. Restore the vessel profile, installed charts and last viewport. |
| 3. Live instruments | Replay a recorded Signal K stream. Show position, course, heading, speed, depth and wind. Disconnect and reconnect the stream to verify stale-data handling. |
| 4. Passage planning | Create and edit waypoints and routes, record tracks and inspect available depth, bridge clearance, tide and current information. Identify missing coverage and uncertain results. |
| 5. Underway tools | Add AIS target inspection, anchor watch, alarms and a man-overboard workflow. Test acknowledgement, loss of input and recovery with recorded scenarios. |
| 6. Platform validation | Package for Debian amd64, Raspberry Pi arm64 and Windows amd64. Measure startup, frame times, memory and storage activity on Pi 4 and Pi 5 using the same prepared packs. |

The first milestone should run with local chart data and no server. This lets contributors test the chart and controls before configuring any onboard equipment.

## Chart limitations

Preserve source attribution, coverage limits and navigation warnings in the application. Community OSEA charts are evaluation data. Unknown depths and missing clearance information must remain visible as unknown. A proposed route does not establish safe passage.

# Chart instruments

Open **Settings → Instruments**, or tap a gauge or number beside the chart.
Choose **Gauges** or **Numbers**. Each workspace has its own order.

1. Tap a row to replace the instrument, or use **+ Add gauge** or **+ Add reading**.
   The picker offers installed equipment and omits readings already on that panel.
2. Use the up and down arrows to move a row. The first row appears at the
   top left. In a grid the order runs across each row before continuing down.
   The red × removes an instrument. Keep at least one on each panel.
3. Choose **Save** to apply both panels. **Cancel** discards both drafts.
   **Defaults** restores just the selected tab, pending **Save**.

![Six readings in the touch editor with move and remove controls](instrument-layout.png)

![Gauge picker with instrument names and units](instrument-picker.png)

## Chart + Gauges

Choose one to four gauges. The default pair shows speed over ground and
apparent wind. To give a dial more space, remove others from this panel.
The chart keeps its camera when switching workspaces.

![Four gauges showing apparent wind, true heading, depth and turn rate](instrument-gauges.png)

## Chart + Data

Choose one to six numbers. The default readings are speed over ground,
true course over ground, depth and apparent wind speed. Portrait mode
places the readings below the chart.

![Six numeric instruments beside the chart](instrument-numbers.png)

![The same ordered readings in portrait](instrument-portrait.png)

## Readings and references

| Source | Gauges | Numeric choices |
| --- | --- | --- |
| GNSS | Speed over ground, course over ground | SOG, COG, horizontal accuracy, HDOP, satellites used, vertical speed |
| Speed transducer | Speed through water | STW |
| Depth sounder | Depth | Depth |
| Wind transducer | Apparent wind and true wind, each with angle and speed | Apparent speed and angle, true speed and angle, true and magnetic wind direction |
| Compass and motion sensors | True heading, magnetic heading, rate of turn, heel, artificial horizon | True and magnetic heading, rate of turn, roll, pitch, magnetic variation and deviation |

[Boat data](../vessel-data.md#touch-setup) controls receiver selection and depth offsets.
Changing a layout leaves those settings alone.

- **DEPTH** is relative to the transducer. **BELOW KEEL** and **BELOW SURFACE**
  include the active receiver's correction. The number and gauge use the same reference.
- **°T** and **°M** identify true and magnetic bearings. **EST** marks a derived
  value, including true heading computed from magnetic heading, position and
  the magnetic model. Course over ground stays separate from heading.
- Wind angles are relative to the bow, negative to port and positive to
  starboard. Wind direction is a bearing. Speed, distance and depth use the units
  from **Settings → Display and units**. Turn rate
  is shown in degrees per minute.
- A dash indicates a missing reading. A live source that stops refreshing
  can show **STALE** before the selector clears it. Replay follows the recorded timeline.
- Session equipment switches hide the affected instruments and mark their
  saved rows **OFF**. If all rows are hidden, the panel shows SOG for that
  session. The saved order returns when the equipment is enabled.

## Implementation and captures

The helm stores the two lists of stable IDs in `mode.instruments.json` beside
the display preference. Invalid layouts fall back to defaults. Saving replaces
the file through a temporary file. No sensor values are written to it.

The catalog in [layout.cpp](../../src/ui/instruments/layout.cpp) defines units,
precision and gauge choices. The [bindings](../../src/ui/instruments.cpp) update
the visible widgets from the selected vessel snapshot. Every numeric tile uses
`uwd::NumericDisplay` or its `BearingDisplay` subclass.

These are native SDL captures with simulated readings. The software test
renderer uses a chart placeholder. Run the interaction test in an empty
directory to reproduce the captures as BMP files.

```sh
SDL_VIDEODRIVER=dummy LC_ALL=C BBN_CAPTURE_INSTRUMENTS=1 /path/to/build/helm-tests --instruments
```

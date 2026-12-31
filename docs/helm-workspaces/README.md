# BBN helm workspaces

Five design references for the next BBN front-end skeleton. Each shows an 800 × 480 layout at double pixel density. Chart content and readings are simulated. The three example palettes are interchangeable across layouts.

This design commit contains mockups and an implementation brief only.

### Home

![BBN-Helm-Home.png](BBN-Helm-Home.png)

### Display mode selector

![BBN-Display-Mode.png](BBN-Display-Mode.png)

### Chart · Day

![BBN-Chart-Day.png](BBN-Chart-Day.png)

### Chart + Gauges · Dusk

![BBN-Gauges-Dusk.png](BBN-Gauges-Dusk.png)

### Chart + Data · Night

![BBN-Data-Night.png](BBN-Data-Night.png)

## Implementation prompt

Work in bareboat-necessities/bbn-chartplotter-front-end. Check out the head branch of this PR and continue the implementation here. Read README.md, CMakeLists.txt, src/main.cpp, tools/capture.sh and the workflows. Inspect the five reference images in docs/helm-workspaces/. Preserve existing work and keep the references separate from actual application captures.

Build the next runnable native C++20, SDL2 and UI Widgets Depot front end. Keep the existing software renderer and camera-only chart API for this task. Use real interactive UI components. Draw a deterministic, clearly labeled placeholder chart. Do not use screenshots as application backgrounds, embed HTML or add a web runtime.

1. Open on Home. Match the reference hierarchy, spacing, colors and icon shapes. The large launchers are Chart, Chart + Gauges and Chart + Data. The secondary row contains Autopilot, Anchor Watch, Display Mode, Settings and Power Off. Use scalable marine icons from UI Widgets Depot where available. Keep reusable controls in that library and boat-specific workflows here.
2. Use one window, a shared chart camera and a shared simulated instrument model. Chart fills the available workspace. Chart + Gauges uses about 60% chart and 40% instruments with SOG and apparent wind dials. Chart + Data uses about 80% chart and 20% numerical data with SOG, true COG, depth and apparent wind speed, including units. Move panels below the chart in portrait. Preserve the chart center, zoom and readings across layout changes, resizing and visits to Home.
3. Keep Home, the active display mode and a distinctive red MOB button in consistent positions across screens. The home Display Mode icon and header shortcut open the same Day, Dusk and Night selector. Apply the chosen palette to every panel, including the placeholder and gauges. Each layout must support all three palettes independently. Persist the selected theme across restarts.
4. Implement touch, mouse and keyboard navigation, accessible focus, Back/Escape, zoom controls, pan and reset view. Avoid passing panel gestures to the chart. Keep controls comfortably sized and labels readable on 800 × 480 and 360 × 640 displays. Avoid constant redraw when idle.
5. Keep DEMO and simulated-data labeling visible. Autopilot opens a simulated control panel in standby. Anchor Watch opens a setup panel with a simulated center and editable radius. MOB immediately marks the simulated position and opens a prominent demo alert, with a deliberate clear action. Settings opens display preferences. Power Off shows a cancelable confirmation and simulates shutdown only. Never issue real equipment commands, transmit alerts, arm a real watch or shut down the OS. Do not add live sensor connections, real chart rendering, downloads or routing in this change.
6. Add deterministic tests for layout switching, shared state, theme persistence, input handling and demo actions. Preserve existing Linux and Windows AMD64/ARM64 builds and reliability checks. Extend CI captures to show all three layouts, Home and the mode selector at 800 × 480, plus portrait and larger-screen examples. Include a short video of mode changes and verify that rendering and input work after resizing.
7. Build, run CTest and the applicable reliability checks, inspect the captures for clipping or overlap, fix regressions, then update this PR with actual native screenshots, video, test results and any unverified platforms. Update the README to match the implemented controls. Leave the PR open for review.

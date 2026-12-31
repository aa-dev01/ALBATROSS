# Prism · The impossible photograph

One aircraft flies the same minute nine times. Move the gust front by six metres between runs. Keep the pilot commands, switches, seed, starting pose, drive and all other weather settings fixed. Then put every aircraft at the same instant in one camera.

![The nine trajectories through the turn](evidence/prism-clean.png)

## Try it without a build

Download [the standalone Prism replay](evidence/prism.html) from GitHub using **Download raw file**. Open it locally. It starts at the same peak as the native app. Select **First 1 m · +24**, press **Play**, then compare **+12 m** and **+24 m** at **Peak spread**. The orange path is the reference. The dashed segment runs from the selected flight to the reference. **Widest pair now** always refers to the whole group.

Drag horizontally to rotate or choose **Overhead** for north up. The symbols follow the projected flight paths. Their sizes and orientations help identify tracks. The numerical bank angle comes from the model. The diagram automatically fits the last five seconds of history and projects a 25 m grid at 300 m ASL. Distances include altitude.

The [generator](../tools/prism.py) reads all 108,000 positions from `--sweep`. For every tick it independently checks all distances to the reference and the maximum of 36 pairs against the CSV. It keeps every tenth tick for a 20 Hz replay, plus the first tick, the +24 m path's first one-metre gap and the peak. Those two events fall between the regular display samples. The exported positions and distances are rounded to millimetres and bank to 0.01°. These display resolutions say nothing about physical uncertainty.

After [portable setup](CLOUD.md), run `python3 tools/prism.py` to recreate the nine flights and compare the page byte for byte. Use `--output runs/new-prism.html` with a fresh name to inspect an alternative. The [viewer test](../tests/prism_viewer.py) checks the landmarks, rejects malformed or inconsistent data and verifies the archive. The native deck below runs the simulation at 200 Hz and lets you branch.

## Take the controls

Run `./fly prism` in the project root. If necessary this creates `runs/ocean.alb`. The app reconstructs the reference, computes eight alternatives and pauses at the widest spread. **Esc** cancels computation. The default opening tick is 10,753 for the supplied seed.

1. Click the **−12 m** or **+24 m** chip by **Spread**. These two paths are farthest apart at this instant. You can also click near an aircraft centre, click a row, or use the left and right arrows. Overlapping flights are easiest to select from the rows.
2. Press **X** for Solo and **X** again to rejoin. Drag to orbit and scroll to zoom. **R** restores framing. **F** expands the view and **C** hides the instruments. **G** toggles five seconds of recorded history. Colours identify the gust position. The reference stays gold in the group. The tracks are visual aids.
3. Choose **+24 m** and click **First 1 m gap**. This returns you to 2.545 s. **Space** plays. Click or drag on the chart to scrub, then use **,** and **.** for 5 ms steps. **K** returns to the widest spread. The ordinary timeline retains events from the reference.
4. **F5** or **Save** records the complete selected flight as a new `runs/prism-*.alb`. **Fly selected** preserves the original and saves a non-reference selection before taking control. It then verifies and reconstructs the selected prefix, pauses and leaves its original future as the ghost. Press **Space** to fly. The signed offset remains in the header and on the deck. A new manual branch gets its own file after you fly.
5. Press **4** to open or leave Prism on an unshifted recording that contains a gust front. From the shell use `./fly prism runs/ocean.alb`. A saved shifted flight opens normally with `./fly --replay FILE` or `./fly blackbox FILE`. To start another sweep, return to the unshifted source.

The inspector and Solo view follow your selection. Black box, audio, Chase, Attitude and Track follow the reference until you take control or open a saved alternative. A flight stops at the original final tick or the first clearance below one metre. After a flight ends it leaves the group. Scrub back to select a flyable point.

![Prism at the widest spread with the +24 m path selected](evidence/prism-peak.png)

## Read the result

The solid curves measure three-dimensional distance to the reference, including altitude. The dashed curve shows the largest pairwise separation at each tick. The two chips by the instantaneous spread identify that pair. The **Widest** button searches the interval when all nine flights are present. The plot samples long histories for display. Event navigation and CSV output use every tick.

For the Ocean demo, seed 26061948, all nine flights completed 12,000 ticks. At 53.765 s the −12 m and +24 m flights were **89.154 m apart**. The first was 29.412 m from the reference and the second 62.469 m. The two distances are measured along different directions in space. At the same instant the +12 m flight was just 1.322 m from the reference. The effect of a larger shift can be smaller at any given tick.

The first motion and packet differences use [Black box comparisons](blackbox.md). They respond to even tiny numerical changes in the tails of a Gaussian gust. The first metre is a separate observer landmark. None of these markers is a flight qualification threshold.

## What changes in each integration

The [world field](../world/ocean.cpp) subtracts the signed shift from the coordinate normal to the front. That normal points 0.8 east and 0.6 south. An offset of +6 m translates the gust 4.8 m east and 3.6 m south. The offsets are −24, −18, −12, −6, 0, +6, +12, +18 and +24 m. The front is active only on ticks where the original switch was on. Terrain, thermals, storm and random channels are unchanged as functions of position and time. Once the aircraft move apart, they sample different parts of those fields.

[Prism](../world/prism.cpp) uses the validated source for zero and fresh JSBSim instances for the other eight. It advances in batches, preserving admitted controls. The renderer uses the poses as recorded, with no artificial spacing. A shared camera fits the group, so zoom can change during playback. Models can intersect or hide one another. The alternatives do not share wake, collide or interact. The synthetic displacement range illustrates sensitivity of the [Ocean model](ocean.md). It has no probability weights or calibration to a particular storm or UAV. The coloured alternatives omit the reference aircraft's self-shadow pass.

## Reproduce the evidence

```bash
./fly --sweep runs/ocean.alb > build/prism-report.csv
SDL_VIDEODRIVER=offscreen ./fly prism --snapshot build/prism.bmp 10753
ctest --test-dir build/native --output-on-failure
ctest --test-dir build/core --output-on-failure
```

The CSV contains one row per present aircraft per tick, with signed shift, local east and north, altitude above sea level, bank, clearance, distance to reference and group spread. Distances use the scene's local tangent-plane approximation. The original seed produced 108,000 rows plus the header. Native and standalone exports agreed byte for byte. Independently recomputing the 36 separations per tick from the CSV found the same peak. The local outputs are `runs/prism.csv` and `runs/prism.mp4`. For another movie use [the export pipeline](tempest.md#reproduce-the-recording-and-movie) with `--render-prism`, the Ocean source and fresh filenames. The 25 fps export uses every eighth tick and can miss the precise peak.

[Simulation checks](../world/checks.cpp) exercise the normal direction, unchanged prefix, independent noise, electric drive, branch reconstruction and Black box replay. [Tape checks](../tests/recordings.py) cover invalid extensions and the timed world prefix. The [desktop harness](../world/deck_checks.cpp) selects the projected −12 m aircraft, saves it, isolates it, checks the narrow layout, scrubs, returns to peak separation and flies from the +18 m recording. The next tick matches the unbranched member exactly.

The [separate Level 0 regression](evidence/level0-after-prism.json) uses the original blocking echo fixture. The ensemble has no firmware connection. No later level gate is implied.

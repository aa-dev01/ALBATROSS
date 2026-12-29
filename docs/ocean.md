# The Invisible Ocean

A gust reaches the right wing first. The aircraft starts rolling left. Less than a second later the strongest part of the gust is under the left wing and the roll reverses. The bank angle is still negative. Watch the difference between **which way the aircraft is tilted** and **which way it is turning about its nose**.

## Fly it

From the repository root, run `./fly ocean-demo`. The first launch records a minute over Berlin using seed 26061948. The exercise holds 65% throttle with centred axes, except for fixed roll inputs of +0.06 and −0.06 during seconds 24–25 and 25–26. All inputs are independent of aircraft state.

1. Press **K** to jump to the largest absolute air roll with **Wing gradient** enabled. In this recording it happens at tick 717. Press **,** and **.** to move in 5 ms increments. Click the wingtip plot to go back to 2.8 seconds and play at ¼ speed.
2. **I** hides or shows the flow. Scroll back over Chase to see the columns and drag to rotate. Cyan marks rising air, orange marks sinking air. **R** restores the camera. **P** cycles the available plots.
3. **3** opens a horizontal slice at aircraft altitude. Hover for the local reading. T1 through T4 mark nominal thermal cores. Zoom in to resolve smaller features. The slice interpolates a finite grid. The hover probe queries the field directly.
4. Choose **Take control**, switch off **Wing gradient**, and step once. The probes keep measuring. The aerodynamic correction is now disabled. The original track remains available as a ghost. Use **F5** for a separate recording.
5. For a fresh manual flight, launch `./fly ocean` and press **Space**. Use short taps. There is no automatic trim.

![A wide view through the moving air](evidence/ocean-wide.png)

![A horizontal slice of the wind field at the Cub's altitude](evidence/ocean-track.png)

## Repeat the pilot inputs

Run `./fly blackbox runs/ocean.alb` after opening the demo. This starts a full replay with **Wing gradient** removed in B. Press **X** to split the view. Click the timestamp and enter **717**. Select **A** and **B** in the Wing panel to inspect each profile. The chart menu includes tip speeds, air roll, body roll and bank. The source flight supplies the audio.

![Airflow across the span at 3.585 seconds](evidence/ocean-wing.png)

| Time | Left tip, m/s | Right tip, m/s | Air roll, °/s | Body roll, °/s | Bank A | Bank B |
|---:|---:|---:|---:|---:|---:|---:|
| 2.800 s | +2.76 | +4.53 | −9.57 | −8.41 | −5.67° | −1.36° |
| 3.585 s | +4.34 | +2.05 | +12.50 | +11.13 | −7.05° | −0.32° |
| 10.000 s | +0.21 | +0.61 | −2.15 | −8.02 | −31.66° | −16.53° |

Tip speeds and rates are from A. At tick 1 both flights sample identical wind at all stations. The switch differs at tick 1 and motion and the probe first differ at tick 2. As the paths diverge, the aircraft encounter different parts of the same field. At tick 2000 their bank angles differ by 15.13°. This is a result for this surrogate, seed and input history.

![Synchronized views at 10 seconds](evidence/ocean-split.png)

## What moves the Cub

[The world](../world/world.cpp) samples the field at the start of each 5 ms interval using the incoming pose. Motion in the row is the result at the end of that interval. Both views use the same field time. The map uses the displayed altitude and previews pending switch edits. The 3D ribbons follow instantaneous streamlines. Pulses indicate direction. They are visual aids, with no integrated parcel history. Dashed rings show each isolated thermal's nominal radius. The summed field can rise or sink across that boundary.

[The synthetic field](../world/ocean.cpp) adds four translating columns and a separately switchable oblique gust front to the existing weather. They translate 3.8 m/s east and 1.1 m/s north. A seed offsets the pattern. With terrain enabled, height is relative to bare ground. Otherwise the field uses the 50 m datum. Both additions fade out at the ground and at 760 m above it.

For a column of radius R, let q be horizontal distance squared divided by R². Upward flow is proportional to (1 − q) exp(−q) times a squared sine in height. The sinking skirt balances the rising core over an infinite flat plane before the numerical cutoff at q = 36. Radial flow converges below mid-height and spreads above it, with added swirl. That balance does not extend to the combined field over terrain. The gust front is a narrow positive Gaussian with a broader displaced return and a horizontal pulse. These features are prescribed, with no weather forecast or fluid solver.

The model reads the 10.7442 m span from JSBSim. It rotates nine points along the aircraft's right axis into the world, centred on the aircraft reference position. It projects spatial wind onto the aircraft's upward axis. The uniform gust switch contributes to the central translational wind only, since a constant cancels from the fitted slope. The **UP** instrument uses Earth vertical and includes uniform gusts. It can differ substantially from the centre of the **BODY UP** profile in a pitched or banked aircraft.

For signed rightward station distances y and measured body-up components u, the equivalent air roll is **−Σ(y u) / Σ(y²)**. Positive air roll corresponds to more upward flow on the left. The calculation uses equal station weights. In both [generated model files](../dynamics/CMakeLists.txt), the side-force and roll-damping terms use aerodynamic roll rate minus the enabled air roll. JSBSim still computes the forces, moments, body rates and orientation. No angular velocity is written into the aircraft state.

The equivalent rolling gust approach follows the discussion of spanwise gradients in [NACA Technical Note 4196, p. 8](https://ntrs.nasa.gov/api/citations/19930085027/downloads/19930085027.pdf#page=10). [NASA's Dryden implementation](https://ntrs.nasa.gov/api/citations/20190000875/downloads/20190000875.pdf#page=3) gives additional background on angular gust components. The nine-point fit and weather parameters here are experimental choices. This model cannot establish local panel forces, stall progression, wing bending or damage. There is no calibration against a real UAV. These measurements stay in the host observer.

## Reproduce the checks

```bash
./fly --check runs/ocean.alb
ctest --test-dir build/native --output-on-failure
ctest --test-dir build/core --output-on-failure
```

[Component checks](../world/checks.cpp) cover symmetric and linear wind, a vertical wing, both drives, the thermal height bounds, unchanged controls and reconstruction through the peak. [Recording tests](../tests/recordings.py) corrupt individual readings and the fitted rate. The [desktop test](../world/deck_checks.cpp) jumps to the peak, hides and restores the ribbons, zooms out, opens Track, branches, disables the correction and replays the saved 718 ticks.

The local movie is `runs/ocean.mp4`, 1,500 frames at 25 fps with audio from A. To export another one follow the [Tempest pipeline](tempest.md#reproduce-the-recording-and-movie) with the Ocean tape, fresh output names and `--render-comparison`. The movie displays one frame per eight simulation ticks. Use the tape for the exact peak.

The [Level 0 regression](evidence/level0-after-ocean.json) ran the original blocking echo fixture separately. Its speed reflects idle clock skipping. It cannot establish the performance of continuously running firmware. The aircraft interface remains open.

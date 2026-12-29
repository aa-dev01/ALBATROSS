# Backtrace

Where was the aircraft when its motor stopped delivering power? Start with five sound recordings. Leave the flight path hidden until you have a prediction.

```bash
./fly locate
```

Press **Space** to run the receiver clocks backward. Each circle shows the possible source locations for one microphone at the estimated altitude. A circle appears only when the sphere reaches that altitude. At the end of the sweep the crosshair marks the least-squares estimate. Drag the bottom timeline to inspect the intersection.

![Microphone array with the source estimate](evidence/backtrace-array.png)

## Make the map lie

1. Press **R** to reveal the recorded flight. The orange point marks the end of the last powered interval. The error bars share a scale of at least 20 m.
2. Press **D** to make M2 report the cutoff 20 ms late. Press **Z** to magnify the map. The position looks close in plan view. Check the altitude.
3. Press **D** again to restore synchronization, then **W** to assume still air while keeping the windy recordings. Watch the horizontal error. **W** restores the original model.
4. Press **J** to open [Listening Post](listen.md) at the nearest 5 ms tick to the estimate. Choose **Take control** to branch from that tick. **Esc** or **X** leaves Backtrace without seeking. **X** opens it again from Listening Post.

![Late infield clock and the error hidden in altitude](evidence/backtrace-skew.png)

| Reference conditions | Horizontal miss | Vertical error | 3D miss | RMS timing residual |
| --- | ---: | ---: | ---: | ---: |
| Synchronized, wind modeled | 0.016 m | +0.030 m | 0.034 m | 0.009 ms |
| M2 clock 20 ms late | 0.532 m | +11.817 m | 11.829 m | 0.469 ms |
| Synchronized, wind ignored | 16.429 m | −7.301 m | 17.978 m | 1.538 ms |

The infield station is much closer to the aircraft than the other four. Raising the fitted source increases the distance to that microphone disproportionately. Moving the fitted emission earlier compensates for much of the added travel time at the distant microphones. This explains how the solver can fit five biased times closely and still miss by metres.

![Assuming still air on the windy recording](evidence/backtrace-calm.png)

## What the estimator can see

The renderer synthesizes sound from [the recorded flight](tempest.md). The [inverse solver](../world/locator.cpp) gets synchronized samples, fixed geometry, a sound speed of 343 m/s and an assumed uniform wind. It receives no aircraft coordinates, depletion time or forward arrival table. The tape supplies the answer for the reveal and the state for takeover. The separate WAV command runs without a flight file.

- M1 West, M2 Infield and M3 East retain the original camera locations. M4 North is at (310, 740) m and M5 South at (−240, −955) m in local east and north coordinates. All five are 3 m above the modeled surface. The two new sites are audio-only.
- The [detector](../world/locator.cpp) scans each channel independently. It selects the largest drop in energy of consecutive sample differences across adjacent 75 ms windows. Each strip in the UI is scaled to its own peak and centered on its detection. The white mark is the window boundary. The first difference emphasizes rapid changes in the synthetic motor tone.
- For each candidate position, subtract the [propagation delay](listen.md#what-the-simulation-models) from each detection. Their average gives a candidate emission time. The residual is the root mean square spread of the five implied emission times around that mean. A damped least-squares iteration adjusts east, north and altitude to minimize the spread. The map draws the horizontal slice of each backward sphere, with its center displaced against the assumed wind.
- The detector requires a sixfold energy drop and continuing signal above a small numerical floor. The fit starts at (0, 0, 300) m and reports no consistent source for missing marks, a residual of 10 ms or more, a negative emission time, altitude outside the open interval 60–1500 m ASL, or either horizontal coordinate outside ±2500 m. These are local display limits for this experiment. They are independent of aircraft acceptance tests.
- A common offset on every clock shifts the estimated time equally while preserving the geometry. A relative offset can distort the position. The residual measures agreement under the assumed model. It is not a confidence interval.

This is a synthetic direct-path test. The matching forward and inverse models share the same travel calculation. The detector assumes one dominant cutoff with continuing blade noise. Other abrupt changes can fool it. No calibrated microphone response, environmental interference, echoes or terrain occlusion are included. The fixed starting point and the above-array assumption can miss alternate solutions. The five-seed results say nothing about real-world accuracy.

## Run entirely from PCM

The local checkout contains five 60-second files under `runs/`. Order matters. Use West, Infield, East, North, South. The WAV reader accepts the launcher's canonical dual-mono, 16-bit, 48 kHz PCM format with a 44-byte header. The WAV-only command assumes the default wind of 5.2 m/s east and 1.4 m/s north.

```bash
./fly --locate-wav runs/mic-{1..5}.wav
```

For a fresh experiment use a new temporary directory. The CSV gives the estimate in metres, followed by emission time, RMS residual and the five detections in seconds.

```bash
out=$(mktemp -d)
./fly --record-tempest "$out/flight.alb" 42
for i in {1..5}
do
  ./fly --render-mic "$out/flight.alb" "$i" "$out/$i.wav"
done
./fly --locate-wav "$out"/{1..5}.wav
./fly locate "$out/flight.alb"
```

The [reproduction script](../tools/backtrace.py) runs five seeds, then repeats each fit after inserting 960 silent frames at the start of M2 and trimming the same number from the end. It decodes the reference position from the tape after fitting. Native and standalone reports matched byte for byte here. The [saved report](evidence/backtrace.json) includes the raw estimates and errors. The test suite also removes its private tape before fitting, rejects malformed or silent WAVs and checks an exact replay branch.

```bash
python3 tools/backtrace.py > build/backtrace.json
python3 tools/backtrace.py --app build/core/albatross > build/backtrace-core.json
cmp build/backtrace.json build/backtrace-core.json
```

## Export the 16-second walkthrough

The silent instrument film runs backward through the receptions, reveals the flight, changes the clock, tests the still-air assumption and restores the baseline. This command uses the laptop's NVIDIA encoder.

```bash
set -o pipefail
SDL_VIDEODRIVER=offscreen ./fly --render-locate runs/tempest.alb | \
  ffmpeg -n -f rawvideo -pix_fmt rgba -s 1440x900 -r 25 -i pipe:0 \
    -vf vflip -c:v h264_nvenc -preset p4 -cq 16 -b:v 0 -pix_fmt yuv420p \
    -movflags +faststart build/backtrace.mp4
```

The viewer uses the pinned Dear ImGui build and the deck's existing scaled drawing system. Keyboard shortcuts cover the experiment, including starting and stopping the sweep. Continuous timeline dragging requires a pointer. The custom plots have no screen-reader representation. The CSV provides a text alternative for the underlying estimate.

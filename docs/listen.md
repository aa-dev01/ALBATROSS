# Listening Post

Run `./fly listen` with headphones. The infield camera opens 300 ms after the battery runs out. The microphone is still receiving sound the aircraft made under power. Press **Space**. Listen for the high electric whine to fall away while the lower propeller note continues.

![Infield camera and spectrogram shortly after the battery runs out](evidence/listen-listening.png)

## Try it by ear

For the inverse experiment press **X** or choose **Locate**. [Backtrace](backtrace.md) adds two audio-only stations and estimates the event from the waveforms. **Esc** returns to the listening view.

Choose **Blind test** with sound enabled and replay speed at **1×**. Playback starts four seconds before depletion in the reference flight. The screen hides the camera, instruments and clock. Press **Space** when you hear the change or **Esc** to cancel. A positive **MARK** means your keypress came after the predicted arrival. Your reaction time and audio device latency are included. There is no pass threshold.

A local ten-second headphone mix, `runs/listen-stereo.wav`, pairs Infield on the left with West on the right. It spans 41–51 s with short fades at the ends. Listen at 4.740 s on the left and 6.969 s on the quieter right. Each channel represents a different location on the field.

| Control | Action |
| --- | --- |
| **L** or **Listen** | Open a paused replay of a nonempty recording or leave the listening view |
| **← →** or a station row | Move the camera and microphone together |
| **J** / **K** | Jump to the power cut / first replay tick at or after its arrival |
| **P** | Switch between the selected spectrogram and three peak waveforms |
| Click the plot | Seek on the receiver timeline |
| **Wind on** / **Still air** | Pause and recompute the sound paths for the same flight |
| Wheel / **R** / **C** | Zoom the tracking lens / reset zoom / toggle a clean view |
| **V** | Mute or unmute |
| **Take control** | Branch at the camera time with the original weather |

Use `./fly listen runs/ocean.alb` to inspect another recording. Without a recorded depletion event, the station rows show range and pitch shift. Event jumps and the blind test require a suitable cutoff. Listening Post omits lightning flashes. Set `ALBATROSS_NO_FLASH=1 ./fly listen` to suppress them in the regular storm view after takeover too.

## One electrical event

The reference [Tempest](tempest.md) flight exhausts its charge at the end of tick 8,945, **44.725 s**. The first interval with zero shaft output ends at 44.730 s. The windmilling propeller keeps making sound. The infield WAV loses its roughly 402 Hz motor component while the blade tone remains near 53 Hz just after arrival.

| Microphone | East, north (m) | Range at cutoff | Delay with wind | Arrival | Wind effect on delay |
| --- | ---: | ---: | ---: | ---: | ---: |
| M2 Infield | 60, −340 | 346.07 m | 1.0154 s | 45.7404 s | +6.45 ms |
| M3 East | 1120, 60 | 1039.98 m | 2.9874 s | 47.7124 s | −44.61 ms |
| M1 West | −850, −60 | 1097.56 m | 3.2438 s | 47.9688 s | +43.89 ms |

Each microphone is 3 m above the local surface. The map shows where the wavefront intersects a nominal plane 53 m above sea level. The arrival calculation uses each microphone's own height. **K** rounds forward to a 5 ms replay tick, so Infield lands at 45.745 s.

![Three receiver waveforms on the flight clock](evidence/listen-waves.png)

## What the simulation models

The [source and propagation code](../world/acoustics.cpp) synthesizes one phase-continuous 48 kHz mono signal from shaft speed and load. Blade components occur at 2, 4 and 6 times the rotation frequency. Electric motor components at 14 and 28 times that frequency scale with shaft power. Piston recordings use throttle as a load proxy. These are sound design choices. The signal has no calibrated sound pressure level.

For each emission time, let **d** point from aircraft to microphone. Solve `|d − w τ| = 343 τ` for the positive travel time τ in seconds. The uniform experiment wind **w** is 5.2 m/s east and 1.4 m/s north, or zero in still air. It is independent of the recorded weather. Add τ to emission time and interpolate the inverse map at each receiver sample. This changing delay produces Doppler shift. Gain falls with range as `min(0.82, 206 / max(1, range_m))`. The model includes only the direct aircraft sound. It omits reflections, obstructions, refraction, rain and thunder.

For background on propagation delay see [NASA Langley, Aircraft Flyover Noise Simulation, p. 10](https://ntrs.nasa.gov/api/citations/20080042292/downloads/20080042292.pdf#page=10). [NASA Glenn's Doppler explanation](https://www.grc.nasa.gov/www/K-12/airplane/doppler.html) describes the moving-source effect.

The [display](../world/listener.cpp) averages groups of four receiver samples, then uses a 512-point Hann-windowed FFT at 12 kHz every 40 ms. Bins are 23.4375 Hz apart. Waveforms show absolute peaks per 5 ms. The displayed frequency bins are coarser than measurements from the exported WAV.

![East station near the incoming cutoff](evidence/listen-east.png)

## Reproduce the exports

The launcher prepares `runs/tempest.alb` on first use. These commands use fresh filenames. Each WAV contains the selected mono microphone in both channels as 48 kHz, 16-bit PCM. The file begins with silence until the first signal arrives and ends at the recording boundary. The CSV includes all emission intervals, even when a sound arrives after the WAV ends.

```bash
mkdir -p build
./fly --arrivals runs/tempest.alb > build/arrivals.csv
./fly --render-mic runs/tempest.alb 2 build/infield.wav
SDL_VIDEODRIVER=offscreen ./fly listen --snapshot build/post.bmp 9005
```

For the 25 fps Infield movie, pair the camera feed with microphone 2. The [Tempest guide](tempest.md#reproduce-the-recording-and-movie) describes the raw frame format.

```bash
set -o pipefail
SDL_VIDEODRIVER=offscreen ./fly --render-listen runs/tempest.alb | \
  ffmpeg -n -f rawvideo -pix_fmt rgba -s 1440x900 -r 25 -i pipe:0 \
    -i build/infield.wav -vf vflip -c:v h264_nvenc -preset p4 -cq 19 -b:v 0 -pix_fmt yuv420p \
    -c:a aac -b:a 192k -movflags +faststart build/infield.mp4
```

The native and standalone builds produced byte-identical CSV and microphone files on this host. The deck test switches stations, runs the blind test, checks audio submission, changes wind, jumps to East and takes control. One step later the saved branch matches the reference at tick 9,544. The [echo regression](evidence/level0-after-listen.json) checks the board separately. Listening Post adds no aircraft-side code.

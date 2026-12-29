# Iron Bird · How old is that measurement?

Run `./fly iron`. The bench opens 12.500 seconds into the Tempest recording. A bright line marks the cursor. The shaded band marks the five seconds when the inlet is blocked.

![Pitot tube at tick 2500](evidence/iron-pitot.png)

**The packet is 20 ms old. The total pressure last saw the outside air 3,505 ms ago.** The instrument continues to send valid packets. The static port follows the descent while the total line holds its previous pressure. The difference goes negative even though the simulated aircraft is still moving forward.

1. Press **D**. The orange trace recovers without moving the aircraft. Press **D** again to restore the blockage.
2. Select **Total** and then **Static**. One line stays nearly flat while the other climbs. Small changes in trapped pressure readings come from the simulated transducer noise.
3. Press **G**. The cursor moves to tick 1,799, the last open tick. Step with **.** to tick 1,800. The arriving sample still predates the blockage. The first blocked sample arrives at tick 1,804.
4. Choose **Take control** to fly from the cursor. This reconstructs the original world and its recorded hazards. Bench switches and diagnostic readings stay in the observer.

The [model](../world/iron.cpp) and [instrument list](../world/iron.hpp) describe provisional test equipment. They make no commitment about flight hardware, sensor buses, firmware or timing requirements. This replay never sends its reference data to the ZedBoard. Its auxiliary models cannot change the path or the saved flight.

## Run another experiment

Open an existing tape with `./fly iron runs/berlin.alb` or press **T** after recording at least one tick in the deck. The bench pauses at that tick. **T** or **Esc** returns to the deck and discards the bench settings. **E** exports them first if you want to keep them. Use **F5** for a copy of the flight itself.

| Control | Action |
|---|---|
| **1–8**, **↑ ↓** | Select an instrument |
| **← →** or click a value | Select a component |
| **D** | Toggle the selected fault at its scheduled time |
| **X** | Start that fault at this tick for five seconds, replacing its previous window |
| **J**, **K**, **G** | Go to the start, midpoint or origin of the displayed sample |
| **Z** | Cycle through 10 seconds, 500 ms and the full recording |
| **Space**, **,** and **.** | Play or pause, step back or forward by 5 ms |
| Click the plot | Seek to the indicated tick |
| Drag the aircraft, wheel, **R** | Orbit, zoom, reset the camera |
| **All off**, **Restore** | Disable injections while keeping their times, or reset the bench |
| **H** | Show controls |

The bench is silent. The cyan trace is the current reference. Orange shows what the virtual instrument has delivered by that tick. The difference includes transport delay, filtering, sampling, quantization and noise. To isolate one failure, replay the same flight with that one switch changed. Pausing, seeking and rebuilding preserve each noise stream.

### Can a held position still look plausible?

Press **5**, **D**, **K** from a fresh bench. At 26.500 s the last received fix is 2.700 s old. The display retains its coordinates in grey. The trace has a gap. The first missed update reaches the receiver at tick 4,824, and a fresh fix arrives at 5,824. A valid sample before the outage is held from tick 4,760.

![Missing GNSS fixes in the bench](evidence/iron-gnss.png)

### What does a loose mount look like?

From the previous example press **4**, **X**, **Z**. The plot spans half a second. Only the down axis has the added vibration. Use **→** to check the other axes.

![Down-axis vibration appearing when the mount comes loose](evidence/iron-vibration.png)

### Can the motor lose power with its own switch off?

Choose **All off**, then **7**, **D**, **K**. The battery has a second consumer. Switch to **8** without changing the time. The motor shares the remaining power. On Tempest at 17 s, the loaded supply reaches 155 A and shaft power drops from 31.20 kW to 26.79 kW. The load ends at 21 s. The charge it used is gone. The first zero shaft-power tick moves from 8,946 to 8,641, a difference of 1.525 s. Recorded RPM and the original flight trajectory remain fixed.

## Provisional instrument settings

Tick 1 is at 5 ms. Samples are taken on positive multiples of the period and published after the stated delay. Every injection lasts 1,000 ticks, including its start and excluding its end. Only the pitot blockage starts enabled. A short tape can end before a scheduled fault or the first reading.

| Key / mask bit value | Instrument and three CSV fields in order | Rate and delay | Default start and effect |
|---|---|---|---|
| 1 / 1 | Pitot differential, total, static in Pa | 50 Hz, 20 ms | 9 s, trap total pressure |
| 2 / 2 | Barometer pressure, error at acquisition, imposed offset in Pa | 25 Hz, 30 ms | 9 s, draw the line toward a +165 Pa offset |
| 3 / 4 | Gyro roll, pitch, yaw rates in °/s | 200 Hz, 5 ms | 16 s, add 1.2 °/s of roll bias each second |
| 4 / 8 | Accelerometer down, forward, right in m/s² | 200 Hz, 5 ms | 8 s, add 2.4 m/s² peak at twice shaft frequency |
| 5 / 16 | GNSS local east, north, altitude above sea level in m | 5 Hz, 120 ms | 24 s, suppress fixes |
| 6 / 32 | Aileron position, demand, demand minus position in % of travel | 200 Hz, zero transport delay | 23 s, lock the linkage |
| 7 / 64 | Battery terminal V, A, estimated temperature in °C | 200 Hz, zero transport delay | 16 s, give a 12 kW auxiliary load priority |
| 8 / 128 | Motor shaft kW, torque in N m, heat in kW | 200 Hz, zero transport delay | 8 s, reduce efficiency from 91% to 68% |

- Air data uses JSBSim total and atmospheric pressures. Total and static time constants are 80 and 35 ms. The barometer has a separate line with a 120 ms time constant, increasing to 550 ms during the leak. Pressure resolution is 0.25 Pa. Negative differentials are preserved without conversion to speed.
- The gyro uses JSBSim body rates relative to Earth. The accelerometer uses body specific force, with positive axes forward, right and down. Its listing puts down first for the vibration experiment. There is no mounting lever arm or structural resonance model. GNSS adds bounded position errors to the existing Berlin coordinates. It does not simulate satellites.
- The aileron reference is the recorded linkage. The test linkage follows the recorded roll command after three ticks, with 1.2% play and a 250% travel-per-second rate limit. Its position moves the 3D ailerons on the bench.
- Battery and motor require an electric flight. Two copies of the [pack law](../world/tempest.cpp) run at the recorded applied throttle. The second can divert power to the auxiliary load and dissipate extra conversion losses. Temperature uses a single thermal mass of 24 kJ/K and 30 W/K cooling to 20 °C. Torque is shaft power divided by recorded angular speed, reported as zero at standstill. Both tests follow the same recorded RPM history without mechanical feedback or thermal derating.
- The noise, offsets, thermal coefficients, fault magnitudes, fitting locations and delays are synthetic. The bench recomputes its inputs when loading a verified flight. The original deck airspeed channel retains its own hazards.

## Reproduce the CSV

**E** or **CSV** writes `runs/iron-XXXXXX.csv`. Keep the source tape alongside it. The eight rows per tick are always in the table order above. Each row carries the entire decimal mask and that instrument's start tick, even when disabled. Add the bit values to combine faults.

```bash
./fly --iron-csv runs/tempest.alb 0 > build/baseline.csv
./fly --iron-csv runs/tempest.alb 255 > build/all-faults.csv
# The GNSS and loose-mount example above
./fly --iron-csv runs/tempest.alb 24 1800 1800 3200 5300 4800 4600 3200 1600 > build/two-faults.csv
```

Omitting the mask uses 1. Supply either all eight start ticks or none. To repeat an exported experiment, read the mask and starts from the first eight data rows. For example, in Bash with the same build and source recording,

```bash
report=build/two-faults.csv
read -ra schedule < <(awk -F, 'NR==2 {printf "%s",$15} NR>=2 && NR<=9 {printf " %s",$16} NR==9 {print "";exit}' "$report")
./fly --iron-csv runs/tempest.alb "${schedule[@]}" | cmp "$report" -
```

- `injection` marks the scheduled interval at the current tick. `affected` marks a sample taken during that device's own injection or a dropped fix. Recovery tails and effects from another device can persist with this flag clear.
- `available` means a reading has arrived at least once. `valid` marks a usable packet, including a physically misleading one. Disregard placeholders before the first arrival and for unavailable devices.
- `sampled` is the acquisition tick. `origin` tracks the last outside input to the pitot total line, or the acquisition tick on other channels. It does not track the full history of a filter. The `ref0…2` fields are current references. The `value0…2` fields are the latest delivered values.
- The [component checks](../world/checks.cpp) cover timing, pressure response at constant ambient pressure, channel isolation, invalid fixes, linkage motion and power balance. The [desktop rehearsal](../world/deck_checks.cpp) exports a changed schedule, resets, traces the blockage and verifies the branch through tick 1,800. The [CLI checks](../tests/recordings.py) repeat a custom report byte for byte.

## Export the walkthrough

The silent film shows each instrument for six seconds with one fault enabled at a time. This command uses the laptop's NVIDIA encoder.

```bash
set -o pipefail
SDL_VIDEODRIVER=offscreen ./fly --render-iron runs/tempest.alb | \
  ffmpeg -n -f rawvideo -pix_fmt rgba -s 1440x900 -r 25 -i pipe:0 \
    -vf vflip -c:v h264_nvenc -preset p4 -cq 16 -b:v 0 -pix_fmt yuv420p \
    -movflags +faststart build/iron.mp4
```

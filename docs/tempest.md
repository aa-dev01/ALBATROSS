# Tempest · flying on reserve

**The demo and movie contain lightning flashes.** Run `ALBATROSS_NO_FLASH=1 ./fly tempest-demo` to suppress the light pulses in the simulator. The switch leaves the flight, weather and thunder unchanged.

## Listen to the cutoff

Launch `./fly tempest-demo`. The plane is paused at the first recorded sample. Press **Space**. Use **V** to mute and **P** to alternate between shaft power and airspeed. Drag in Chase to move the sound of the nose across the stereo field. The wheel changes camera distance.

![Electric Cub under load at 13 seconds](evidence/tempest.png)

- **8 to 13 s** · The throttle opens fully. Amber shows the request after the throttle rate limit. Cyan shows delivered shaft power. At 13 s the pack is supplying 155 A at 267.78 V. The motor delivers 37.77 kW of the requested 48 kW. The gap comes from the current limit.
- **18 to 22 s** · The throttle drops to 35%. Listen for the load change against the sound of the rain. The pilot inputs are fixed in advance. A short right and left roll input follows at 24 and 25 s.
- **44.725 s** · Press **K** from earlier in the flight or **J** from later to see the last partial step. The battery ends tick 8,945 empty. It supplied an average of 13.08 kW at the shaft during those last 5 ms. The pack has used 444.51 Wh including losses.
- **44.730 s** · Press **.** once. Demand remains at 31.2 kW. The motor delivers zero. Propeller inertia keeps the blades turning at about 1,799 RPM with 526 N of thrust. Press **Space**. By 60 s the windmilling propeller turns at 311 RPM and produces about 31 N of drag. The readout comes from JSBSim. The 3D propeller is drawn as a swept disc.

![Zero motor output with the throttle still at 65 percent](evidence/tempest-cutoff.png)

## Change one thing

Rewind to 35 s and click **Take control**. Press **Space** and hold **S** for about one second, then release. Keep the storm active. Compare your cyan power trace with the original violet trace around 45 s. The branch inherits the remaining charge, propeller speed, switch states and control positions at the fork. The battery drains according to the new input. The original still follows its recorded inputs.

Press **3** for Track. The orange ellipses show the storm's rain footprint and the inner core. Cyan and amber arrows highlight rising and sinking air at aircraft altitude. Hover for a local wind sample. To isolate the cell, branch before entering it and disable **Storm cell**. The separate **Wind field**, **Wind gusts** and **Berlin terrain** switches keep their settings.

![The moving storm footprint and the final fraction of charge on Track](evidence/tempest-track.png)

Use `./fly tempest` to start manually with a full pack. The demo starts at 4.3% so depletion fits in a minute. **New flight** preserves the current drive preset, including reserve. **F5** saves a copy. **O** opens the local recordings. A live flight pauses below 1 m clearance as described in the [Berlin guide](berlin.md).

## What the simulation models

**Power.** The [battery model](../world/tempest.cpp) assumes 36 Ah of usable charge, open-circuit voltage of 285 + 100 × charge fraction in volts, 0.13 Ω series resistance, a 155 A current limit and 91% efficiency from terminals to shaft. Each step solves for the lower current that meets demand, caps current at the limit and the remaining coulombs divided by the time step, then integrates electrical energy including losses. At zero charge the model allows no current. The unloaded voltage readout returns to 285 V. There is no regeneration, heat model, avionics load or cell protection model.

The [electric variant](../dynamics/CMakeLists.txt) uses JSBSim's electric engine, the Cub's existing propeller and the original mass distribution. The simulation checks motor power against the pack calculation every tick. RPM and thrust are computed by JSBSim. Battery and motor mass, propeller performance and motor efficiency have no calibration for a real electric conversion or a future UAV. The measured duration is specific to this experiment.

**Weather.** The seed sets the initial position of a synthetic cell. The reference seed 26061948 places the centre 650 m west and 150 m south of the field origin. It travels east at 12 m/s and north at 2 m/s. The wind sampler adds horizontal outflow, sinking air near the core and ascent in parts of the cloud to the existing wind. JSBSim receives a single three-axis velocity at the aircraft each tick. Both wings see that velocity. The cloud and rain envelopes use height over the 50 m reference plane. They do not follow individual roofs.

The [renderer](../world/scene/scene.glsl) samples a three-dimensional density field along each viewing ray down to the visible surface. Cloud texture, shadowing, flashes and streaks affect the view. Rain adds sound and reduces visibility. There is no simulated wet-wing drag, icing, water ingress, lightning damage or rain-induced probe fault. The rain percentage is a local intensity factor.

**Sound.** The [stereo mixer](../world/sound.cpp) uses propeller RPM, motor load, airspeed, camera azimuth and distance, and the storm's position. Five scripted flashes drive thunder with an approximate range delay at 343 m/s. These are synthesized sounds. Live audio follows the latest displayed state with a short playback queue. Pausing or muting clears it. Audio device failure leaves the deck usable in silent mode. The WAV exporter uses the default Chase pose and emits 240 stereo frames per tick at 48 kHz. Neither audio nor graphics can change a recorded step.

## Reproduce the recording and movie

The local checkout contains `runs/tempest.alb`, `runs/tempest.wav` and `runs/tempest.mp4`. Generated files under `runs/` are ignored by Git. Choose fresh output names. The launcher creates the reference demo on first use. Supply an optional unsigned seed after the recording path to move the storm.

```bash
mkdir -p runs
./fly --record-tempest runs/shower.alb
./fly --check runs/shower.alb
./fly --render-audio runs/shower.alb runs/shower.wav
./fly --replay runs/shower.alb
```

The following Bash pipeline uses an offscreen GL context, FFmpeg and NVIDIA H.264 encoding on this machine. Choose another available encoder if needed. The video stream consists of bottom-up RGBA frames at 1440 × 900. Each frame ends an interval of eight simulation ticks, including a final shorter interval if needed. Set `ALBATROSS_NO_FLASH=1` on the frame command for a flash-free export.

```bash
set -o pipefail
SDL_VIDEODRIVER=offscreen ./fly --render-frames runs/shower.alb | \
  ffmpeg -n -f rawvideo -pix_fmt rgba -s 1440x900 -r 25 -i pipe:0 \
    -i runs/shower.wav -vf vflip -c:v h264_nvenc -preset p4 -cq 19 -b:v 0 \
    -pix_fmt yuv420p -c:a aac -b:a 192k -movflags +faststart runs/shower.mp4
```

The 12,000-row reference tape and stereo PCM export matched byte for byte between the native and headless builds on this host. Seed 42 also produced matching recordings across those builds. Video pixels and compressed audio may vary by driver and encoder. The offscreen deck test jumps to battery depletion, switches graphs, mutes audio, opens Track, branches, steps once and replays the saved 8,946 rows. The [Level 0 echo](evidence/level0-after-tempest.json) is a separate regression. The flight computer does not fly this demo.

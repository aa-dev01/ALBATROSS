# Black box · flight investigation

## How old is a fresh packet?

Run `./fly blackbox`. The workspace opens the frozen-probe exercise at 13 s. Flight **A** is the recording. The experiment repeats the pilot inputs with the freeze removed to create **B**. Give the second flight a moment to finish.

![Probe history at tick 2600](evidence/blackbox.png)

At 13.000 s, flight A receives a valid packet stamped 12.960 s. Read **Signal history** from top to bottom.

1. At **10.000 s** the physical sample was 19.543 m/s. Bias and noise added about 0.150 and 0.244 m/s.
2. At **12.960 s** the probe was still holding that 19.937 m/s value, now 2,960 ms old. It attached a fresh timestamp.
3. At **13.000 s** the 40 ms delay line delivered the packet. Its value was **3,000 ms old**. True airspeed had reached 27.484 m/s.

Select **B** in the inspector to examine the corresponding healthy sample. Select **A** again. Click **Packet** under *First difference*, then choose **100 ms** above the plot. The freeze began at tick 2,001. The first different packet arrived eight ticks later at 2,009. Click the physical sample's timestamp to jump back to tick 2,000. The panel now describes the packet delivered at that earlier time.

![The 100 ms window around the first different delivery](evidence/blackbox-delay.png)

Both aircraft fly the same path in this case. Their pilot inputs are fixed and neither pilot responds to the probe. Any difference in motion from this sensor change would indicate an unexpected coupling in the simulator.

## Remove the storm

Open `ALBATROSS_NO_FLASH=1 ./fly blackbox runs/tempest.alb`. If needed, create the tape once with `./fly --record-tempest runs/tempest.alb`. Omitting the environment setting enables lightning flashes in Chase and Black box.

Press **X** for two synchronized views. Drag to orbit, scroll to change distance and press **R** to reset both. Choose **Altitude** in the plot menu. The storm changes the air mass, and this time the paths separate. **K** seeks to the battery event. Step forward with **.** to inspect the first unpowered step. **P** switches between the probe and the electrical ledger. The ledger reports the energy drawn during one 5 ms interval and the cumulative draw. It includes internal and conversion losses.

![The reference electric flight on the left and its storm-free counterpart on the right](evidence/blackbox-split.png)

## Watch the wings respond

Open [The Invisible Ocean](ocean.md) recording. In **Wing**, choose **A** or **B** for the selected flight's nine station readings. **P** cycles the available inspection panels. Select **Body roll**, **Air roll**, **Left tip** or **Right tip** in the graph to track the response. **I** toggles the field in both views.

## Investigate a flight of your own

1. Open a tape with `./fly blackbox runs/<recording>.alb`, or press **B** in the deck once at least one sample exists. The command starts a comparison automatically, preferring wing gradient, freeze, storm, wind field, then the lowest enabled switch bit. The deck button pauses at the current tick and lets you choose the experiment. Inspecting live history enters replay. Use **Take control** to branch back into manual flight.
2. Choose a switch under **Remove from B**. **All ticks** clears it wherever it occurs. Click that control to pin the current tick as an inclusive starting point. Click again to return to the whole tape. The switch must occur in the selected interval.
3. Press **Run B**. The recorder recreates the world with the original seed and drive preset. It retains all pilot commands and other switch settings. Work proceeds in short batches. **Cancel** discards a pending run. The source remains intact.
4. Jump between the first differences or drag over the plot. The **10 s**, **1 s** and **100 ms** buttons change the viewing window. Amber shading indicates where the intervention was active in A. The plot is cyan for A and violet for B. Missing readings leave gaps. Click the timestamp over the aircraft to enter a tick directly. **,** and **.** step by 5 ms. **Space** runs or pauses both flights.
5. **Save B** writes a complete, independently replayable `runs/comparison-*.alb`. **F5** saves A. Save B before changing the experiment or leaving the workspace. Its unsaved result is temporary. **O** opens saved flights. **B** or **Esc** returns to the ordinary deck. The transport, event timeline, audio and **Take control** always follow A. To fly from B, save and open it first.

## Reading the evidence

| First difference | What the comparison examines |
|---|---|
| Switch | First changed input row. Only the chosen switch may differ in this experiment. |
| Packet | Delivery status, or timestamp and speed when both packets arrived. The comparison ignores the hidden contents of dropped packets. |
| Motion | Position, attitude, Earth-relative velocity or body rates. Airspeed can change before motion when the wind changes. |

The comparison uses exact numerical equality at shared ticks. **Same** covers the common interval only. B stops at its first clearance below 1 m or the end of A. The gap is approximate three-dimensional separation in a local tangent plane. A late start preserves the already accumulated effects of the switch.

The wind-axis forces come from JSBSim. The observer transforms the signed lift, drag and side directions into the body frame and projects them through the same camera as the model. The arrows share a reference point, use a compressed length scale and can disappear when tiny or viewed end-on. Read the numerical values in newtons. These are whole-aircraft aerodynamic loads. The overlay cannot locate wing loads or diagnose structural stress.

The [probe history](../world/world.cpp) and aerodynamic values are reconstructed during replay. The existing tape formats stay unchanged. These additional observer values are separate from the sensor packet and have no connection to aircraft firmware or FPGA signals. The shortest measured interval is one world tick. There is no interpolation of sub-tick events.

## Capture and verification

```bash
SDL_VIDEODRIVER=offscreen ./fly blackbox --snapshot build/inspection.bmp 2009
ctest --test-dir build/native --output-on-failure
ctest --test-dir build/core --output-on-failure
```

The desktop harness uses isolated temporary recordings. It compares rendered frames, saves B, seeks to a changed packet, jumps to a source sample, branches A and verifies an exact typed tick. The headless tests check the delay line, thaw, dropout, force axes, unchanged pilot commands, later interventions and rejection of a corrupted prefix. The [separate blocking echo regression](evidence/level0-after-blackbox.json) uses the original fixture.

The local movie `runs/blackbox-tempest.mp4` uses the full 60-second reserve flight. To render another comparison, use [the Tempest export pipeline](tempest.md#reproduce-the-recording-and-movie) with `--render-comparison` in place of `--render-frames`. The input tape must have at least one active switch. The export uses the automatic selection rule above and the original flight's audio. The comparison movie uses 25 frames per second. Inspect the tape to see every 5 ms step.

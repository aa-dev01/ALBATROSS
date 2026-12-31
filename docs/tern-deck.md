# Fly Tern A1

Start with `./fly tern-loss` after the [native build](../README.md#native-flight-deck-and-board). Press **T**. The deck jumps to acquisition 206, at 1.030 s. The left aileron has travelled 1.620° down, the right only 0.540° up. One right pulse was absent. Compare `./fly tern-demo` at the same tick, then choose **Take control** and press **Space**. **G** toggles the original track. Use `./fly tern` for a fresh airborne manual flight with the same keys as the Cub.

![Tern A1 at acquisition 206](evidence/tern-deck.png)

The **Archive** panel deliberately looks forward from acquisition to the recorded bus response. In the loss case, the two gyro bytes are FF D6. The AXI low byte arrives at 1.035002290 s. In the reference, 00 04 arrives at exactly the same instant. The native build extracts both words and timestamps from the [combined rig captures](evidence/rig). The panel requires the recorded input prefix through tick 206 and a paused cursor there. A different prefix has no archived bus result. For arbitrary flights the deck displays simulated travel and aircraft instruments. It never fabricates a live board response.

The [observer](../world/tern_observer.hpp) returns an optional acquisition, read number, gyro word, AXI time and pulse-loss label. Only its [native binding](../world/tern_observer.cpp) receives the two compiled excerpts. The jump and readout share this lookup. The archive requires the demo seed, Tern, no front offset and matching commands and hazards through acquisition. A changed input after that prefix cannot rewrite it. A future [trace provider](host-bridge.md) should match run identity and recorded transactions, and return no observation when evidence is incomplete. Keep these records outside the aircraft and flight state.

## Three more recordings

- `./fly first-breath` reviews 60 s of fixed pilot input and jumps to the first limit crossing. Press comma and period to compare ticks 805 and 806. See [the precise values](first-breath.md#watch-the-first-crossing).
- `./fly tern-timeout` omits right pulses at 1.000 and 1.020 s. The motor cuts out at 1.025 s. At tick 206 the surfaces have started moving toward centre.
- `./fly tern-reenable` repeats that loss and adds a separate enable at 1.080 s. The first changed row is tick 217. Compare the [interlock experiment](rig.md#motor-interlock). Taking control never repeats a recorded omission or enable. A branch made while disarmed stays disarmed unless it receives another explicit enable.

## What is shared

The native manual deck, its replay and the [combined fixture](rig.md) use the same JSBSim Tern design and [five-channel mechanics](../dynamics/include/albatross/tern_actuators.hpp). The deck samples pilot targets every 20 ms, quantized to whole microseconds of pulse width. The first update falls at 20 ms. One missed frame holds the prior right target. Generic manual slow and jam switches affect both ailerons. The rig can isolate the right side. The two real travels remain separate even though the aerodynamic model uses the differential component. The battery uses the design’s nominal voltage, energy, efficiency and hotel load. The [propeller table limitation](tern.md#why-the-last-2066-rpm-need-a-warning) still applies.

The new type `ALBATROSS-3` stores the Tern model ID, seed, pilot inputs, missed command, realized travels, power and flight state. Replay reconstructs the aircraft and validates each line. A branch rebuilds held targets and fractional travel through the selected frame before accepting pilot input. The original Cub formats stay intact. The Tern rendering is a separate approximate 2.4 m mesh with independent hinged surfaces and illustrative propeller blur. Motor sound is synthesized. The original Cub Iron Bird experiment uses a different propulsion model and stays separate.

## Verify

```sh
out=$(mktemp -d runs/deck.XXXXXXXX)
build/native/albatross --record-tern-loss "$out/loss.alb"
build/native/albatross --check "$out/loss.alb"
build/native/albatross --replay "$out/loss.alb" --snapshot "$out/loss.bmp" 206
ctest --test-dir build/native -R '^world\.tern-' --no-tests=error --output-on-failure
```

The [cross-check](../tests/tern_deck.py) compares all four 2,000-tick flights to the mechanical bench at the CSV’s 15 significant digits. It checks the archived gyro independently, finds the first divergent row and corrupts a servo value to test rejection. The SDL test sends **T**, resizes the window, takes control, applies a left input and replays the saved 209-tick branch. These are pilot recordings. They cannot qualify for [Level 1](first-breath.md).

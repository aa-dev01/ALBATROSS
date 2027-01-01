# The silent shaft

Open [the standalone replay](evidence/shaft.html) locally. The upper marks show estimated mechanical turns, visible only to the observer. The lower trace is the simulated shaft input. In **Motor cut**, the motor has reached zero shaft power at 1.240 s. The propeller still turns at 5,196 rpm.

## Miss one turn

Start on **Next rise**. Toggle the omission while watching the right edge of the shaded region. Both readings end at the same instant.

| Event | Simulated time | Observer result |
| --- | ---: | --- |
| Last rise before the fault | 1.235548762 s | Common to both histories |
| First rise after power reaches zero | 1.247103289 s | Missing in the fault case, including its falling edge |
| Next rise | 1.258719124 s | 11.615835 ms gives 5,165 rpm. With the omission, 23.170362 ms gives 2,590 rpm. |
| Recovery | 1.270396196 s | Both give 5,138 rpm |

The observer divides 60 by the interval in seconds between successive rises. With one pulse per revolution this measures a turn average. Losing one pulse makes two turns look like one. No motor command changed. Switch to **Powered** to repeat the fault with power still applied.

Both flights use repeated ten-second recordings from the [Tern bench](tern.md). The powered roll has 987 rises and the cut has 561 before any omission. The cut exceeds the [propeller data](tern.md#why-the-last-2066-rpm-need-a-warning) from 1.860 s. Later counts depend on the extrapolation limit. The replay's selected flight measurements all precede it.

## Can silence identify a stopped shaft?

Choose **Bench stop** then **Bench loss**. Leave the omission setting the same and expand the transition log hash. The two ten-second inputs match exactly. These are synthetic speeds prescribed independently of the aircraft.

Both start at 5,200 rpm. After 1.240 s, speed falls by 65 rpm every 5 ms. The last common rise is at 1.554087912 s. At the white line, 1.600 s, both shafts turn at 520 rpm and the pin is low.

- **Bench stop** continues the ramp to zero at 1.640 s. The remaining fraction of a turn never reaches another crossing.
- **Bench loss** holds 520 rpm and loses the signal from 1.600 s. There are 73 more mechanical crossings, the first at 1.643076923 s. None reaches the pin.

A quiet interval alone supplies no fresh period. Assigning a timeout, declaring a stop or responding to lost data are open aircraft decisions.

A [second calculation](shaft-phase.md) changes the result. Holding each starting speed for a full 5 ms pushes the stop just past turn 125. The viewer preserves the original two-endpoint interpolation.

## Signal assumptions

[Phase integration](../tools/harness.py) starts at zero phase and 5,200 rpm. For each 5 ms interval it adds the average of the two endpoint speeds times the duration in minutes. It carries the fractional turn through pauses and interpolates each crossing at that interval's average speed. Negative speeds and intervals of a full turn or more are outside this model. Rounding to the nearest nanosecond sets simulation order only.

[The fixture](../tools/shaft.py) proposes one active-high 500 µs pulse per revolution, idle low. The test assumes a lost connection reads low. A pulse straddling a step retains its falling edge. The recording ends at 10 s, excluding transitions exactly at the end. There is no artificial final edge. Polarity, pulse count, width, bias, noise, startup and capture hardware remain open for review.

## Reproduce

After [cloud setup](CLOUD.md), use fresh output directories.

```sh
out=$(mktemp -d runs/shaft.XXXXXXXX)
python3 tools/shaft.py --build build/cloud --output "$out/offline"
ctest --test-dir build/cloud -R '^shaft\.replay$' --no-tests=error --output-on-failure
# With the configured lab build
cmake --build build/cloud-board --target tern-bench signal-bench -j2
python3 tools/shaft.py --systemc --build build/cloud-board --output "$out/live"
cmp "$out/offline/shaft.html" "$out/live/shaft.html"
ctest --test-dir build/cloud-board -R '^board\.shaft$' --no-tests=error --output-on-failure
```

The two flights also carry [GNSS](gnss.md) for the corresponding aircraft on a separate line. The standalone ramps carry only shaft transitions. Each of the four cases runs with and without the first pulse at or after 1.240 s. The offline check uses the generated transitions. With SystemC each case also runs twice in a fresh [fixture](../board/signal_bench.cpp), continuously and stepped. Compare `stimulus.txt`, `full.txt` and `stepped.txt` within each case. Each line contains simulation nanoseconds, pin (0 serial, 1 shaft) and level. The observer checks exact edges, pulse widths and unchanged serial data. The bench has no board counter, programmable logic or guest.

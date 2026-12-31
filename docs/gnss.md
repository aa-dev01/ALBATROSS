# The last byte

Open [the standalone replay](evidence/gnss.html) locally. Start on **Message 5** with **3 ms after ready**. Tern acquired this fix at 1.000 s. At 1.120 s the simulated receiver has the result. Transmission starts at 1.123 s.

At the **1.125 s** physics boundary the first 23 bytes have finished. The last byte started just 3.472 µs ago. The position and velocity are already there, but the observer cannot check the full checksum. The last verified fix is **325 ms old**. The final stop bit ends at 1.125083333 s. The newly verified fix is then 125.083333 ms old.

- Choose **Immediately**. The same bytes finish before the boundary.
- Restore the delay and **Cut byte 24**. The first 23 bytes are identical. This time the line stays high when byte 24 should start. Choose **Next fix**. At 1.325 s message 4 is still the latest verified fix, age 525 ms. Message 6 completes normally.
- **Drop message 5** removes the entire burst. **No fix on first message** sends an intact message with a clear validity flag at startup. Select **Startup** to inspect it.

## Provisional wire format

The chosen connection is receive-only GNSS serial. The following test format is synthetic. A receiver choice, its actual protocol, startup behaviour, electrical levels and loss policy remain open.

| Byte, counting from 1 | Encoding |
| --- | --- |
| 1–2 | Sync A5 5A |
| 3 | Body length 0x13, including the flag |
| 4 | 1 for a valid fix, 0 for no fix with zero measurement fields |
| 5–12 | Latitude then longitude, signed 32-bit, 10⁻⁷ degree, north and east positive |
| 13–16 | Model altitude above sea level, signed 32-bit, centimetres |
| 17–22 | Local north, east and down velocity, signed 16-bit each, cm/s |
| 23–24 | CRC-16/CCITT-FALSE of bytes 3–22, polynomial 0x1021, initial 0xFFFF, no reflection or final XOR |

Fields use big-endian byte order. The idle line is high. Each byte takes one low start bit, eight data bits least significant first and one high stop bit at 115200 baud. There are no gaps inside the burst. Each boundary rounds from absolute bit count to the nearest nanosecond. The end of a high stop bit follows from the baud rate and may have no edge.

The [source model](avionics.md) uses JSBSim geodetic coordinates on its default WGS84 ellipsoid. Model ASL uses the difference between radial distance and local sea-level radius. A surveyed geoid correction is outside this study. Acquisition starts at 200 ms and repeats at 5 Hz. Conversion takes 120 ms. The tenth second ends before fix 50 is available. The wire carries no private timestamps, sequence numbers, fault labels or truth.

## Reproduce

After [cloud setup](CLOUD.md), run from the repository root. Each output directory must be new.

```sh
out=$(mktemp -d runs/gnss.XXXXXXXX)
python3 tools/gnss.py --build build/cloud --output "$out/offline"
ctest --test-dir build/cloud -R '^gnss\.replay$' --no-tests=error --output-on-failure
# With the configured lab build
cmake --build build/cloud-board --target tern-bench signal-bench -j2
python3 tools/gnss.py --systemc --build build/cloud-board --output "$out/live"
cmp "$out/offline/gnss.html" "$out/live/gnss.html"
ctest --test-dir build/cloud-board -R '^board\.gnss$' --no-tests=error --output-on-failure
```

[The generator](../tools/gnss.py) checks two fresh open-loop roll flights byte for byte. It combines two start delays, two startup states and three message 5 conditions. The portable check reads ideal generated edges. With SystemC each of the 12 tapes also runs in two fresh [signal fixtures](../board/signal_bench.cpp), continuously and in 2,000 half-open 5 ms windows. Both observed transition logs must match the input exactly. An offline observer groups bursts by gaps over 1 ms, samples bit centres and checks framing, CRC and the scheduled payload against the recorded flight. This assumes ideal clocks and known contiguous bursts. No board UART, programmable logic or guest participated. The observer imposes no aircraft timeout.

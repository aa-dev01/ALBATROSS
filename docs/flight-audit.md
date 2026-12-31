# Tern A1 · Does the rotor speed up?

**Physical use remains blocked.** Open [the standalone audit](evidence/flight-audit.html) locally. Set the shaft input to 270 W. At the same starting speed, the simulator adds rotational energy and an interpolation of wind-tunnel measurements removes it. No software regression can resolve that disagreement.

## One point, three estimates

The [observer](../world/main.cpp) replays the original Tern model. On the first step its propeller evaluation uses 5,200 rpm, density 1.18437619 kg/m³ and advance ratio 0.45385311. The following comparison uses the nominal 18 in diameter throughout. The last column is shaft input minus aerodynamic load. A positive number accelerates the rotor under the simulator’s energy balance.

| Source | Thrust | Load | Surplus at 270 W |
|---|---:|---:|---:|
| [Pinned JSBSim table](https://github.com/JSBSim-Team/jsbsim/blob/66f7fafc07fe13e7ede9db20873030fed2881713/engine/APC_18x8E.xml) with RPM corrections | 8.74 N | 220.99 W | +49.01 W |
| [APC PER3 simulation](https://www.apcprop.com/files/PER3_18x8E.dat), interpolated between 5,000 and 6,000 rpm | 8.73 N | 235.00 W | +35.00 W |
| [UIUC Volume 4 wind tunnel](https://m-selig.ae.illinois.edu/props/volume-4/propDB-volume-4.html), interpolated between [5,028](https://m-selig.ae.illinois.edu/props/volume-4/data/apce_18x8_2181od_5028.txt) and [6,013 rpm](https://m-selig.ae.illinois.edu/props/volume-4/data/apce_18x8_2183od_6013.txt) | 13.23 N | 309.94 W | −39.94 W |

JSBSim derives its base curve from APC’s 10,000 rpm series. APC labels the file a simulation. The first two estimates share a source. The UIUC researchers measured thrust and torque on a balance. No one has measured our installation. Nominal size alone cannot identify a propeller revision, effective diameter or installation losses. The [paper](https://m-selig.ae.illinois.edu/pubs/DantskerCaccamoDetersSelig-2022-AIAA-Paper-2022-4020-APCEPropTestsVol4.pdf) discusses design changes under identical markings and why the experiment stopped near windmilling.

### Can interpolation explain the sign?

For rotational frequency *n* in revolutions per second, diameter *D* in metres and density *ρ*, thrust is *Cₜ ρ n² D⁴* and load is *Cₚ ρ n³ D⁵*. Interpolate each coefficient in advance ratio within a sweep and then in speed between sweeps. Rescaling each of the four adjacent UIUC power coefficients **individually** to the initial condition gives 289.74, 306.65, 324.78 and 340.08 W. Every convex combination exceeds 270 W. These numbers bound that interpolation only. They are neither a confidence interval nor measured powers on Tern. The 270 W itself assumes ideal commanded shaft power.

[The study](../tools/prop_study.py) checked 141 distinct points across ten UIUC series. It removed 35 exact duplicates within files and excluded one static sample below the JSBSim correction range. The per-series coefficient errors are model minus reference, with each distinct point weighted equally. Speeds for advancing sweeps come from the filenames. Only 2,046 of 12,000 neutral flight evaluations fall inside the common J and rpm range of the two selected cruise sweeps. Over that subset the median load difference was −150.99 W. The comparison follows the JSBSim trajectory with a second lookup at each point. It cannot predict the trajectory with a different load model. See [the full result](evidence/prop-study.json).

### What the cockpit warning means

Try `./fly tern-timeout`. The interlock cuts power at 1.025 s. At tick 354, J is 0.586481. At tick 355 it reaches 0.586874, past the JSBSim table’s 0.5867 limit. **PROP LIMIT** retains the first affected tick’s end time, 1.775 s. The last 1,646 of 2,000 evaluations use an endpoint. With explicit re-enable, none do. This abrupt timeout differs from the original [ramped cut](tern.md#why-the-last-2066-rpm-need-a-warning).

The observer checks both J tables and both 1,000–13,000 rpm correction ranges using the speed **before** each integration. The ordinary cockpit tachometer shows the resulting speed. No warning means the JSBSim lookup stayed in bounds. Physical accuracy remains open even then, as the first tick demonstrates. A future qualification report should retain this evidence separately from the approved flight limits.

## A switch that did nothing

The old Tern model sampled the wind at nine stations and the native deck said the wing was coupled. Its generated XML consumed only aircraft roll rate. In a six-step probe, equivalent air roll inputs of −0.1, 0 and +0.1 rad/s all gave −0.0159592 rad/s of body roll. The [build](../dynamics/CMakeLists.txt) now subtracts air roll in side force and roll damping. The same probe gives −0.0521416, −0.0159592 and +0.0202231 rad/s respectively. The yaw term stays unchanged.

Run `./fly tern-front` and compare `./fly tern-front-control`. Both start in the same moving gust field at 30% motor, with no control corrections. At **4.465 s**, bank reaches −10.644° with coupling and −6.625° without. This 4.019° gap is the largest of the ten-second run. As the paths diverge the aircraft sample different parts of the field. This tests the sensitivity of an equivalent air rotation. Actual spanwise loads and stability remain unvalidated.

New Tern tapes that engage the correction carry model suffix `EDDI-airborne-v2`. Other scenarios retain their original bytes. A v1 tape that requested the old ineffective switch replays and branches in observation-only mode. The deck labels this **LEGACY / OBSERVE**. Start a fresh flight to use the fix. The comparison, Prism and stepped replay paths carry the model choice.

## Reproduce

After [portable setup](CLOUD.md), the first block requires no network. The observer exports private data only after validating the complete tape.

```sh
mkdir -p runs
out=$(mktemp -d runs/audit.XXXXXXXX)
for case in neutral timeout reenable front front-control; do
  build/cloud/albatross --record-tern-"$case" "$out/$case.alb"
  build/cloud/albatross --audit-tern "$out/$case.alb" > "$out/$case.csv"
done
python3 tools/flight_audit.py build/cloud > "$out/view.html"
cmp "$out/view.html" docs/evidence/flight-audit.html
ctest --test-dir build/cloud -R '^(tern[.]audit|world[.]components)$' --no-tests=error --output-on-failure
```

[The offline test](../tests/tern_audit.py) recomputes thrust, load and the rotor update from the pinned XML and SI values. It checks lookup order, the first clamp, recovery, both wing versions, a false version label and the viewer. Its numerical tolerances account for rounded JSBSim unit conversions. It does not retrieve the external measurements.

```sh
python3 tools/prop_study.py --fetch --check
python3 tools/prop_study.py --check
```

The optional first command downloads 11 source files with curl, checks [UIUC hashes](../tools/uiuc_18x8.json) and the [APC hash](../tools/prop_study.py), and caches them under `.deps/uiuc-18x8`. The second repeats from cache. A hash mismatch stops the comparison. Review revisions before updating any reference. No new coefficients feed the simulator or the aircraft.

**Sources** · J.B. Brandt, R.W. Deters, G.K. Ananda, O.D. Dantsker and M.S. Selig, [UIUC Propeller Database, Vols 1–4](https://m-selig.ae.illinois.edu/props/propDB.html), University of Illinois at Urbana-Champaign, retrieved 31 December 2026. O.D. Dantsker, M. Caccamo, R.W. Deters and M.S. Selig, [Performance Testing of APC Electric Fixed-Blade UAV Propellers](https://doi.org/10.2514/6.2022-4020), AIAA 2022-4020. APC 18x8E PER3 v2022-0915, simulation dated 22 September 2022.

## Ground evidence still needed

**Keep the aircraft grounded.** These are evidence requests for an independent engineering review. Completing the list cannot authorize flight. Preserve hardware revisions, raw time series, operating conditions, time alignment, calibration records, uncertainty and adverse outcomes for each comparison. Keep a separate set of runs for checking any revised model.

| Open question | Evidence to collect or review | What could invalidate the current assumption |
|---|---|---|
| Which rotor prediction applies? | A qualified test facility’s data for the exact propeller revision, measured diameter, motor, ESC and installation. Include density, axial flow, rpm, shaft torque, thrust and electrical power, with repeats through the measured range. | Different load sign at the initial condition, inconsistent torque and speed, or missing coverage near windmilling. Electrical input alone cannot identify shaft power. |
| Does the airframe match the model? | As-built mass, centre of gravity across payloads, inertia, structural limits, airfoil and low-speed force and moment data, including asymmetric surfaces. | Incorrect restoring moment, unverified stall behavior or configuration-dependent loads. A signed gust response alone cannot validate magnitude. |
| Can a single fault defeat the interlock? | Independent ground review with propulsion inhibited. Capture rail dips, reset, controller stoppage, stale or stuck signals, actual surface travel and enable state during recovery. Check what remains powered and who can remove power. | Uncommanded motion, restart on restored signals alone, or a shared supply failure affecting the protection itself. |
| Can the aircraft meet its timing and sensing assumptions? | Abdullah’s implementation, instrument calibration, real bus and output traces, measured delays under load and hardware-in-the-loop replay with a separate observer. | Stale samples marked valid, axis or unit errors, deadline misses, inaccessible failure logs or reliance on simulator truth. |

Keep unresolved discrepancies visible through independent safety, operational and regulatory review. A virtual Level 1 pass would still leave these questions open.

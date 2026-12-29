"""Two fresh processes per scenario. Wall timings never enter the comparison."""
import argparse
import csv
import hashlib
import itertools
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SCENARIOS = {"tempelhof": "--record", "berlin": "--record-berlin",
             "tempest": "--record-tempest", "ocean": "--record-ocean"}


def same_bytes(a, b):
    with a.open("rb") as left, b.open("rb") as right:
        for i, (x, y) in enumerate(itertools.zip_longest(left, right), 1):
            if x != y:
                raise RuntimeError(f"{a.name} diverged at line {i} on the same build")


def check_rack(report):
    with report.open(newline="") as stream:
        reader = csv.DictReader(stream)
        for tick in range(1, 12001):
            for device in ("Pitot tube", "Barometer", "Gyroscope", "Accelerometer",
                           "GNSS", "Aileron", "Battery", "Motor"):
                row = next(reader, None)
                if not row or (row["tick"], row["device"], row["mask"]) != (str(tick), device, "255"):
                    raise RuntimeError(f"Missing or unordered {device} at tick {tick}")
                if tick == 2500 and device == "Pitot tube":
                    if (row["sampled"], row["origin"], row["valid"]) != ("2496", "1799", "1"):
                        raise RuntimeError("Lost blocked-port provenance")
                    print(f"Pitot at 12.500 s   {row['value0']} Pa   reference {row['ref0']} Pa")
        if next(reader, None) is not None:
            raise RuntimeError("Unexpected rows after tick 12000")


def run(exe, folder, strict):
    manifest = ROOT / "docs/evidence/cloud-reference.sha256"
    reference = {name: digest for digest, name in
                 (line.split() for line in manifest.read_text().splitlines())}
    changed = []
    for name, flag in SCENARIOS.items():
        first = folder / f"{name}.alb"
        second = folder / f"{name}-repeat.alb"
        for tape in (first, second):
            subprocess.run([exe, flag, tape], check=True, stdout=subprocess.DEVNULL)
        same_bytes(first, second)
        if first.read_bytes().count(b"\n") != 12002:
            raise RuntimeError(f"Expected a full minute of {name}")
        subprocess.run([exe, "--check", first], check=True)
    for name in ("iron.csv", "iron-repeat.csv"):
        with (folder / name).open("xb") as out:
            subprocess.run([exe, "--iron-csv", folder / "tempest.alb", "255"], stdout=out, check=True)
    same_bytes(folder / "iron.csv", folder / "iron-repeat.csv")
    check_rack(folder / "iron.csv")
    print("Same build: four exact replay pairs and 96,000 ordered Iron Bird rows")
    for name in [f"{s}.alb" for s in SCENARIOS] + ["iron.csv"]:
        digest = hashlib.sha256((folder / name).read_bytes()).hexdigest()
        match = digest == reference[name]
        if not match:
            changed.append(name)
        print(f"Laptop {'MATCH' if match else 'DIFF '}  {digest}  {name}")
    if changed:
        message = "Cross-build difference. Investigate before claiming parity: " + ", ".join(changed)
        if strict:
            raise SystemExit(message)
        print(message)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("--require-reference", action="store_true", help="fail on laptop differences")
    parser.add_argument("--output", type=Path, help="retain recordings in a new directory")
    args = parser.parse_args()
    if args.output:
        args.output.mkdir()
        run(args.binary.resolve(), args.output, args.require_reference)
    else:
        with tempfile.TemporaryDirectory() as temp:
            run(args.binary.resolve(), Path(temp), args.require_reference)

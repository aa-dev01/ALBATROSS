#!/usr/bin/env bash
# Reconfigure even on a warm VM. No lab, download, desktop or prior recording required.
set -euo pipefail
cd -- "$(dirname -- "$0")/.."
jobs=${ALBATROSS_JOBS:-2}
[[ $jobs =~ ^[1-9][0-9]*$ ]] || { echo "ALBATROSS_JOBS must be a positive integer" >&2; exit 2; }
cmake -P dynamics/jsbsim.cmake
(cd assets && sha256sum --check SHA256SUMS)
cmake -S . -B build/cloud -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_TESTING=ON -DALBATROSS_WORLD=ON -DALBATROSS_DISPLAY=OFF -DALBATROSS_BOARD=OFF
cmake --build build/cloud --parallel "$jobs"
ctest --test-dir build/cloud --output-on-failure --no-tests=error
echo "Checking clock traces and Level 0 scorer offline (no live board)"
(cd docs/evidence/clock && sha256sum --check originals.sha256)
python3 tests/clock_contract.py contract build/cloud
python3 tests/clock_diff.py
python3 tests/polling.py
python3 tests/dispatch.py
python3 tests/cache_repeat.py
python3 tests/irq_alignment.py
python3 tests/irq_holds.py
python3 tests/gate.py
python3 tests/cloud_replay.py build/cloud/albatross --require-reference

#!/usr/bin/env bash
# Run in a new cloud environment. Use --install only in a disposable apt VM.
set -euo pipefail
cd -- "$(dirname -- "$0")/.."
if [[ $# == 1 && $1 == --install ]]; then
    admin=()
    if (( EUID != 0 )); then admin=(sudo -n); fi
    "${admin[@]}" apt-get update
    "${admin[@]}" env DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        ca-certificates build-essential cmake ninja-build python3 git
elif (( $# )); then
    echo "Usage: $0 [--install]" >&2
    exit 2
fi
for tool in cmake ctest ninja python3 sha256sum "${CC:-cc}" "${CXX:-c++}"; do
    command -v "$tool" >/dev/null || { echo "Missing $tool. See docs/CLOUD.md" >&2; exit 1; }
done
python3 -c 'import sys; sys.version_info >= (3,10) or sys.exit("Python 3.10+ required")'
cmake -DALBATROSS_FETCH=ON -P dynamics/jsbsim.cmake
exec ./tools/cloud-test.sh

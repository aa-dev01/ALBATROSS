#!/usr/bin/env bash
# Build the full lab in our workspace. The lab's README lists the required
# scripts/bootstrap*.py steps for a new checkout without pinned dependencies.
set -euo pipefail
export PATH=/usr/bin:/bin:/usr/local/bin
export PYTHONDONTWRITEBYTECODE=1

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
lab=$(cd -- "${VZLAB_ROOT:-$root/../Virtual_ZedBoard_Lab}" && pwd -P)
build="$root/build/zedboard"
revision=141b98a1194f454abf54e057d19d16ea11561d5f
if [[ $(git -C "$lab" rev-parse HEAD) != "$revision" ]] ||
   ! git --no-optional-locks -C "$lab" diff --quiet HEAD -- . ':(exclude)docs/validation/**'; then
    echo "Expected clean Virtual_ZedBoard_Lab at $revision. Set VZLAB_ROOT to that checkout." >&2
    exit 1
fi

cmake -S "$lab" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_TESTING=ON -DVZLAB_VHDL=ON -DVZLAB_BENCH=ON \
    -DVZLAB_ARM=ON -DVZLAB_LINUX=ON -DVZLAB_DMA=ON -DVZLAB_SMP=ON \
    -DVZLAB_UART=ON -DVZLAB_SPI=ON -DVZLAB_I2C=ON \
    -DVZLAB_GEM=ON -DVZLAB_GEM_LINUX=ON -DVZLAB_PMOD=ON
cmake --build "$build" -j6

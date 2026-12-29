#!/usr/bin/env bash
# Build private host emulators from the lab's already bootstrapped QEMU source.
# The installed QEMU and all lab objects are read-only inputs.
set -euo pipefail
export PATH=/usr/bin:/bin:/usr/local/bin
root=$(cd -- "$(dirname -- "$0")/.." && pwd -P)
lab=$(cd -- "${VZLAB_ROOT:-$root/../Virtual_ZedBoard_Lab}" && pwd -P)
patches="$root/board/clock"
base="$root/build/clock-qemu"
case "${1:-}" in
    --direct) base="$root/build/direct-qemu" ;;
    "") ;;
    *) echo "Usage: tools/build-clock.sh [--direct]" >&2; exit 2 ;;
esac
source_tree="$lab/.deps/phase2a/src/qemu"
if [[ $(git -C "$lab" rev-parse HEAD) != 141b98a1194f454abf54e057d19d16ea11561d5f ]]; then
    echo "Expected the pinned Virtual ZedBoard Lab revision" >&2
    exit 1
fi
(cd "$source_tree" && sha256sum --check "$patches/upstream.sha256")
mkdir -p "$base"
exec 9>"$base/build.lock"
flock -n 9 || { echo "A clock build is already running" >&2; exit 1; }
inputs=(clock.patch windows.patch upstream.sha256 ../../tools/build-clock.sh)
if [[ ${1:-} == --direct ]]; then
    inputs+=(direct.patch direct.h)
else
    inputs+=(probes.patch)
fi
fingerprint=$(cd "$patches" && sha256sum "${inputs[@]}" | sha256sum | cut -d' ' -f1)
if [[ -f "$base/current/identity" && $(cat "$base/current/identity") == "$fingerprint" ]] &&
    (cd "$base/current" && sha256sum --check binaries.sha256); then
    exit 0
fi
dir=$(mktemp -d "$base/build.XXXXXXXX")
trap 'echo "Check build logs in $dir" >&2' ERR
echo "Building under $dir"
cp -a --reflink=auto "$source_tree" "$dir/src"
mkdir "$dir/out"
cd "$dir/out"
../src/configure --prefix="$dir/runtime" --target-list=aarch64-softmmu \
    --without-default-features --enable-fdt --disable-docs --disable-tools \
    --disable-werror --disable-download --enable-gcrypt > ../configure.log 2>&1
compile_emulator() {
    echo "Building $1"
    ninja -j"${JOBS:-6}" qemu-system-aarch64 > "../$1.log" 2>&1
    cp --reflink=auto qemu-system-aarch64 "../$1"
}
apply_clock_patch() {
    patch --batch --fuzz=0 -p1 -d "$dir/src" < "$patches/$1.patch"
}
if [[ ${1:-} != --direct ]]; then
    apply_clock_patch probes
    compile_emulator qemu-original-trace
    patch --batch --fuzz=0 -R -p1 -d "$dir/src" < "$patches/probes.patch"
    (cd "$dir/src" && sha256sum --check "$patches/upstream.sha256")
fi
apply_clock_patch clock
apply_clock_patch windows
if [[ ${1:-} == --direct ]]; then
    cp "$patches/direct.h" "$dir/src/include/hw/"
    apply_clock_patch direct
    compile_emulator qemu-direct
    binaries=(qemu-direct)
else
    compile_emulator qemu-clock
    apply_clock_patch probes
    compile_emulator qemu-clock-trace
    binaries=(qemu-clock qemu-original-trace qemu-clock-trace)
fi
cd "$dir"
sha256sum "${binaries[@]}" > binaries.sha256
echo "$fingerprint" > identity
ln -s "$(basename "$dir")" "$base/$(basename "$dir").link"
mv -Tf "$base/$(basename "$dir").link" "$base/current"
echo "Ready at $base/current"

#!/bin/sh
set -eu
src=dell-210mhz-toolkit/src
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
flags="${CFLAGS:--O2 -Wall -Wextra -Werror} -std=c11"
${CC:-cc} $flags -DGPU_TEST -I"$src" tests/test_gpu.c "$src/linux_gpu.c" -ldl ${LDFLAGS:-} -o "$tmp/check"
${CC:-cc} $flags -fPIC -shared tests/mock_nvml.c -o "$tmp/complete.so"
${CC:-cc} $flags -fPIC -shared -DINCOMPLETE tests/mock_nvml.c -o "$tmp/incomplete.so"
cd "$tmp"
pci=sys/bus/pci/devices
dmi=sys/class/dmi/id
ac=sys/class/power_supply/ADP0
n=$pci/0000:01:00.0
pr=proc/driver/nvidia/gpus/0000:01:00.0
mkdir -p "$dmi" "$ac" "$pr" "$pci/0000:06:00.0" "$pci/0000:01:00.1"
echo LENOVO > "$dmi/sys_vendor"
echo Mains > "$ac/type"
echo 1 > "$ac/online"
echo 0x1002 > "$pci/0000:06:00.0/vendor"
echo 0x030000 > "$pci/0000:06:00.0/class"
echo 0x10de > "$pci/0000:01:00.1/vendor"
echo 0x040300 > "$pci/0000:01:00.1/class"
run_case() { MOCK_MODE="$1" ./check; }
run_case empty
mkdir -p "$n/power" sys/module/nvidia
echo 620.73.04 > sys/module/nvidia/version
echo 0x10de > "$n/vendor"
echo 0x030200 > "$n/class"
echo 0x2560 > "$n/device"
echo 0x17aa > "$n/subsystem_vendor"
echo 0x3a80 > "$n/subsystem_device"
echo active > "$n/power/runtime_status"
printf 'Model:\tGeForce RTX 3060 Laptop GPU\nVideo BIOS:\t94.06.13.40.81\n' > "$pr/information"
ln -s ../../drivers/nvidia "$n/driver"
run_case missing
ln -s incomplete.so libmock.so
run_case incomplete
ln -sf complete.so libmock.so
for m in ok incompatible permission wrong-subsystem wrong-bdf partial; do run_case "$m"; done
echo 0 > "$ac/online"
run_case battery
rm "$ac/online"
run_case no-ac
echo 1 > "$ac/online"
echo 0x1234 > "$n/device"
run_case unsupported
echo 0x2560 > "$n/device"
cp -R "$n" "$pci/0000:02:00.0"
run_case ambiguous
mv "$pci/0000:02:00.0" extra
echo suspended > "$n/power/runtime_status"
run_case suspended
rm "$n/power/runtime_status"
run_case unknown
echo active > "$n/power/runtime_status"
rm "$n/driver"
run_case unbound
echo 0x2560bad > "$n/device"
run_case malformed
echo "PCI, DMI, runtime PM and mock NVML tests passed"

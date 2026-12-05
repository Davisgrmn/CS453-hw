#!/bin/bash
# Run from the project root INSIDE the disposable assignment guest.
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
cd "$project_dir"
virt=$(systemd-detect-virt 2>/dev/null || true)
case "$virt" in qemu|kvm) ;; *) echo "Expected QEMU/KVM guest, found: $virt" >&2; exit 1 ;; esac
run() { printf '\n$'; printf ' %q' "$@"; printf '\n'; "$@"; }
cleanup() {
    make uninstall >/dev/null 2>&1 || true
    if [[ $EUID == 0 && -n ${SUDO_UID:-} && -n ${SUDO_GID:-} ]]; then
        chown -R "$SUDO_UID:$SUDO_GID" "$project_dir"
    fi
}
trap cleanup EXIT
run date -u
run cat /etc/fedora-release
run uname -r
run id
run systemd-detect-virt
run gcc --version
run make clean
run make
run make test
run make modules
run make install
run make test-device
printf '\n$ printf "alpha:beta::gamma\\n" | build/TryScanner\n'
printf 'alpha:beta::gamma\n' | build/TryScanner
for cycle in 1 2 3; do
    run make uninstall
    run make install
    run build/scanner_test --device /dev/Scanner
done
run make uninstall
printf '\n$ sudo dmesg | grep Scanner\n'
sudo dmesg | grep Scanner
printf '\n$ sudo dmesg | grep -E "BUG:|Oops:|kernel BUG|KASAN:|general protection fault"\n'
if sudo dmesg | grep -E 'BUG:|Oops:|kernel BUG|KASAN:|general protection fault'; then
    echo 'Kernel fault messages detected.' >&2
    exit 1
fi
printf '\nVM verification passed: build, core tests, device tests, example, and unload/reload cycles.\n'

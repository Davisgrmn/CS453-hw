#!/bin/sh
set -eu
cd "$(dirname "$0")/../Scanner"
# The assignment requires testing inside a disposable VM. Never load this
# experimental module into the WSL host or an onyx host kernel.
virt=$(systemd-detect-virt 2>/dev/null || true)
case "$virt" in
    qemu|kvm) ;;
    *) echo "Module installation/removal must run inside the QEMU/KVM test guest (detected: ${virt:-none})." >&2; exit 1 ;;
esac
case "${1:-}" in
    install)
        if grep -q '^Scanner ' /proc/modules; then sudo rmmod Scanner; fi
        sudo insmod ./Scanner.ko
        major=$(awk '$2=="Scanner" {print $1; exit}' /proc/devices)
        test -n "$major" || { echo 'Scanner major number not registered' >&2; exit 1; }
        sudo rm -f /dev/Scanner
        sudo mknod -m 666 /dev/Scanner c "$major" 0
        ;;
    uninstall)
        if grep -q '^Scanner ' /proc/modules; then sudo rmmod Scanner; fi
        sudo rm -f /dev/Scanner
        ;;
    *) echo 'usage: module-control.sh install|uninstall' >&2; exit 1 ;;
esac

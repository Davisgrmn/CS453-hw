#!/bin/bash
# Boot/test only the assignment guest. Never install a module on the host.
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
vm_dir="$project_dir/.vm"
vm_port=${SCANNER_SSH_PORT:-2222}
vm_user=${SCANNER_VM_USER:-cs452}
vm_image=${SCANNER_VM_IMAGE:-$project_dir/fedora.img}
qemu_prefix=${SCANNER_QEMU_PREFIX:-$HOME/.local/opt/cs453-hw5-qemu}
mkdir -p "$vm_dir"
if command -v qemu-system-x86_64 >/dev/null; then
    qemu_bin=$(command -v qemu-system-x86_64)
    image_bin=$(command -v qemu-img)
    qemu_args=()
else
    qemu_bin="$qemu_prefix/usr/bin/qemu-system-x86_64"
    image_bin="$qemu_prefix/usr/bin/qemu-img"
    if [[ ! -x "$qemu_bin" || ! -x "$image_bin" ]]; then
        echo 'Install qemu-system-x86 and qemu-utils, or set SCANNER_QEMU_PREFIX.' >&2
        exit 1
    fi
    qemu_lib="$qemu_prefix/usr/lib/$(gcc -print-multiarch)"
    export LD_LIBRARY_PATH="$qemu_lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    export QEMU_MODULE_DIR="$qemu_lib/qemu"
    qemu_args=(-L "$qemu_prefix/usr/share/qemu"
        -bios "$qemu_prefix/usr/share/seabios/bios-256k.bin"
        -vga none -device "VGA,addr=0x2,romfile=$qemu_prefix/usr/share/seabios/vgabios-stdvga.bin")
fi
ssh_args=(-p "$vm_port" -o StrictHostKeyChecking=accept-new
    -o "UserKnownHostsFile=$vm_dir/known_hosts" -o ConnectTimeout=30)
remote() {
    if [[ -n ${SCANNER_VM_PASSWORD:-} ]]; then
        pass_bin=$(command -v sshpass || true)
        pass_bin=${pass_bin:-$qemu_prefix/usr/bin/sshpass}
        SSHPASS="$SCANNER_VM_PASSWORD" "$pass_bin" -e ssh "${ssh_args[@]}" "$vm_user@127.0.0.1" "$@"
    else
        ssh "${ssh_args[@]}" "$vm_user@127.0.0.1" "$@"
    fi
}
case "${1:-}" in
start)
    if [[ -s "$vm_dir/qemu.pid" ]] && kill -0 "$(cat "$vm_dir/qemu.pid")" 2>/dev/null; then
        echo 'The assignment VM is already running.'
        exit 0
    fi
    [[ -s "$vm_image" ]] || { echo "VM image is missing or empty: $vm_image" >&2; exit 1; }
    vm_image=$(readlink -f "$vm_image")
    if [[ ! -e "$vm_dir/fedora-working.qcow2" ]]; then
        "$image_bin" create -f qcow2 -F qcow2 -b "$vm_image" "$vm_dir/fedora-working.qcow2"
    fi
    if [[ -r /dev/kvm && -w /dev/kvm ]]; then
        accelerator=kvm
        cpu=host
    else
        accelerator=tcg
        cpu=max
    fi
    "$qemu_bin" "${qemu_args[@]}" -name cs453-hw5 -machine "pc,accel=$accelerator" \
        -cpu "$cpu" -m 2048 -smp 2 -display none \
        -drive "file=$vm_dir/fedora-working.qcow2,format=qcow2,if=virtio" \
        -netdev "user,id=net0,hostfwd=tcp:127.0.0.1:$vm_port-:22,hostname=qemu" \
        -device virtio-net-pci,addr=0x3,netdev=net0,romfile= \
        -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-pci,rng=rng0 \
        -serial "file:$vm_dir/console.log" \
        -qmp "unix:$vm_dir/qmp.sock,server=on,wait=off" \
        -daemonize -pidfile "$vm_dir/qemu.pid" -D "$vm_dir/qemu.log"
    echo "VM started with $accelerator. Wait for boot, then run: make vm-ssh"
    echo "SSH: ssh -p $vm_port $vm_user@127.0.0.1"
    ;;
ssh) remote ;;
stop)
    # ACPI requests a clean shutdown without guest credentials.
    python3 - "$vm_dir/qmp.sock" <<'PY'
import json, socket, sys
s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect(sys.argv[1])
f = s.makefile('rwb', buffering=0)
f.readline()
for name in ('qmp_capabilities', 'system_powerdown'):
    f.write(json.dumps({'execute': name}).encode() + b'\n')
    while True:
        result = json.loads(f.readline())
        if 'error' in result:
            raise RuntimeError(result['error'])
        if 'return' in result:
            break
print('Requested clean VM shutdown. The writable overlay retains your work.')
PY
    ;;
test)
    # Copy only source/test files; never transfer multi-gigabyte images.
    tar -C "$project_dir" -czf - Scanner scripts tests Makefile TryScanner.c |
        remote 'mkdir -p ~/hw5-scanner && tar -xzf - -C ~/hw5-scanner'
    if [[ -n ${SCANNER_VM_PASSWORD:-} ]]; then
        # Send sudo's password on stdin, never in the command or transcript.
        printf '%s\n' "$SCANNER_VM_PASSWORD" |
            remote 'cd ~/hw5-scanner && sudo -S -p "" bash scripts/guest-test.sh' 2>&1 |
            tee "$project_dir/vm-transcript.txt"
    else
        (ssh_args+=(-tt); remote 'cd ~/hw5-scanner && sudo bash scripts/guest-test.sh') 2>&1 |
            tee "$project_dir/vm-transcript.txt"
    fi
    ;;
*) echo 'usage: vm.sh start|ssh|stop|test' >&2; exit 1 ;;
esac

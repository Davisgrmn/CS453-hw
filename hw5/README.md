# HW5: Driversity — scanner character driver

This is the CS453 version: separators are a set of individual byte values.
The graduate regular-expression extension is not included. The supplied Hello
example is retained in `Hello/`; the scanner implementation lives in `Scanner/`.

## Build and local tests

```sh
make                 # Build the client and shared core/device test program
make test            # Test the scanner algorithm without loading any module
make valgrind        # Check user-space allocation/cleanup
make sanitize        # Address/undefined-behavior/leak checks
```

These require GCC, make, and pthreads. `make` at the project root builds only
user-space programs, so it works on WSL without host kernel development files.
`make modules` invokes Linux kbuild in `Scanner/`, using
`/lib/modules/$(uname -r)/build`, or an explicit `KDIR`. A `.ko` must be built
against the running guest kernel's development tree.

## Scanner interface and semantics

Each `open("/dev/Scanner", O_RDWR)` owns a separate data buffer, separator
bitmap, scan position, mode flag, and mutex. Defaults are space, tab, newline,
and carriage return; changing one instance does not change any other instance
or the defaults for future opens. `dup()` and inherited descriptors share the
same open-file instance, as normal Unix file descriptors do.

| Operation | Behavior |
| --- | --- |
| `ioctl(fd, 0, 0)` | Arm the next successful write as a separator-set update. |
| Armed `write(fd, bytes, count)` | Replace separators using exactly `count` bytes; restart existing input at its beginning. |
| Ordinary `write(fd, bytes, count)` | Replace the complete input sequence and restart scanning; writes never append. |
| Positive-length `read` returning `n > 0` | Return up to the requested number of bytes from the current token. |
| Positive-length `read` returning `0` | Mark one end-of-token boundary. Another read continues with the next token. |
| `read` returning `-1`, `errno == ENODATA` | End of input; repeat reads keep returning this result until a write restarts scanning. |
| Zero-length `read` | Return zero without consuming input or a boundary, including at end of data. |
| Zero-length ordinary `write` | Clear input; subsequent positive reads report end of data. |
| Zero-length separator write | Make the separator set empty, so every byte is ordinary token data. |
| Other ioctl requests | Fail with `ENOTTY`; preserve the current mode and input. |
| Seek | Fail with `ESPIPE`. |

The end-of-data convention deliberately follows the assignment instead of
normal regular-file EOF. The driver returns the kernel error `-ENODATA`; libc
converts it to `read() == -1` and sets `errno`. Other errors, such as `EFAULT` or
`ENOMEM`, must not be mistaken for end of input.

All 256 byte values are treated uniformly. NUL has no special meaning and is
only a separator if explicitly present in the separator bytes. Input and output
are never implicitly NUL-terminated. Duplicate separator bytes are harmless.

The PDF does not explicitly define adjacent separators. This implementation
preserves empty fields, which is useful for `/etc/passwd` data: `:a::b:` has
five tokens (`""`, `"a"`, `""`, `"b"`, `""`). Each receives exactly one zero
result to mark its end. Empty input has zero tokens and immediately reports
end of data. Separators themselves are not returned. No `strtok` is used.

For example, with `:` separators and input `abc:de`, two-byte reads return:

```text
2 -> ab
1 -> c
0 -> end of first token
2 -> de
0 -> end of second token
-1 / ENODATA -> end of data
```

## Implementation and ownership

`Scanner/scanner_core.c` is the same algorithm compiled into both the test
program and kernel module. It owns no allocations: its input is a borrowed
byte span, and its separator set is a 256-bit membership table. It advances by
explicit lengths and emits token boundaries separately from positive fragments.

`Scanner/scanner_driver.c` adapts the supplied Hello skeleton:

- `Device` stores the character-device registration and immutable default state.
  Module initialization creates defaults, reserves a major/minor number, and
  registers a `cdev`. Failed initialization unwinds earlier registration.
- `File` is allocated with `kzalloc` in `open`, and `release` frees its input with
  `vfree` and its state with `kfree`. `.owner = THIS_MODULE` prevents unloading
  while a descriptor still references the driver.
- Writes first allocate with `vmalloc` and copy the user data. Only a successful
  copy commits a new input or separator set. Replaced input and temporary
  separator buffers are freed, including on failure. The armed flag is cleared
  only after a successful separator write.
- Reads calculate the next result using a small copy of the core state. The
  copy is committed only after a successful `copy_to_user`, so failed copies
  do not consume token data. A partial copy may have modified part of the user
  buffer; the error return tells the caller the operation did not succeed.
- A per-open mutex serializes reads, writes, and ioctl on shared descriptors.
  Independent opens need no shared mutable scan state. Module exit unregisters
  the device, and kernel messages identify load/unload events.

Kernel memory is never accessed through a raw user pointer: transfers use
`copy_from_user` and `copy_to_user`. Errors are returned through normal errno
codes instead of logging every caller error into the kernel log.

## Using the supplied Fedora VM

The completed image is `fedora.img`. A valid 2.6 GB copy was found originally at
`/home/davis/fedora.img` and copied here after the original local `hw5/fedora.img`
entry was found empty. Images and generated overlays are excluded from Git.
The base image is preserved; test changes go into `.vm/fedora-working.qcow2`.

```sh
make vm-start        # Start QEMU; uses KVM if accessible, otherwise TCG
make vm-ssh          # Log in after the guest has booted
make vm-test         # Copy sources, build/test in the guest, save transcript
make vm-stop         # Request clean ACPI shutdown
```

The helpers need QEMU (`qemu-system-x86_64` and `qemu-img`) and SSH. They prefer
system tools; this local machine also has a user-local QEMU extraction under
`~/.local/opt/cs453-hw5-qemu`. On Ubuntu, system equivalents are available in
`qemu-system-x86`, `qemu-utils`, and `sshpass`. `SCANNER_QEMU_PREFIX` can select
another user-local extraction. Software emulation can take several minutes to
boot; KVM is much faster. Only localhost is exposed through the forwarded SSH
port, which defaults to 2222.

The course image's login is `cs452`, with the password printed by the course's
`hw5boot` helper. To automate SSH authentication without repeated prompts, set
`SCANNER_VM_PASSWORD` in your shell; the helper passes it to `sshpass` without
putting it in an argument list. Otherwise SSH prompts normally. The helper
keeps guest host keys in `.vm/known_hosts`, separate from your usual SSH keys.
`SCANNER_SSH_PORT`, `SCANNER_VM_USER`, and `SCANNER_VM_IMAGE` override defaults.

Inside the guest, manual equivalents are:

```sh
cd ~/hw5-scanner
make
make test
make modules
make install
make test-device
printf 'alpha:beta::gamma\n' | build/TryScanner
make uninstall
```

Installation/removal helpers check that they are running in QEMU/KVM. They
never install into the WSL or onyx host kernel. The automated test authenticates
sudo inside the guest with the supplied VM password, or prompts in a terminal.
It restores ownership of generated guest files to the login user afterward.
Building/loading on onyx
means doing so inside its Fedora guest, using the assignment's `hw5boot` setup.
The same source files can be copied to that guest; do not copy a `.ko` compiled
for a different kernel. Stop the guest before moving its overlay/base images.

## Tests and required VM transcript

The test harness runs the shared algorithm directly by default, or uses real
`open`, `write`, `ioctl`, and `read` calls with `--device /dev/Scanner`. It checks:

- Default separators; independent and concurrent opens; per-instance changes.
- Token fragments of varying sizes, exact boundaries, repeated end-of-data,
  leading/adjacent/trailing separators, and empty input/fields.
- NUL and 0xff bytes; all 256 bytes as data and as separators; empty/duplicate
  separator sets; unterminated data; 16 KB input crossing page boundaries.
- Replacement writes during a token, at a pending boundary, and after EOF;
  reconfiguration; zero-length I/O; unsupported ioctl requests.
- 1,000 reproducible randomized cases checked against complete-input splitting.
- Four simultaneous scanner instances, each replacing/reading 200 inputs.
- In device mode: a user buffer crossing into a protected page, failed read and
  write rollback, separator mode retained after a fault, shared cursors via
  `dup`, and rejection of seeking.

`make vm-test` records actual guest command output in `vm-transcript.txt`,
including kernel identity, compilation, user-space tests, device tests, example
output, module unload/reload cycles, and a scan of kernel logs for fault reports.
The script fails if any required command fails. This transcript is part of the
submission; a user-space-only test log is not a substitute.

After a passing VM run, `make submission` creates
`build/hw5-submission.tar.gz` with the source, tests, scripts, documentation,
starter reference, and actual VM transcript. It excludes the disk images,
overlay, binaries, kernel objects, credentials, and other generated files.
Extract that archive into the directory used for the course submission tool.

Valgrind and sanitizers check the user-space algorithm/harness. They cannot
prove absence of kernel leaks; kernel ownership is managed explicitly on every
replacement, failed copy, close, and module-registration failure. Guest reload
and repeated-open/write tests exercise these paths. If the guest kernel exposes
`/sys/kernel/debug/kmemleak`, it can provide an additional kernel leak check.

### Recorded validation

The supplied image was booted locally under QEMU TCG (this WSL host has no
`/dev/kvm`). The guest is Fedora 34, kernel `5.11.12-300.fc34.x86_64`, with GCC
11.0.1 and its matching kernel development tree. Actual results:

- Host and guest user-space suites: 1,086 cases passed.
- Host Valgrind: 2,865 allocations, 2,865 frees; zero bytes remaining and zero
  reported errors. Address/undefined-behavior/leak sanitizer checks also passed.
- The kernel module compiled and loaded successfully. The real-device suite
  passed 1,087 cases, then passed again after each of three unload/reload cycles.
- The client example produced `alpha`, `beta`, an empty field, and `gamma`.
- Final unloading succeeded; the guest kernel log scan found no BUG/Oops/KASAN
  or general-protection-fault messages.

The module's out-of-tree/unsigned-module taint messages in the transcript are
normal for this experiment; they did not prevent loading or testing. Kbuild
also skipped optional BTF generation because the image lacks `vmlinux`.
The guest was shut down after verification. Its overlay retains the guest
source and compiled module for future runs; the base image was not modified.

References: the assignment PDF, the supplied Hello module,
[Linux external-module build documentation](https://docs.kernel.org/kbuild/modules.html),
and [QEMU system-emulation options](https://www.qemu.org/docs/master/system/qemu-manpage.html).

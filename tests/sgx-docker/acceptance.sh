#!/bin/busybox sh
# acceptance.sh - runs inside the service image (acceptance
# variant only) as init's run-once child.  Every leg prints
# a named verdict line; the harness greps them from the
# serial log.
export PATH=/usr/bin:/bin:/usr/sbin
D=docker
say() { echo "ACCEPT: $*"; }

# --- SGX stack shape ---------------------------------------
if [ -e /dev/sgx_enclave ]; then
    say "SGX-DEVICES: /dev/sgx_enclave present"
else
    say "SGX-DEVICES: absent (no SGX hardware in this machine)"
fi
if grep -q " sgx_" /proc/kallsyms 2>/dev/null; then
    say "SGX-DRIVER: in-kernel (sgx symbols in /proc/kallsyms)"
else
    say "SGX-DRIVER: NOT FOUND in /proc/kallsyms"
fi

# --- aesmd --------------------------------------------------
sleep 5
if [ -S /var/run/aesmd/aesm.socket ]; then
    say "AESMD: socket present"
else
    say "AESMD: NO SOCKET"
fi
if pgrep -f aesm_service >/dev/null 2>&1 || \
   [ -n "$(ps | grep aesm_service | grep -v grep)" ]; then
    say "AESMD: process alive"
else
    say "AESMD: process NOT alive"
fi

# --- dockerd ------------------------------------------------
# Poll the daemon itself, not just the socket file: dockerd
# binds the socket before it finishes initializing, and a
# version call against a still-initializing daemon fails.
i=0
while ! $D version >/dev/null 2>&1 && [ $i -lt 90 ]; do
    sleep 2; i=$((i+1))
done
if $D version >/dev/null 2>&1; then
    say "DOCKERD: answers ($($D version --format '{{.Server.Version}}' 2>/dev/null))"
else
    say "DOCKERD: NO ANSWER"
fi

# --- data root on the assigned disk -------------------------
if [ -b /dev/nvme0n1 ]; then
    mkdir -p /var/lib/docker
    if mount -t ext4 /dev/nvme0n1 /var/lib/docker 2>/dev/null; then
        say "DATA-DISK: mounted at /var/lib/docker"
        # busybox here has killall but no pkill; the kill
        # must be verified, not assumed - a daemon that
        # survives keeps serving its pre-mount data root
        # while path lookups already see the mounted disk.
        killall dockerd 2>/dev/null
        i=0
        while [ -n "$(ps | grep '[d]ockerd --config-file')" ] && [ $i -lt 45 ]; do
            sleep 2; i=$((i+1))
        done
        if [ -n "$(ps | grep '[d]ockerd --config-file')" ]; then
            killall -9 dockerd 2>/dev/null
            sleep 3
        fi
        i=0
        while ! $D version >/dev/null 2>&1 && [ $i -lt 90 ]; do
            sleep 2; i=$((i+1))
        done
        if $D version >/dev/null 2>&1 && [ -d /var/lib/docker/overlay2/l ]; then
            say "DOCKERD-RESTART: answers after data-root mount"
        else
            say "DOCKERD-RESTART: NO ANSWER"
        fi
    else
        say "DATA-DISK: mount FAILED"
    fi
else
    say "DATA-DISK: no /dev/nvme0n1 attached"
fi
$D info 2>/dev/null | grep -E "Storage Driver|Docker Root Dir" | \
    while read -r l; do say "DOCKER-INFO: $l"; done

# --- pivot_root probe (kernel vs runtime isolation) --------
# runc jails container processes with pivot_root; if that
# fails, this probe says whether the syscall shape itself
# fails from this image's initramfs root (kernel/root
# level) or only in the overlay/runtime path.
mkdir -p /tmp/pvt/new
if unshare -m /bin/sh -c '
    mount -t tmpfs tmpfs /tmp/pvt/new &&
    mkdir -p /tmp/pvt/new/old &&
    cd /tmp/pvt/new && pivot_root . old' 2>/tmp/pvt/err; then
    say "PIVOT-PROBE: tmpfs new-root ok"
else
    say "PIVOT-PROBE: tmpfs new-root FAIL: $(cat /tmp/pvt/err)"
fi
mkdir -p /tmp/pvt/rootfs
if unshare -m /bin/sh -c '
    mount --bind /tmp/pvt/rootfs /tmp/pvt/rootfs &&
    cd /tmp/pvt/rootfs && pivot_root . .' 2>/tmp/pvt/err2; then
    say "PIVOT-PROBE: runc-shape ok"
else
    say "PIVOT-PROBE: runc-shape FAIL: $(cat /tmp/pvt/err2)"
fi

# --- container legs -----------------------------------------
imp_out=$($D import /fixture.tar tinyc-fixture:158 2>&1)
imp_rc=$?
if [ $imp_rc -ne 0 ]; then
    say "IMPORT: FAILED rc=$imp_rc: $imp_out"
    say "IMPORT: overlay2 tree: $(ls /var/lib/docker/overlay2 2>&1 | tr '\n' ' ')"
    say "IMPORT: l-dir: $(ls /var/lib/docker/overlay2/l 2>&1 | tr '\n' ' ')"
else
    say "IMPORT: ok"
fi
if $D run --rm --network none tinyc-fixture:158 \
        /bin/busybox echo CONTAINER-RUN-OK 2>&1 | grep -q CONTAINER-RUN-OK; then
    say "CONTAINER: PASS (busybox run, output returned)"
else
    say "CONTAINER: FAIL"
fi
$D run --rm --network none tinyc-fixture:158 /app/hello >/dev/null 2>&1
rc=$?
if [ $rc -eq 42 ]; then
    say "CONTAINER-EXITCODE: PASS (42 returned)"
else
    say "CONTAINER-EXITCODE: FAIL rc=$rc"
fi
# Gramine's PAL calls personality(ADDR_NO_RANDOMIZE),
# which the daemon's default seccomp profile blocks; the
# seccomp=unconfined opt is part of Gramine's documented
# container run shape (see the run spec).
out=$($D run --rm --network none --security-opt seccomp=unconfined \
  tinyc-fixture:158 /bin/sh -c \
  'cd /app && exec /usr/lib/x86_64-linux-gnu/gramine/direct/loader /usr/lib/x86_64-linux-gnu/gramine/direct/libpal.so init hello' 2>&1)
rc=$?
if [ $rc -eq 42 ] && echo "$out" | grep -q GRAMINE-HELLO; then
    say "GRAMINE-DIRECT-CONTAINER: PASS"
else
    say "GRAMINE-DIRECT-CONTAINER: FAIL rc=$rc out=$out"
fi
out=$($D run --rm --network none --security-opt seccomp=unconfined \
  -v /var/run/aesmd:/var/run/aesmd \
  tinyc-fixture:158 /bin/sh -c \
  'cd /app && exec /usr/lib/x86_64-linux-gnu/gramine/sgx/loader /usr/lib/x86_64-linux-gnu/gramine/sgx/libpal.so init hello' 2>&1)
if echo "$out" | grep -q "Cannot open /dev/sgx_enclave"; then
    say "GRAMINE-SGX-CONTAINER: HARDWARE-ABSENT at enclave device (expected here)"
elif echo "$out" | grep -qiE "cannot open shared|no such library|aesmd|permission denied"; then
    say "GRAMINE-SGX-CONTAINER: STACK-DEFECT: $out"
else
    say "GRAMINE-SGX-CONTAINER: OTHER: $out"
fi

say "DONE"
sync

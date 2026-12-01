#!/usr/bin/env python3
# Build a minimal Android rootfs that lets qemu-aarch64 (user
# mode) execute aarch64-linux-android binaries through the
# GENUINE Bionic runtime: the linker64 and libc/libm/libdl
# binaries are taken from Google's API 30 arm64-v8a system
# image, not reimplemented or substituted.
#
#   python3 tests/android_rootfs.py <rootfs-dir> [work-dir]
#
# The system image zip (548 MB) is downloaded once into
# <work-dir> (default: <rootfs-dir>/../android-sysimg) and kept
# there; its CRC is verified before every use. The image is a
# GPT disk whose "super" partition holds liblp dynamic
# partitions; the "system" logical partition is carved out,
# the runtime APEX payload is opened, and the rootfs is
# assembled to mirror a device's layout:
#
#   <rootfs>/system/bin/linker64        (real file)
#   <rootfs>/system/lib64/*             (from the image; the
#                                        four Bionic symlinks
#                                        rewritten relative so
#                                        they resolve inside
#                                        the rootfs under
#                                        qemu -L)
#   <rootfs>/apex/com.android.runtime/  (bin/linker64,
#                                        lib64/bionic/*.so)
#
# Extraction uses debugfs (e2fsprogs) and dd only - no mount,
# no root. A marker file in the rootfs makes re-runs no-ops.
#
# Image layout facts below were measured on
# arm64-v8a-30_r02.zip (system-images;android-30;default;
# arm64-v8a), sha256 of the zip is not pinned because Google
# re-publishes the same path; the zip CRC check plus the ext4
# magic assertions at every carve step pin the content.
import os
import struct
import subprocess
import sys
import zipfile

ZIP_URL = ('https://dl.google.com/android/repository/sys-img/'
           'android/arm64-v8a-30_r02.zip')
ZIP_NAME = 'arm64-v8a-30_r02.zip'
ZIP_SIZE = 548363615


def run(cmd, **kw):
    subprocess.run(cmd, check=True, **kw)


def download_zip(path):
    # Segmented download with per-segment size verification:
    # a single 548 MB stream through a proxy can silently
    # corrupt, and the failure only shows up as a bad zip much
    # later. Each segment is retried until its size is exact.
    import urllib.request
    total, nseg = ZIP_SIZE, 16
    seg = (total + nseg - 1) // nseg
    parts = []
    for i in range(nseg):
        a = i * seg
        b = min(total - 1, (i + 1) * seg - 1)
        want = b - a + 1
        part = f'{path}.part{i:02d}'
        for _ in range(6):
            if os.path.exists(part) and \
                    os.path.getsize(part) == want:
                break
            req = urllib.request.Request(
                ZIP_URL, headers={'Range': f'bytes={a}-{b}'})
            with urllib.request.urlopen(req) as r, \
                    open(part, 'wb') as out:
                while True:
                    chunk = r.read(1 << 20)
                    if not chunk:
                        break
                    out.write(chunk)
        if os.path.getsize(part) != want:
            raise SystemExit(f'download: segment {i} size '
                             f'{os.path.getsize(part)} != {want}')
        parts.append(part)
    with open(path, 'wb') as out:
        for part in parts:
            with open(part, 'rb') as f:
                while True:
                    chunk = f.read(1 << 20)
                    if not chunk:
                        break
                    out.write(chunk)
            os.unlink(part)


def ensure_zip(work):
    path = os.path.join(work, ZIP_NAME)
    for attempt in range(3):
        if os.path.exists(path) and \
                os.path.getsize(path) == ZIP_SIZE:
            try:
                with zipfile.ZipFile(path) as z:
                    if z.testzip() is None:
                        return path
            except zipfile.BadZipFile:
                pass
            print('cached zip failed CRC, re-downloading')
            os.unlink(path)
        download_zip(path)
    raise SystemExit('could not obtain a CRC-valid system '
                     'image zip')


def gpt_partition(img, name):
    with open(img, 'rb') as f:
        f.seek(512)
        hdr = f.read(92)
        assert hdr[:8] == b'EFI PART', 'no GPT header'
        plba = struct.unpack('<Q', hdr[72:80])[0]
        n = struct.unpack('<I', hdr[80:84])[0]
        sz = struct.unpack('<I', hdr[84:88])[0]
        f.seek(plba * 512)
        for _ in range(n):
            e = f.read(sz)
            if e[:16] == b'\x00' * 16:
                continue
            first, last = struct.unpack('<QQ', e[32:48])
            pname = e[56:128].decode('utf-16-le').rstrip('\x00')
            if pname == name:
                return first * 512, (last - first + 1) * 512
    raise SystemExit(f'GPT partition {name} not found')


def lp_partition(super_img, name):
    # liblp layout measured on this image (metadata v10.0):
    # geometry at +4096 (metadata_max_size at +40), metadata
    # slot 0 header at +12288, table descriptors at header+80
    # (12 bytes each: offset, num_entries, entry_size), table
    # data at header_size + offset, extent target_data is an
    # absolute 512-byte sector offset within super (verified
    # against the ext4 magic of every partition).
    with open(super_img, 'rb') as f:
        f.seek(4096)
        geo = f.read(52)
        assert struct.unpack('<I', geo[:4])[0] == 0x616C4467
        max_size = struct.unpack('<I', geo[40:44])[0]
        f.seek(12288)
        meta = f.read(max_size)
    assert struct.unpack('<I', meta[:4])[0] == 0x414C5030
    hsize = struct.unpack('<I', meta[8:12])[0]
    desc = {}
    for i, nm in enumerate(['partitions', 'extents', 'groups',
                            'block_devices']):
        desc[nm] = struct.unpack(
            '<III', meta[80 + i * 12:80 + i * 12 + 12])

    def entries(nm):
        off, num, esz = desc[nm]
        base = hsize + off
        return [meta[base + i * esz: base + (i + 1) * esz]
                for i in range(num)]

    exts = []
    for e in entries('extents'):
        nsec, ttype, tdata, _ = struct.unpack('<QIQI', e[:24])
        assert ttype == 0, 'non-linear extent'
        exts.append((tdata, nsec))
    for e in entries('partitions'):
        pname = e[:36].split(b'\x00')[0].decode()
        if pname != name:
            continue
        _, fei, ne, _ = struct.unpack('<IIII', e[36:52])
        assert ne == 1, f'{name} has {ne} extents'
        return exts[fei]
    raise SystemExit(f'liblp partition {name} not found')


def dd_slice(src, dst, skip_bytes, size_bytes):
    assert skip_bytes % 512 == 0 and size_bytes % 512 == 0
    run(['dd', f'if={src}', f'of={dst}', 'bs=512',
         f'skip={skip_bytes // 512}',
         f'count={size_bytes // 512}',
         'conv=sparse', 'status=none'])
    assert os.path.getsize(dst) == size_bytes


def check_ext4(img, label):
    with open(img, 'rb') as f:
        f.seek(1080)
        assert f.read(2) == b'\x53\xef', f'{label}: no ext4 magic'


def debugfs(img, cmd, *args):
    run(['debugfs', '-R', ' '.join((cmd,) + args), img],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def main():
    rootfs = os.path.abspath(sys.argv[1])
    work = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 \
        else os.path.join(os.path.dirname(rootfs),
                          'android-sysimg')
    marker = os.path.join(rootfs, '.tinyc-android-rootfs')
    if os.path.exists(marker):
        print(f'android rootfs: cached at {rootfs}')
        return
    os.makedirs(work, exist_ok=True)
    zpath = ensure_zip(work)

    stage = os.path.join(work, 'stage')
    os.makedirs(stage, exist_ok=True)
    sysimg = os.path.join(stage, 'system.img')
    with zipfile.ZipFile(zpath) as z:
        info = z.getinfo('arm64-v8a/system.img')
        if not (os.path.exists(sysimg) and
                os.path.getsize(sysimg) == info.file_size):
            with z.open(info) as src, open(sysimg, 'wb') as out:
                while True:
                    chunk = src.read(8 << 20)
                    if not chunk:
                        break
                    out.write(chunk)
            assert os.path.getsize(sysimg) == info.file_size

    off, size = gpt_partition(sysimg, 'super')
    super_img = os.path.join(stage, 'super.img')
    dd_slice(sysimg, super_img, off, size)

    tdata, nsec = lp_partition(super_img, 'system')
    part = os.path.join(stage, 'system-part.img')
    dd_slice(super_img, part, tdata * 512, nsec * 512)
    check_ext4(part, 'system partition')

    # The runtime APEX carries the real Bionic.
    apex_zip = os.path.join(stage, 'com.android.runtime.apex')
    debugfs(part, 'dump',
            '/system/apex/com.android.runtime.apex', apex_zip)
    payload = os.path.join(stage, 'apex_payload.img')
    with zipfile.ZipFile(apex_zip) as z:
        with z.open('apex_payload.img') as src, \
                open(payload, 'wb') as out:
            while True:
                chunk = src.read(8 << 20)
                if not chunk:
                    break
                out.write(chunk)
    check_ext4(payload, 'apex payload')

    os.makedirs(os.path.join(rootfs, 'system', 'bin'),
                exist_ok=True)
    os.makedirs(os.path.join(rootfs, 'system'), exist_ok=True)
    apex_root = os.path.join(rootfs, 'apex',
                             'com.android.runtime')
    os.makedirs(apex_root, exist_ok=True)
    debugfs(payload, 'rdump', '/bin', apex_root)
    debugfs(payload, 'rdump', '/lib64', apex_root)
    debugfs(part, 'rdump', '/system/lib64',
            os.path.join(rootfs, 'system'))

    # The interpreter must be a real file: qemu -L loads it
    # through the host kernel, which would resolve an absolute
    # symlink against the host root.
    run(['cp', os.path.join(apex_root, 'bin', 'linker64'),
         os.path.join(rootfs, 'system', 'bin', 'linker64')])
    # Bionic symlinks in /system/lib64 are absolute on a device
    # (/apex/...); rewrite them relative so they resolve inside
    # this rootfs when the guest opens them through qemu -L.
    lib64 = os.path.join(rootfs, 'system', 'lib64')
    for entry in os.listdir(lib64):
        p = os.path.join(lib64, entry)
        if os.path.islink(p):
            target = os.readlink(p)
            if target.startswith('/'):
                rel = os.path.relpath(target.lstrip('/'),
                                      'system/lib64')
                os.unlink(p)
                os.symlink(rel, p)
    with open(marker, 'w') as f:
        f.write('api30 arm64-v8a bionic rootfs\n')
    print(f'android rootfs: built at {rootfs}')


if __name__ == '__main__':
    main()

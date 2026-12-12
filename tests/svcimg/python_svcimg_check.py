"""Round 213 CI check, Python leg (pair since round 236):
the service deployment pair - the peer service image and
its partition plan - is a separate component
(svcimg-<arch>-none) that is fetched only when a flat link
actually references the service surface.

Driven by run_svcimg_checks.sh with the consumer venv's python
(the wheel installed), and:
  TINYC_TARGET_TRIPLE=x86_64-none
  TINYC_COMPONENT_BASE_URL=file://<this job's components-out>
  TINYC_COMPONENT_CACHE=<fresh empty dir>
argv: <work-dir> <payload.c path>
The assertions mirror the npm leg's, by cache contents and
download records.
"""
import os
import shutil
import sys

import tinyc

WORK = sys.argv[1]
PAYLOAD = sys.argv[2]
CACHE_BASE = os.environ['TINYC_COMPONENT_CACHE']
os.makedirs(WORK, exist_ok=True)
os.chdir(WORK)
shutil.copyfile(PAYLOAD, 'payload.c')


def version_dir():
    dirs = [os.path.join(CACHE_BASE, d) for d in os.listdir(CACHE_BASE)
            if os.path.isdir(os.path.join(CACHE_BASE, d, 'downloads'))]
    assert len(dirs) == 1, f'expected one cache version dir, got {dirs}'
    return dirs[0]


def walk(d):
    out = []
    for root, _dirs, files in os.walk(d):
        out += [os.path.join(root, f) for f in files]
    return out


def downloads():
    d = os.path.join(version_dir(), 'downloads')
    return sorted(os.listdir(d)) if os.path.isdir(d) else []


with open('plain.c', 'w') as f:
    f.write('#include "tinycplat.h"\n'
            'int main(void){ tinycplat_puts("plain\\n"); return 0; }\n')

# (a) plain flat program: no image anywhere.
rc, _out = tinyc.run_cli_capture(
    ['plain.c', '-Wl,-Ttext=0x100000', '-o', 'plain.bin'])
assert rc == 0, f'plain compile rc={rc}'
assert os.path.exists('plain.bin')
assert not os.path.exists('service-x86_64-peer-none.img'), \
    'peer image placed beside a non-service program'
assert not os.path.exists('peerplan-x86_64.bin'), \
    'peerplan placed beside a non-service program'
imgs = [p for p in walk(version_dir()) if p.endswith('.img')]
assert imgs == [], f'image in cache after plain compile: {imgs}'
plans = [p for p in walk(version_dir())
         if os.path.basename(p).startswith('peerplan-')]
assert plans == [], f'plan in cache after plain compile: {plans}'
assert [f for f in downloads() if 'svcimg' in f] == [], \
    f'svcimg downloaded for plain program: {downloads()}'
print('(a) plain: OK, downloads =', downloads())

# (b) service-referencing program: exactly one svcimg.
rc, _out = tinyc.run_cli_capture(
    ['payload.c', '-Wl,-Ttext=0x100000', '-o', 'payload.bin'])
assert rc == 0, f'payload compile rc={rc}'
assert os.path.exists('payload.bin')
assert os.path.exists('service-x86_64-peer-none.img'), \
    'peer image not placed beside the service program'
assert os.path.exists('peerplan-x86_64.bin'), \
    'peerplan not placed beside the service program'
svc = [f for f in downloads() if 'svcimg' in f]
assert len(svc) == 1 and svc[0].startswith('tinyc-svcimg-x86_64-none-'), svc
assert len([p for p in walk(version_dir()) if p.endswith('.img')]) == 1
assert len([p for p in walk(version_dir())
            if os.path.basename(p).startswith('peerplan-')]) == 1
print('(b) service via run_cli: OK, svcimg downloads =', svc)

# (c) again via the State API: no further download.
before = {f: os.stat(os.path.join(version_dir(), 'downloads', f)).st_mtime_ns
          for f in downloads()}
st = tinyc.State(tinyc.TCC_OUTPUT_EXE)
st.add_file('payload.c')
st.output_file('payload2.bin')
st.close()
assert os.path.exists('payload2.bin')
after = {f: os.stat(os.path.join(version_dir(), 'downloads', f)).st_mtime_ns
         for f in downloads()}
assert after == before, 'second service compile re-downloaded'
print('(c) service via State, no re-download: OK')
print('SVCIMG PYTHON CHECK PASS')

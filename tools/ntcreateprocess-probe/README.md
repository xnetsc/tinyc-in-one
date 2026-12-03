# NtCreateProcess clone probe (round 102)

Measurement harness, not product code. `probe.c` tests whether
`NtCreateProcess` / `NtCreateProcessEx` with a NULL section handle still
clone the caller's address space on current Windows (the historical NT
fork primitive), whether a child thread carrying the parent's captured
context resumes at the clone point, and whether writes in the child split
copy-on-write while a real shared section stays shared.

Built and run only by the temporary branch workflow
`.github/workflows/probe-round102.yml` on a real Windows runner; see the
round 102 CHECK for the verdict and evidence.

# Running an SGX application in a container: the run spec

The daemon's device cgroup must not block the SGX devices;
the shipped daemon configuration leaves the default device
rule permissive for the two SGX nodes (they are useless
without SGX hardware and harmless as device files - access
control is the enclave launch policy in the PSW, as on a
stock Linux).  A container that runs an SGX application is
started with:

    docker run --rm \
      --device /dev/sgx_enclave --device /dev/sgx_provision \
      --security-opt seccomp=unconfined \
      -v /var/run/aesmd:/var/run/aesmd \
      -v /dev/shm:/dev/shm \
      <image> <command>

- /dev/sgx_enclave: enclave creation/launch (the Gramine
  loader's first SGX touch; on a machine without SGX this
  node does not exist and the run fails there - that is the
  hardware-absent signature, distinct from a missing library
  or a blocked device).
- /dev/sgx_provision: provision key access for attestation.
- /var/run/aesmd: the AESM socket, for launch tokens and
  quote generation through the host-side (service-side)
  aesmd the image supervises.
- /dev/shm: Gramine's SGX PAL uses POSIX shared memory for
  its host-side bookkeeping.
- --security-opt seccomp=unconfined: Gramine's PAL calls
  personality(ADDR_NO_RANDOMIZE), which the daemon's
  default seccomp profile blocks with EPERM (measured in
  the acceptance boot); the opt is part of Gramine's own
  documented container run shape.

On a machine without SGX hardware the two device nodes do
not exist, and the --device flags are then omitted: the
run is identical otherwise, and the application fails at
its own open of the enclave device - the hardware-absent
signature the acceptance asserts.  The acceptance suite
(tests/sgx-docker) runs this specification in the service
image.

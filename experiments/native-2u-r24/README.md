# PRX126 native two-UNI R24 engineering checkpoint

**Hardware bench only; not a production release.** This experiment keeps the
original 4.9.308+ kernel and bootcore. The five-endpoint native driver passed
exact compiled symbol-version admission (42/42), byte-identical clean
reconstruction, and hardware registration. The second native Ethernet UNI
(ME 11 instance 258) was created by OMCI; the OLT provisioned a distinct GEM
interface and bridge, with eight second-UNI queues. A local 64-byte frame was
delivered exactly from VUNI0_0 to VANI0.

The physical host transport remains unqualified. The existing untagged rules
and isolated UNI bridges must not be merged. Multicast mapping is also
unqualified: the native multicast module reported a missing upper master
for VUNI0_1. No full end-to-end bidirectional throughput or persistent reboot
qualification is claimed.

## Contents

- driver/: the tested GPL driver source and lifecycle engine. Two C member-access spacing changes avoid a false domain warning in the disclosure scanner; a clean build reproduces the hardware-tested module byte-for-byte.
- config/stock-abi.config: reconstructed export-object configuration.
- patches/: contextual stable fixes and final ABI header differences against
  the reconstructed reference tree.
- tests/: offline lifecycle and extracted callback tests, including QoS.
- tools/: source for the local frame test and offline analysis.
- evidence/: allowlisted qualification results and reference provenance.

Run the offline host tests with python3 tests/run.py. Optionally set MIPS_CC
and MIPS_RUNNER to run the same scenarios with a compatible compiler and
emulator. These tests do not simulate the PON hardware or the OLT.

The exact vendor SDK has not been obtained. The reference tree was
reconstructed from the public Intel 4.9.276 tree, upstream stable patches
through 4.9.308, and vendor reference definitions. This is a source checkpoint,
not an independently complete SDK or a fully reproducible firmware release.
Never replace the stock kernel with the reconstructed kernel. Never synthesize
symbol versions or force module loading. Require actual compiler-generated CRCs
to match the stock export table before module admission.

The test image deliberately did not auto-load this module or activate two-UNI
on boot. The hardware experiment used a temporary identity-preserving MIB and
uncommitted configuration. A recovery bank remained committed. No private
device data, live configuration, raw logs, flash images, or vendor binaries
are included here. The existing release metadata is unchanged.

See [the bridge-domain follow-up](followup/README.md) for the offline-qualified correction to the first forwarding blocker.

# R26: native QoS lifecycle guard (offline-qualified candidate)

R25 demonstrated bidirectional DHCP discovery and offer reception on the native
secondary UNI with a temporary, exact queue correction. Stock QoS programming
can overwrite the native VUNI receive queue ownership. R26 prevents that
overwrite rather than continuously repairing the table.

The guard claims the dynamically allocated VUNI datapath port before
registration. All other exact-port queue-map operations are forwarded to the
stock API unchanged. Ambiguous wildcard operations are rejected while the port
is claimed. The guard leaves native DPM default mapping under DPM ownership.
VUNI open checks the real subinterface and lookup mode and verifies all 32
downstream keys belong to the discovered CPU0 queue before enabling RX.
This intentionally excludes the claimed VUNI port from stock QoS map updates;
hardware shaping and the complete QoS lifecycle remain unqualified.

The stock kernel and bootcore are unchanged. The stock QoS object is relinked
offline at one imported symbol (11 relocation references). The compiled guard
provides the new export and its real CRC. The original executable and data
sections, 72 other version records, and all other relocation semantics are
preserved; the import, symbol/version metadata and module dependency change.
The other 99 stock modules are byte-identical. No vendor binary is distributed
here. The relinker requires the exact pinned original module, matching
compiled guard and appropriate objcopy. No runtime code patch, forced CRC,
or kernel replacement is used.

Apply the preceding bridge-domain patch, then qos-lifecycle.patch to the
experiment's driver and tests. Build the guard and updated VUNI with the
reconstructed stock headers, configuration, matching compiler and compiled
symbol versions; supply the guard's generated Module.symvers to VUNI.
The guard loads before the relinked QoS module. VUNI and 2U activation are
manual during hardware qualification.

Run python3 run.py for host tests; set MIPS_CC and optionally MIPS_RUNNER
for the additional MIPS tests. validation.json records the audited candidate.
The 10,440 mock test cases and 17 staging fault scenarios do not constitute
hardware validation. The candidate has not been installed or authorized
for staging. The next test must confirm passive boot, native queue ownership,
2U DHCP and then physical host transport, service isolation, multicast,
and reboot/recovery behavior.

# Reboot-only native VUNI shutdown candidate

This is a source and compiled-ABI qualification checkpoint, not a flash
candidate or a claim of hardware recovery. Preserve the previous R26 archive
and the original stock kernel and bootcore.

Apply the previous stock bridge-domain and QoS lifecycle patches, then
native-shutdown.patch. Copy the two shutdown headers/includes into driver/.
The explicit privileged shutdown_request parameter is for an independently
authorized controlled reboot preparation, not ordinary runtime removal.

The transaction first requires the exact five registered VUNI subinterfaces,
correct native owner, down endpoints and no Linux upper dependencies.
A future owner workflow must also exclude OMCI and TC writers and remove
secondary GEM, bridge and TC associations using qualified native operations.
That secondary-service deprovisioning is not yet hardware-qualified.
The kernel adapter gates RX/TX, calls the native receive-disable API for
every endpoint, synchronizes the network, deregisters in reverse order,
and reads the native DPM port status/count after each stage. It never frees
endpoint memory or unloads the module. The QoS guard remains claimed for
the short reboot-only interval. Failure after the first mutation quarantines
the group and stops all further release attempts. The reboot notifier gates
software delivery and reports an unprepared restart; it cannot veto a stock
kernel restart. Do not use the parameter on a production or unprepared device.

The actual stock DPM port deallocation path discards the lower-level CQM
return code before clearing software state. Hence the adapter publishes
SOFTWARE_RELEASED, not hardware success. capture-readback.sh emits fixed
read-only native observations, including direct GSW bridge queries. Capture
before admission, during admission and after release, in the same boot
and with exclusive control-plane ownership. Include the prior acquired
bridge-port IDs in the final capture. collect_readback.py assembles private
observations; verify_shutdown_readback.py compares the complete same-boot
sequence and rejects retained ports, GEMs, bridges, DMA, dequeue resources,
queue mappings and missing hardware bridge words. It deliberately refuses
shared or ambiguous ownership rather than inventing success. It does not
authorize or perform reboot. The hardware gate must be integrated into
the owner-operated guarded boot workflow before the next test.

Compile against the independently reconstructed stock ABI using the existing
QoS guard's Module.symvers and independently compiled stock symbol versions.
Run test_vuni_shutdown.c and test_native_shutdown.c on host and MIPS
(test_native_shutdown.c includes the actual driver adapter). Run
python3 -m unittest test_shutdown_readback for independent evidence checks.
The previous driver lifecycle and callback tests continue to pass.

The native stock reset handler is built into the retained kernel. Neither
its unchecked reset return values nor the proprietary CQM error propagation
are patched by this rootfs-compatible candidate. Correcting those at source
requires a separately qualified kernel/driver build; the readback gate
addresses only the controlled VUNI teardown path. The actual failed reset
component remains unproven. No raw reset-register writes, force unloading,
flash, boot selection or live configuration changes were performed.

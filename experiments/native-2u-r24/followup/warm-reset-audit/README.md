# Stock PRX126 warm-reset audit

R26 remained offline. The R25-to-committed-R3 rollback requested reboot,
then briefly recovered management and passed the native Bank B check.
A subsequent SSH banner exchange timed out eight seconds after that
verification. No R26 staging attempt or stage receipt exists. Both bank
manifests retain the earlier rootfs digests and identical original kernel
and bootcore digests. A physical reseat restored management and WAN service;
the live boot reports POR_RESET and native PON status current=51.

## What is established

- The R25 bench admitted all five native VUNI endpoints, created secondary
  OMCI/GEM provisioning, and demonstrated a matching DHCP discovery/offer
  after a temporary exact queue correction. No lease was accepted. The map
  was restored and secondary RX isolated before rollback.
- R25 pins module ownership and callback memory; its release transaction is
  qualified only for startup failure rollback. It lacks a reboot notifier
  or shutdown callback. Disabling RX does not deregister the five endpoints
  or free the datapath device and hardware resources.
- The vendor PRX300 device tree documents a known global software-reset
  hardware issue and prescribes explicit GPHY reset/power-down/CDB reset
  before global reset. The live PRX126 reset controller has exactly that
  four-step sequence. The workaround is already present.
- The actual stock kernel restart handler calls the reset assertion helper
  for each configured reset ID and does not test individual return values.
  The corresponding source helper can fail or time out; the intentional
  GPHY power-down exception has no reset acknowledgement bit.
- Exact stock Ethernet, PON Ethernet and PON mailbox modules register
  platform drivers with zero shutdown pointers (and no relocation at
  those pointers). Their remove functions are not reboot shutdown hooks.
- The actual CQM remove callback calls the reserved-memory release function
  and returns zero, consistent with the vendor reference. This alone is
  not a DMA drain. The reference CQM driver has no shutdown callback.
- A previous stock R3-to-R3 software reboot reached SSH on a new
  GLOBAL_SW_RESET boot, with OMCI not yet started at the first probe.
  That earlier observation did not qualify sustained internet service.
- The recovered cold boot has no native VUNI endpoints. The secondary
  DMA dequeue resource observed during R25 is absent from the active
  datapath dequeue inventory.

## Interpretation and qualification

The failure is associated with a warm reboot after admitted VUNI use,
not R26 execution or a newly written kernel. The exact failed component
is unknown: no failed-boot console trace or reset acknowledgement history
was retained. Possible contributors include retained DMA/bridge/queue
state and incomplete hardware reset/reinitialization. Do not treat a
successful SSH probe as proof of PON or WAN recovery. Do not infer an
observed reset acknowledgement failure from the unchecked return codes.

Preserve the original kernel and bootcore. Keep the known recovery bank
committed. First qualify a bounded, dependency-aware VUNI shutdown
transaction on the actual stock ABI, with OMCI secondary objects removed
before interface/resource teardown and no forced unloading. Validate
quiescence and resource ownership. Record native reset cause, PON
registration, management, and sustained primary WAN forwarding after
controlled boots. Any uncertain teardown must stop before reboot; do not
apply undocumented resets or raw register writes as a workaround.

No firmware revision increment, device write, reboot, driver load or
hardware configuration change was performed during this audit.

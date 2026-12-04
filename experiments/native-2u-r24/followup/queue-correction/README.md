# R25 native downstream queue correction

A bounded native hardware experiment changed exactly sixteen mode-2 lookup
entries for the assigned secondary VUNI, preserving the rest of the displayed
lookup table. The existing high classes already pointed to the working CPU
queue. Low classes had been overwritten by QoS programming with queues
associated with the VUNI DMA dequeue port. During the corrected test, a
transaction-filtered DHCP discovery produced a matching offer at VANI0, with
no matching primary-path capture, no capture loss and no OMCI RX increment.
The complete displayed original mapping was restored and the secondary
endpoints were isolated. No lease was accepted.

The source files here are an offline integration candidate. The native
adapter compiles against the reconstructed stock ABI; the two queue API CRCs
are actual compiled values matching the stock exports. The transaction core
passed 70 host and 70 emulated MIPS test scenarios. It validates the exact
old owners, writes only the sixteen reviewed keys, checks readback, and
restores attempted changes on error. Loss of the ownership guard or
unverifiable restoration requires quarantine, not traffic activation.

The adapter is deliberately not a loadable module. Its caller must own and
quiesce the affected endpoints, verify mode and queue ownership, and serialize
native QoS updates across the entire transaction. The existing QoS driver may
overwrite the corrected keys again. Do not enable the secondary interfaces
until a fail-closed integration addresses this lifecycle issue. Runtime queue
numbers and subinterface assignments must be discovered, not hard-coded.

The DHCP diagnostic accepts only packets matching its generated transaction
and hardware address. It prints counts and framing offsets, not packet
contents. Run only on an explicitly authorized isolated bench after verifying
the native mapping. It is discovery-only, not a DHCP client.

Remaining work: native QoS lifecycle integration, IP and physical host
forwarding, service separation, multicast, and persistence/recovery tests.
No new firmware revision is created by this source checkpoint.

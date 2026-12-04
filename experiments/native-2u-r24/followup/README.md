# Native two-UNI follow-up: bridge-domain correction and lifecycle work

R24 successfully registered and provisioned the second Ethernet UNI, but a
single DHCP discovery-only test on the native virtual endpoint produced no
matching offer. The driver reported one successful transmit; this did not
establish GEM delivery. The hardware bridge-port map for the secondary
unicast endpoint was empty, while its GEM had the reverse membership.

The live stock driver uses the seven-domain ABI: unicast UNI 0, unicast ANI 1,
multicast 2, broadcast 3 and 4, upstream 5, IP host 6. The older five-domain
header assigned incorrect IDs. In particular, the unicast member mask 0x05
did not contain domain 1. The archived AVM vendor header and VUNI source agree
with the observed stock domain IDs. The patch restores the seven-domain
header and the reference VUNI unicast mask 0x0b.

The corrected module compiles against the same reconstructed stock ABI,
matches all 42 imported CRCs, and passes 204 scenarios on each of host and
emulated MIPS. Numeric domain IDs and masks are tested directly, independent
of symbolic enum ordering. No switch registers were changed.

To review or test the source change offline, copy the experiment directory
to a scratch workspace, apply the patch there with patch -p1, and run
python3 tests/run.py. The tested R24 source above remains unchanged except
for non-semantic publication whitespace.

At this historical offline checkpoint the correction had not been loaded.
The earlier R24 driver was pinned and could not safely be force-unloaded. Hardware bridge membership, DHCP discovery
return path, multicast, host-side tagged separation, and reboot persistence
were admission requirements at that checkpoint. The later R25 results below supersede its hardware status.

## R25 bench candidate

The corrected source was packaged for the next guarded hardware test as R25. The public source plus correction patch reproduces its linked module byte-for-byte. The stock kernel and bootcore are unchanged; the reviewed installer writes only the inactive root filesystem and passed 17 offline stage-tail fault scenarios. All 42 imported CRCs and 408 mock scenarios passed. Hardware forwarding and safe persistence are not yet verified. See r25-bench-validation.json. No firmware binary or active configuration is distributed.

## R25 hardware results

The corrected domain IDs and masks were verified on the running stock kernel. Native OMCI instance 258 and its distinct GEM were provisioned. Both directions of the secondary bridge membership are now present in the actual switch table, with no cross-service members. A discovery-only DHCP test returned no matching offer on the virtual host endpoint. During a 3.28-second observation, four downstream packets appeared at the secondary switch egress and dequeue port 24, but no additional packets arrived at VANI0. The exact downstream reinsertion/CPU delivery mechanism remains unqualified. See r25-hardware-validation.json. No persistent configuration or flash changes were performed in this hardware test.

## R25 downstream queue test (later hardware evidence)

See [queue-correction](queue-correction/README.md) for the subsequent bounded
test. A matching DHCP offer reached the secondary virtual endpoint after a
temporary exact queue correction; the mapping was restored and the secondary
path isolated. No lease was accepted or persistent configuration committed.

## R26 offline bench and shutdown work

See [QoS lifecycle guard](qos-lifecycle-guard/README.md) for the offline
candidate intended to prevent stock QoS from overwriting VUNI queue ownership.
R26 was not flashed: the preceding R25-to-recovery-bank warm reboot lost
management and forwarding after briefly recovering. Physical reseating
restored service.

See [warm-reset audit](warm-reset-audit/README.md) and
[shutdown candidate](warm-reset-audit/shutdown-candidate/README.md) for the
native teardown candidate and independent hardware readback gate. The latest
shutdown source is not integrated into a new flash image; hardware release,
secondary dependency removal and warm-reset reliability remain unqualified.

#!/bin/sh
# Fixed, read-only native snapshot for a future independently authorized
# bench shutdown. Emits sections on stdout; no network/driver modifications.
set -eu
printf '=== boot_id\n'; cat /proc/sys/kernel/random/boot_id
printf '=== uptime\n'; cat /proc/uptime
printf '=== port\n'
x=$(timeout 4 cat /sys/kernel/debug/dp/port)
port_dump=$x
printf '%s\n' "$x" | grep -E '^[0-9][0-9]:(module=| rx_err_drop=)|^[[:space:]]*(status:|deq_ports:|num_subif:|\[[0-9]+\]:subif=|bp=)'
printf '=== deq\n'
x=$(timeout 4 cat /sys/kernel/debug/dp/deq)
printf '%s\n' "$x" | grep '^deq_port:'
printf '=== qmap\n'; timeout 4 cat /sys/kernel/debug/cqm/qid_queue_map
printf '=== bridge\n'; timeout 4 cat /sys/kernel/debug/dp/br
for n in dma1rx dma1tx dma2rx dma2tx; do
 printf '=== %s\n' "$n"
 x=$(timeout 4 cat "/sys/kernel/debug/$n/chan_cfg")
 printf '%s\n' "$x" | grep -E '^Channel number|^Global channel number|^Channel OnOff|^Desc len|^Device id'
done
p=/sys/module/intel_pon_hgu_vuni/parameters
printf '=== shutdown_state\n'
if [ -f "$p/shutdown_state" ]; then cat "$p/shutdown_state"; else echo absent; fi
printf '=== shutdown_failed_step\n'
if [ -f "$p/shutdown_failed_step" ]; then cat "$p/shutdown_failed_step"; else echo absent; fi
printf '=== shutdown_port\n'
if [ -f "$p/shutdown_port" ]; then cat "$p/shutdown_port"; else echo absent; fi
# Include active bridge ports plus the explicit previously owned BPs passed
# by the authorized workflow. Never guess a port to modify; all calls GET.
for bp in "$@"; do
 case "$bp" in ''|*[!0-9]*) exit 2;; esac
 [ "$bp" -le 255 ] || exit 2
done
bps=$( { printf '%s\n' "$port_dump" | sed -n 's/^[[:space:]]*bp=\([0-9][0-9]*\)(.*/\1/p'; for bp in "$@"; do echo "$bp"; done; } | sort -nu)
[ -n "$bps" ] || exit 2
for bp in $bps; do
 case "$bp" in ''|*[!0-9]*) exit 2;; esac
 [ "$bp" -le 255 ] || exit 2
 printf '=== bridge_bp_%s\n' "$bp"
 x=$(timeout 4 switch_cli GSW_BRIDGE_PORT_CONFIG_GET "nBridgePortId=$bp")
 printf '%s\n' "$x" | grep -E '^[[:space:]]*(nBridgePortId|nBridgeId|nDestLogicalPortId|nBridgePortMapIndex\[[0-9]+\])[[:space:]]*='
done
printf '=== end_uptime\n'; cat /proc/uptime
printf '=== end_boot_id\n'; cat /proc/sys/kernel/random/boot_id

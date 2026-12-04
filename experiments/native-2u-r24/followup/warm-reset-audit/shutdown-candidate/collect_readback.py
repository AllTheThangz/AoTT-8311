#!/usr/bin/env python3
"""Assemble private, same-boot native readbacks from captured text.
Does not contact or modify a device. Hardware bridge reports are included in the same native capture interval.
Never treat an offline parse as authorization for a reboot.
"""
import argparse, hashlib, json, os, re, sys
from pathlib import Path
from verify_shutdown_readback import *
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("phase",choices=["before","admitted","released"])
    p.add_argument("capture",type=Path)
    p.add_argument("destination",type=Path)
    a=p.parse_args();os.umask(0o077)
    raw=a.capture.read_text()
    blocks=re.split(r"(?m)^=== ([a-z0-9_]+)\n",raw)
    require(blocks[0]=="" and len(blocks)%2==1,"malformed capture")
    keys=blocks[1::2];require(len(keys)==len(set(keys)),"duplicate section")
    parts=dict(zip(keys,blocks[2::2]))
    expected={"boot_id","uptime","port","deq","qmap","bridge","shutdown_state",
              "shutdown_failed_step","shutdown_port","end_uptime","end_boot_id"}|CONTROLLERS
    hw={k:val for k,val in parts.items() if re.fullmatch(r"bridge_bp_\d+",k)}
    require(set(parts)-set(hw)==expected and bool(hw),"incomplete native capture")
    for k,val in hw.items():
        parse_hw_bridge(val,int(k.rsplit("_",1)[1]))
    boot=parts["boot_id"].strip();end=parts["end_boot_id"].strip()
    require(boot==end,"boot changed during capture")
    start=float(parts["uptime"].split()[0]);finish=float(parts["end_uptime"].split()[0])
    require(0<=start<=finish and finish-start<=90,"invalid capture interval")
    ports=parse_ports(parts["port"])
    require(a.phase!="before" or not any(v.get("owner")=="aott-vuni00" for v in ports.values()),"baseline already admitted")
    meta={"phase":a.phase,"boot_id":boot,"end_boot_id":end,"complete":True,
          "start_uptime":start,"end_uptime":finish,"raw_sha256":hashlib.sha256(raw.encode()).hexdigest()}
    if a.phase=="released":
        for n in ("shutdown_state","shutdown_failed_step","shutdown_port"):
            meta[n]=int(parts[n].strip())
        require(meta["shutdown_state"]==2 and meta["shutdown_failed_step"]==-1,"software release not complete")
    a.destination.mkdir(mode=0o700)
    for name in {"port","deq","qmap","bridge"}|CONTROLLERS:
        (a.destination/name).write_text(parts[name])
    for k,val in hw.items():
        (a.destination/("bridge-"+k.rsplit("_",1)[1]+".txt")).write_text(val)
    (a.destination/"meta.json").write_text(json.dumps(meta,indent=2)+"\n")
    snapshot(a.destination)
    print("Captured private snapshot:",a.destination,"; not a reboot approval")
if __name__=="__main__":
    try:main()
    except (Blocked,ValueError,KeyError,OSError,TypeError) as e:print("BLOCKED:",e,file=sys.stderr);sys.exit(2)

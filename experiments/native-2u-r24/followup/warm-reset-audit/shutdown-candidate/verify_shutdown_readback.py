#!/usr/bin/env python3
"""Offline qualification of a *same-boot* native VUNI shutdown readback.

No device access, reset, configuration change or reboot. The caller must
capture complete native snapshots before driver load, during admission,
and after shutdown, with no intervening control-plane writer. The validator
does not grant authorization; any failed/missing observation blocks the
owner's guarded reboot workflow. A software port release alone is insufficient.
"""
import argparse, itertools, json, re, sys
from pathlib import Path
ENDPOINTS={"VANI0","VUNI0_0","VUNI0_1","VUNI0_us","VUNI0_2"}
CONTROLLERS={"dma1rx","dma1tx","dma2rx","dma2tx"}
class Blocked(RuntimeError):pass
def require(ok,msg):
    if not ok:raise Blocked(msg)
def one(pat,text):
    rows=re.findall(pat,text,re.M)
    require(len(rows)==1,"missing/ambiguous field: "+pat)
    return rows[0]
def parse_ports(text):
    p={}
    lines=re.split(r"(?m)^(?=\d\d:(?:module=| rx_err_drop=))",text)
    for block in lines:
        if not block:continue
        m=re.match(r"^(\d\d):(module=| rx_err_drop=)",block)
        require(m is not None,"unrecognized DPM port boundary")
        i=int(m[1]);require(i not in p,"duplicate port")
        if m[2].startswith(" "):
            p[i]={"allocated":False};continue
        name=one(r"\(name:\s*([^\)]+)\)",block).strip()
        status=one(r"^\s*status:\s*(\w+)\s*$",block)
        deq=one(r"^\s*deq_ports:\s*([\d ]+)\s*$",block)
        count=int(one(r"^\s*num_subif:\s*(\d+)\s*$",block))
        subifs=[]
        for chunk in re.split(r"(?m)^\s*(?=\[\d+\]:subif=)",block)[1:]:
            mm=re.match(r"\[\d+\]:subif=(0x[0-9a-fA-F]+).*?\(netif=([^)]*)\)",chunk)
            require(mm is not None,"unrecognized subinterface")
            bp=re.findall(r"(?m)^\s*bp=(\d+)\(",chunk)
            require(len(bp)==1,"missing bridge port")
            subifs.append({"id":int(mm[1],16),"name":mm[2],"bp":int(bp[0])})
        if name=="aott-vuni00":
            require(count==len(subifs),"incomplete native VUNI inventory")
        p[i]={"allocated":True,"owner":name,"status":status,
              "deq":[int(x) for x in deq.split() if int(x)!=65535],
              "count":count,"subifs":subifs}
    require(0 in p and 2 in p and 4 in p and len(p)>=12,"incomplete DPM port inventory")
    return p
def parse_deq(text):
    out={}
    for line in text.splitlines():
        m=re.match(r"^deq_port:\s*(\d+)\(ref=\s*(\d+)\)(.*)$",line)
        if m:
            q=int(m[1]);require(q not in out,"duplicate dequeue port")
            out[q]=[int(m[2]),m[3].strip()]
        else:require(not line.strip(),"unrecognized dequeue header")
    require(0 in out and len(out)>=2,"incomplete dequeue inventory")
    return out
def parse_dma(text):
    out={}
    for block in re.split(r"(?m)^(?=Channel number\s+)",text):
        if not block.strip() or block.startswith("-"):continue
        n=one(r"^Global channel number\s+(\d+\.\d+\.\d+)\s*$",block)
        require(n not in out,"duplicate DMA channel")
        out[n]=[one(r"^Channel OnOff\s+(On|Off)\s*$",block),
                int(one(r"^Desc len\s+(\d+)\s*$",block)),
                one(r"^Device id <client>\s+(\S+)\s*$",block)]
    require(bool(out),"empty DMA controller readback")
    return out
def parse_qmap(text):
    """Expand all displayed CQM pattern keys, preserving exact mode and qid.
    A missing pattern means undisplayed, not a verified numeric default.
    """
    out={};mode=None
    for line in text.splitlines():
        if not line.strip():continue
        hdr=re.search(r"\bmode=(\d+)\s*$",line)
        if hdr:
            mode=int(hdr[1]);require(0<=mode<=3,"unknown CQM lookup mode");continue
        m=re.fullmatch(r"\s*((?:[01x]\s+){14})(\d+)\s+\(0x[0-9a-fA-F]+\)\s*",line)
        require(mode is not None and m is not None,"unknown qmap row")
        vals=m[1].split();require(len(vals)==14,"bad qmap key width")
        for bits in itertools.product(*[("0","1") if v=="x" else (v,) for v in vals]):
            key=int("".join(bits),2);old=out.setdefault((mode,key),int(m[2]))
            require(old==int(m[2]),"conflicting overlapping qmap ownership")
    require(bool(out),"empty qmap readback")
    return out
def parse_hw_bridge(text,bp):
    require(int(one(r"^\s*nBridgePortId\s*=\s*(0x[0-9a-fA-F]+)\s*$",text),16)==bp,"wrong hardware BP")
    fid=int(one(r"^\s*nBridgeId\s*=\s*(0x[0-9a-fA-F]+)\s*$",text),16)
    dest=int(one(r"^\s*nDestLogicalPortId\s*=\s*(0x[0-9a-fA-F]+)\s*$",text),16)
    words={}
    for i,v in re.findall(r"(?m)^\s*nBridgePortMapIndex\[(\d+)\]\s*=\s*(0x[0-9a-fA-F]+)\s*$",text):
        require(int(i) not in words,"duplicate hardware map word")
        words[int(i)]=int(v,16)
    require(set(words)==set(range(16)) and all(0<=v<=65535 for v in words.values()),"incomplete hardware bridge map")
    return {"fid":fid,"dest":dest,"members":[16*i+j for i,v in words.items() for j in range(16) if v&(1<<j)]}
def snapshot(root):
    root=Path(root);meta=json.loads((root/"meta.json").read_text())
    require(re.fullmatch(r"[a-f0-9]{8}(?:-[a-f0-9]{4}){3}-[a-f0-9]{12}",meta["boot_id"]) is not None,"bad boot ID")
    require(meta["boot_id"]==meta["end_boot_id"],"boot changed during capture")
    require(meta["complete"] is True,"incomplete readback")
    dma={}
    for controller in CONTROLLERS:
        dma[controller]=parse_dma((root/controller).read_text())
    ports=parse_ports((root/"port").read_text())
    deq=parse_deq((root/"deq").read_text())
    qmap=parse_qmap((root/"qmap").read_text())
    hw={}
    for f in root.glob("bridge-*.txt"):
        require(re.fullmatch(r"bridge-\d+\.txt",f.name) is not None,"invalid bridge filename")
        bp=int(f.stem.split("-")[1]);require(bp not in hw,"duplicate bridge ID")
        hw[bp]=parse_hw_bridge(f.read_text(),bp)
    return {"meta":meta,"ports":ports,"deq":deq,"qmap":qmap,"dma":dma,
            "hw":hw,"bridge":(root/"bridge").read_text()}
def active_bps(s):
    return {x["bp"] for p in s["ports"].values() if p["allocated"]
            for x in p["subifs"] if x["name"]!="NULL/DSL"}
def active_names(s):
    return {x["name"] for p in s["ports"].values() if p["allocated"] for x in p["subifs"]}
def verify(before,admitted,after):
    b,a,z=before,admitted,after
    require(b["meta"]["boot_id"]==a["meta"]["boot_id"]==z["meta"]["boot_id"],"snapshots not from same boot")
    require([x["meta"]["phase"] for x in (b,a,z)]==["before","admitted","released"],"wrong snapshot ordering")
    for x in (b,a,z):
        require(x["meta"]["complete"] is True and
                x["meta"]["boot_id"]==x["meta"]["end_boot_id"] and
                0<=x["meta"]["start_uptime"]<=x["meta"]["end_uptime"],"incomplete snapshot metadata")
    require(b["meta"]["end_uptime"]<a["meta"]["start_uptime"] and
            a["meta"]["end_uptime"]<z["meta"]["start_uptime"],"stale or misordered captures")

    require(z["meta"]["shutdown_state"]==2 and z["meta"]["shutdown_failed_step"]==-1,"native software release not verified")
    owners=[i for i,p in a["ports"].items() if p["allocated"] and p["owner"]=="aott-vuni00"]
    require(len(owners)==1,"native VUNI owner missing/ambiguous")
    port=owners[0];require(port==z["meta"]["shutdown_port"] and port>0,"port receipt mismatch")
    require(port in b["ports"] and port in z["ports"] and
            not b["ports"][port]["allocated"] and not z["ports"][port]["allocated"],"native datapath ownership remains or preexisting")
    v=a["ports"][port];require(v["count"]==5 and {x["name"] for x in v["subifs"]}==ENDPOINTS,"unexpected endpoint inventory")
    require(not (ENDPOINTS&active_names(z)) and not any(n in z["bridge"] for n in ENDPOINTS),"secondary bridge/subinterface references remain")
    new_names=active_names(a)-active_names(b)
    require(not new_names&active_names(z),"new OMCI/GEM or endpoint ownership remains")
    def bridge_names(s):return set(re.findall(r"\bbr_dev=(\S+)",s["bridge"]))
    require(not (bridge_names(a)-bridge_names(b))&bridge_names(z),"secondary bridge device remains")

    # Require all newly owned deq resources to disappear. Shared resources
    # require a separately qualified ownership model; never guess.
    deq=set(v["deq"])
    require(bool(deq) and not deq&b["deq"].keys() and deq<=a["deq"].keys(),"shared or missing VUNI dequeue resource")
    require(not deq&z["deq"].keys(),"VUNI dequeue resource remains")
    added=[]
    for c in CONTROLLERS:
        for ch,val in a["dma"][c].items():
            if ch not in b["dma"][c]:added.append((c,ch))
            elif val!=b["dma"][c][ch]:raise Blocked("shared DMA configuration changed")
        require(z["dma"][c]==b["dma"][c],"DMA inventory differs from pre-admission baseline: "+c)
    require(bool(added),"no independently observed VUNI DMA allocation")
    require(all(a["dma"][c][ch][0]=="On" for c,ch in added),"allocated DMA channel not active")
    # The displayed CQM format always encodes EP in bits 7:4. Compare all
    # displayed keys for the claimed port, even if modes differ.
    def scope(s):return {k:v for k,v in s["qmap"].items() if (k[1]>>4)&15==port}
    require(scope(a)!=scope(b),"VUNI queue allocation was not observed")
    require(scope(z)==scope(b),"VUNI queue mapping did not return to baseline")
    prior=active_bps(b);new=active_bps(a)-prior
    v_bps={x["bp"] for x in v["subifs"]}
    require(bool(new) and v_bps<=new,"shared or missing VUNI bridge ownership")
    require(not new&active_bps(z),"new bridge port remains owned")
    # Direct GSW readback, not just Linux or DPM bridge inventory.
    require(new<=a["hw"].keys() and new<=z["hw"].keys(),"missing released hardware BP readback")
    require(active_bps(z)<=z["hw"].keys(),"missing surviving hardware BP readback")
    for bp in new:
        p=z["hw"][bp]
        require(p["fid"]==0 and p["dest"]!=port and not p["members"],"hardware bridge port still programmed")
    for bp in active_bps(z):
        require(not (new&set(z["hw"][bp]["members"])),"surviving hardware bridge references a released BP")
    return {"status":"SAME_BOOT_READBACK_PASS","port":port,
            "released_dequeue_count":len(deq),"released_dma_count":len(added),
            "released_bridge_count":len(new),"reboot_authorized":False,
            "limitation":"Readback is not a proven hardware reset or a future boot qualification."}
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("before");p.add_argument("admitted");p.add_argument("released")
    args=p.parse_args()
    try:print(json.dumps(verify(*map(snapshot,(args.before,args.admitted,args.released))),indent=2))
    except (Blocked,ValueError,KeyError,OSError,TypeError) as e:
        print("BLOCKED:",e,file=sys.stderr);return 2
    return 0
if __name__=="__main__":sys.exit(main())

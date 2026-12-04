#!/usr/bin/env python3
"""Independent readback gate regression with synthetic same-boot snapshots."""
import copy
import unittest
from verify_shutdown_readback import *
BOOT="11111111-2222-3333-4444-555555555555"
def states():
    start={"before":1,"admitted":3,"released":5}
    meta=lambda phase:{"boot_id":BOOT,"end_boot_id":BOOT,"phase":phase,"complete":True,
                       "start_uptime":start[phase],"end_uptime":start[phase]+0.5}
    before={"meta":meta("before"),"ports":{
        0:{"allocated":True,"owner":"kernel","subifs":[]},
        2:{"allocated":True,"owner":"mod_pon_eth","subifs":[{"name":"gem2177","bp":14}]},
        4:{"allocated":True,"owner":"module00","subifs":[{"name":"eth0_0","bp":3}]},
        6:{"allocated":False}},
        "deq":{0:[1,""],15:[5,""],26:[1,""]},
        "dma":{c:{"1.0.0":["On",8,"test"]} for c in CONTROLLERS},
        "qmap":{(0,0):1,(2,0x40):3},
        "hw":{3:{"fid":1,"dest":4,"members":[14]},14:{"fid":1,"dest":2,"members":[3]}},
        "bridge":"br_dev=sw256"}
    a=copy.deepcopy(before);a["meta"]=meta("admitted")
    a["ports"][6]={"allocated":True,"owner":"aott-vuni00","count":5,"deq":[24],
       "subifs":[{"name":n,"bp":i+8,"id":i*256} for i,n in enumerate(sorted(ENDPOINTS))]}
    a["ports"][2]["subifs"].append({"name":"gem6272","bp":17})
    a["deq"][24]=[5,"dma"]
    a["dma"]["dma2tx"]["3.0.1"]=["On",8,"port24"]
    a["qmap"][(2,0x460)]=1
    for i in active_bps(a)-active_bps(before):a["hw"][i]={"fid":3,"dest":6,"members":[]}
    a["bridge"]="br_dev=sw256\nbr_dev=sw257 VUNI0_0"
    z=copy.deepcopy(before);z["meta"]=dict(meta("released"),shutdown_state=2,
                                        shutdown_failed_step=-1,shutdown_port=6)
    for i in active_bps(a)-active_bps(before):z["hw"][i]={"fid":0,"dest":0,"members":[]}
    return before,a,z
class ReadbackTests(unittest.TestCase):
    def test_success(self):
        r=verify(*states())
        self.assertEqual(r["status"],"SAME_BOOT_READBACK_PASS")
        self.assertFalse(r["reboot_authorized"])
    def test_faults(self):
        faults=[
          lambda b,a,z:z["meta"].update(boot_id="wrong"),
          lambda b,a,z:z["meta"].update(shutdown_state=3),
          lambda b,a,z:z["meta"].update(shutdown_port=7),
          lambda b,a,z:z["ports"].update({6:a["ports"][6]}),
          lambda b,a,z:z["deq"].update({24:[1,"dma"]}),
          lambda b,a,z:z["dma"]["dma2tx"].update({"3.0.1":["On",8,"port24"]}),
          lambda b,a,z:z["qmap"].update({(2,0x460):1}),
          lambda b,a,z:z["hw"].pop(8),
          lambda b,a,z:z["hw"][8].update(fid=3),
          lambda b,a,z:z["hw"][8].update(dest=6),
          lambda b,a,z:z["hw"][8].update(members=[17]),
          lambda b,a,z:z["hw"][3].update(members=[14,8]),
          lambda b,a,z:z.update(bridge="VUNI0_0"),
          lambda b,a,z:b["deq"].update({24:[1,"preexisting"]}),
          lambda b,a,z:a["ports"][6].update(count=4),
          lambda b,a,z:z["ports"][2]["subifs"].append({"name":"gem6272","bp":3}),
          lambda b,a,z:z.update(bridge="br_dev=sw256\nbr_dev=sw257"),
          lambda b,a,z:z["meta"].update(start_uptime=2),
          lambda b,a,z:z["meta"].update(complete=False),
          lambda b,a,z:z["meta"].update(phase="admitted"),
          lambda b,a,z:z["meta"].update(shutdown_failed_step=13),
          lambda b,a,z:a["dma"]["dma2tx"].update({"1.0.0":["Off",8,"test"]}),
          lambda b,a,z:a["ports"].update({7:dict(a["ports"][6])}),
        ]
        for fault in faults:
            with self.subTest(fault=fault):
                b,a,z=states();fault(b,a,z)
                with self.assertRaises(Blocked):verify(b,a,z)
    def test_qmap_expansion(self):
        line="    0 0 0 1 0 0 0 1 1 0 0 0 x x  1 (0x0460)"
        self.assertEqual(len(parse_qmap("S11 S10 S9 S8 MPE2 MPE1 EP3 EP2 EP1 EP0 CLS3 CLS2 CLS1 CLS0 qid id mode=2\n"+line)),4)
        with self.assertRaises(Blocked):parse_qmap("invalid")
        with self.assertRaises(Blocked):parse_qmap("qid id mode=2\n"+line+"\n"+line.replace("  1 (","  2 ("))
    def test_bridge_words(self):
        t="nBridgePortId = 0x3\nnBridgeId = 0x1\nnDestLogicalPortId = 0x4\n"+"".join(f"nBridgePortMapIndex[{i}] = {hex(1024 if i==0 else 0)}\n" for i in range(16))
        self.assertEqual(parse_hw_bridge(t,3)["members"],[10])
        with self.assertRaises(Blocked):parse_hw_bridge(t,4)
        with self.assertRaises(Blocked):parse_hw_bridge(t.replace("nBridgePortMapIndex[15] = 0x0\n",""),3)
if __name__=="__main__":unittest.main()

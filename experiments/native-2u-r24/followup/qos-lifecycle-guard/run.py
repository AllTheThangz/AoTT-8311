#!/usr/bin/env python3
"""Reproduce the offline R26 policy, callback and readback tests."""
import os, pathlib, re, shutil, subprocess, tempfile
here=pathlib.Path(__file__).resolve().parent
base=here.parent.parent
def extract(src,name):
    m=re.search(r"^(?:static )?int "+name+r"\([^;]*?\)\s*\{",src,re.M)
    assert m,name
    end=m.end()
    depth=1
    while depth:
        depth+=(src[end]=="{")-(src[end]=="}")
        end+=1
    return src[m.start():end]+"\n"
with tempfile.TemporaryDirectory(prefix="native-qos-tests-") as tmp:
    w=pathlib.Path(tmp)
    for folder in ("driver","tests"):
        shutil.copytree(base/folder,w/folder)
    for patch in (here.parent/"stock-bridge-domain-correction.patch",here/"qos-lifecycle.patch"):
        subprocess.run(["patch","-p1","-i",str(patch)],cwd=w,check=True)
    subprocess.run(["python3",str(w/"tests/run.py")],check=True)
    for name in ("aott_qos_vuni_policy.h","test_qos_vuni_policy.c","test_qos_open.c"):
        shutil.copyfile(here/name,w/name)
    (w/"actual_qos_ready.inc").write_text(extract((here/"aott_qos_guard.c").read_text(),"aott_qos_vuni_ready"))
    (w/"actual_vuni_open.inc").write_text(extract((w/"driver/intel_pon_hgu_vuni.c").read_text(),"vuni_open"))
    for name in ("test_qos_vuni_policy.c","test_qos_open.c"):
        for compiler,runner in [(os.environ.get("CC","cc"),[]),(os.environ.get("MIPS_CC"),[os.environ.get("MIPS_RUNNER","qemu-mips-static")])]:
            if not compiler: continue
            binary=w/"test-exe"
            subprocess.run([compiler,* (["-static"] if runner else []),"-Wall","-Wextra","-Werror","-Wno-unused-parameter",str(w/name),"-o",str(binary)],check=True)
            subprocess.run([*runner,str(binary)],check=True)

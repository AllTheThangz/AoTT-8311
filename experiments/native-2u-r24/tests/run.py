#!/usr/bin/env python3
"""Build actual extracted driver callback mocks outside the source tree."""
import os
from pathlib import Path
import re, shutil, subprocess, tempfile

root = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory(prefix="native-vuni-tests-") as tmp:
    work = Path(tmp)
    shutil.copytree(root / "driver", work / "driver")
    shutil.copytree(root / "tests", work / "tests")
    subprocess.run(["python3", str(work / "tests/extract_callbacks.py")], check=True)
    source = (work / "driver/intel_pon_hgu_vuni.c").read_text()
    m = re.search(r"^static int aott_vuni_set_priv_flags\([^;]*?\)\s*\{", source, re.M)
    assert m
    end = m.end()
    depth = 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    (work / "tests/actual_qos.inc").write_text(source[m.start():end] + "\n")
    for file in ("test_lifecycle.c", "test_driver_callbacks.c", "test_qos.c"):
        binary = work / "test"
        subprocess.run([os.environ.get("CC", "cc"), "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                        "-I", str(work / "driver"), str(work / "tests" / file), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
        if os.environ.get("MIPS_CC"):
            subprocess.run([os.environ["MIPS_CC"], "-static", "-I", str(work / "driver"),
                            str(work / "tests" / file), "-o", str(binary)], check=True)
            subprocess.run([os.environ.get("MIPS_RUNNER", "qemu-mips-static"), str(binary)], check=True)

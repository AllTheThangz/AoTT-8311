#!/usr/bin/env python3
"""Regenerate callback fixtures directly from the candidate source."""
from pathlib import Path
import re
root=Path(__file__).resolve().parent.parent
s=(root/'driver/intel_pon_hgu_vuni.c').read_text()
parts=[]
for name in ('vuni_domain_set','vuni_init','aott_vuni_detach','aott_vuni_acquire','aott_vuni_release'):
    m=re.search(r'^static (?:int|void) '+name+r'\([^;]*?\)\s*\{',s,re.M)
    assert m,name
    i=m.end()
    level=1
    while level:
        if s[i]=='{': level+=1
        if s[i]=='}': level-=1
        i+=1
    parts.append(s[m.start():i])
(root/'tests/actual_callbacks.inc').write_text('\n\n'.join(parts)+'\n')

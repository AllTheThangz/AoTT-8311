#!/usr/bin/env python3
"""Offline, deterministic ELF import relink. Never loads or writes a device.
Use only the reviewed stock object and an independently compiled guard.
All code/data/relocation semantics except one imported symbol must agree.
"""
import argparse,hashlib,json,struct,subprocess,tempfile
from pathlib import Path
OLD='dp_queue_map_set'
NEW='aott_qos_queue_map_set'
STOCK_HASH='52abd081ce2f0577054511e95cb5a347b831e944b1112161179c04b7ceffcf4c'
def sha(b):return hashlib.sha256(b).hexdigest()
class ELF:
    def __init__(self,p):
        self.b=Path(p).read_bytes()
        assert self.b[:7]==b'\x7fELF\x01\x02\x01'
        assert struct.unpack_from('>HH',self.b,16)==(1,8)
        self.flags=struct.unpack_from('>I',self.b,36)[0]
        off=struct.unpack_from('>I',self.b,32)[0]
        sz,n,si=struct.unpack_from('>HHH',self.b,46)
        assert sz==40
        self.sh=[struct.unpack_from('>10I',self.b,off+i*sz) for i in range(n)]
        self.names=[self.string(self.data(si),h[0]) for h in self.sh]
        assert len(set(self.names))==len(self.names)
        self.by={n:i for i,n in enumerate(self.names)}
        self.symidx=self.by['.symtab'];h=self.sh[self.symidx]
        assert h[1]==2 and h[9]==16
        st=self.data(h[6])
        self.syms=[]
        for o in range(0,h[5],16):
            name,val,size,info,other,sec=struct.unpack_from('>IIIBBH',self.data(self.symidx),o)
            self.syms.append((self.string(st,name),val,size,info,other,self.names[sec] if sec<len(self.names) else sec))
    @staticmethod
    def string(b,o):return b[o:b.index(b'\0',o)].decode()
    def data(self,i):
        if isinstance(i,str):i=self.by[i]
        h=self.sh[i]
        return b'' if h[1]==8 else self.b[h[4]:h[4]+h[5]]
    def versions(self):
        b=self.data('__versions')
        assert len(b)%64==0
        return {self.string(b,i+4):b[i:i+4].hex() for i in range(0,len(b),64)}
    def undefined(self):
        return {n for n,v,z,info,o,sec in self.syms if sec=='' and info>>4 in (1,2) and n}
    def crc(self,name):
        v=[v for n,v,z,info,o,sec in self.syms if n=='__crc_'+name and sec==0xfff1]
        assert len(v)==1,name
        return f'{v[0]:08x}'
    def relocs(self):
        out={}
        for i,h in enumerate(self.sh):
            if h[1] not in (9,4):continue
            assert h[6]==self.symidx and h[1]==9 and h[9]==8
            rows=[]
            for o in range(0,h[5],8):
                addr,info=struct.unpack_from('>II',self.data(i),o)
                rows.append((addr,info&255,self.syms[info>>8]))
            out[self.names[i]]=rows
        return out
def normalize(sym):
    return ((NEW if sym[0]==OLD else sym[0]),)+sym[1:]
def audit(original,candidate,guard):
    a,b,g=ELF(original),ELF(candidate),ELF(guard)
    assert sha(a.b)==STOCK_HASH
    assert a.flags==b.flags==g.flags
    assert OLD in a.undefined() and NEW not in a.undefined()
    assert b.undefined()==(a.undefined()-{OLD})|{NEW}
    assert set(a.names)==set(b.names)
    av=a.versions();bv=b.versions()
    assert len(av)==73 and av[OLD]=='1118b6de'
    nv=g.crc(NEW)
    assert nv!=av[OLD] and NEW in g.data('__ksymtab_strings').decode()
    assert bv=={**{k:v for k,v in av.items() if k!=OLD},NEW:nv}
    assert len(bv)==len(av)
    exc={'','.symtab','.strtab','.shstrtab','__versions','.modinfo'}
    unchanged=[]
    for n in a.names:
        ha,hb=a.sh[a.by[n]],b.sh[b.by[n]]
        # Ignore file offsets and section indices, compare their meaning.
        assert (ha[1:4],ha[8:])==(hb[1:4],hb[8:]),n
        if ha[1] in (9,4) or n in exc:continue
        assert ha[5]==hb[5] and a.data(n)==b.data(n),n
        unchanged.append(n)
    ra,rb=a.relocs(),b.relocs()
    assert set(ra)==set(rb)
    redirected=0
    for name,rows in ra.items():
        expect=[(o,t,normalize(sym)) for o,t,sym in rows]
        assert sorted(expect,key=repr)==sorted(rb[name],key=repr),name
        redirected+=sum(sym[0]==OLD for _,_,sym in rows)
    assert redirected>0
    assert sorted(map(normalize,a.syms),key=repr)==sorted(b.syms,key=repr)
    oldmeta=a.data('.modinfo').split(b'\0')
    newmeta=b.data('.modinfo').split(b'\0')
    assert newmeta==[b'depends=aott_qos_guard' if v==b'depends=' else v for v in oldmeta]
    return {'original_sha256':sha(a.b),'relinked_sha256':sha(b.b),
            'guard_sha256':sha(g.b),'original_import_crc':av[OLD],
            'compiled_guard_export_crc':nv,'stock_version_records_preserved':72,
            'new_version_record':NEW,'redirected_relocations':redirected,
            'unchanged_code_data_sections':unchanged,'all_other_symbols_and_relocations_unchanged':True,
            'depends':'aott_qos_guard','hardware_tested':False,'deployable':False}
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('original',type=Path);p.add_argument('guard',type=Path)
    p.add_argument('output',type=Path);p.add_argument('--objcopy',required=True)
    args=p.parse_args()
    a=ELF(args.original);g=ELF(args.guard)
    assert sha(a.b)==STOCK_HASH
    assert a.versions()[OLD]=='1118b6de' and not args.output.exists()
    assert OLD in a.undefined()
    with tempfile.TemporaryDirectory() as td:
        t=Path(td);data=bytearray(a.data('__versions'));n=0
        for i in range(0,len(data),64):
            if a.string(data,i+4)==OLD:
                data[i:i+64]=bytes.fromhex(g.crc(NEW))+NEW.encode().ljust(60,b'\0');n+=1
        assert n==1
        (t/'versions').write_bytes(data)
        meta=a.data('.modinfo');assert meta.count(b'depends=\0')==1
        (t/'modinfo').write_bytes(meta.replace(b'depends=\0',b'depends=aott_qos_guard\0'))
        out=t/'qos_tc.ko'
        subprocess.run([args.objcopy,'--redefine-sym',OLD+'='+NEW,'--update-section','__versions='+str(t/'versions'),'--update-section','.modinfo='+str(t/'modinfo'),str(args.original),str(out)],check=True)
        report=audit(args.original,out,args.guard)
        with args.output.open('xb') as f:f.write(out.read_bytes())
    args.output.with_suffix('.audit.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))
if __name__=='__main__':main()

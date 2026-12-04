/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "aott_vuni_qmap_txn.h"
struct fixture {
    struct aott_qmap_plan p;
    int table[16384],original[16384];
    int calls,snapshots,fail_set,fail_snapshot,fail_restore,guard_lost,guard_calls;
};
static unsigned int index_of(const struct aott_qmap_key *k)
{
    return ((k->subif>>8)<<10)|(k->mpe2<<9)|(k->port<<4)|k->tc;
}
static int guard(void *v,const struct aott_qmap_plan *p)
{
    struct fixture *f=v;
    f->guard_calls++;
    return p==&f->p && (!f->guard_lost || f->guard_calls<f->guard_lost);
}
static int snapshot(void *v,const struct aott_qmap_plan *p,
                    const struct aott_qmap_key *k,int *q)
{
    struct fixture *f=v;unsigned int i;(void)p;
    if(++f->snapshots==f->fail_snapshot) return -1;
    for(i=0;i<32;i++)q[i]=f->table[index_of(k+i)];
    return 0;
}
static int set(void *v,const struct aott_qmap_key *k,unsigned int q)
{
    struct fixture *f=v;unsigned int i=index_of(k);
    assert(k->port==f->p.port && k->subif==f->p.subif && k->tc<8 && k->mpe2<2);
    f->calls++;
    if(f->fail_restore && f->calls>f->fail_set) return -1;
    f->table[i]=q;
    return f->calls==f->fail_set?-1:0;
}
static const struct aott_qmap_ops ops={guard,snapshot,set};
static void setup(struct fixture *f)
{
    unsigned int i;struct aott_qmap_key k={6,0x100,0,0};
    static const unsigned int old[8]={29,28,27,26,25,24,23,14};
    memset(f,0,sizeof(*f));f->p.port=6;f->p.subif=0x100;f->p.cpu_queue=1;
    memcpy(f->p.old_queue,old,sizeof(old));
    for(i=0;i<16384;i++)f->table[i]=(i*7)%255;
    for(k.mpe2=0;k.mpe2<2;k.mpe2++)for(k.tc=0;k.tc<16;k.tc++)
        f->table[index_of(&k)]=k.tc<8?old[k.tc]:1;
    memcpy(f->original,f->table,sizeof(f->table));
}
static void unchanged(struct fixture *f)
{
    assert(!memcmp(f->table,f->original,sizeof(f->table)));
}
int main(void)
{
    static struct fixture f;unsigned int i,j;int tests=0;
    setup(&f);assert(aott_qmap_correct(&f,&f.p,&ops)==0);assert(f.calls==16);
    for(i=0;i<16384;i++) {
        int target=(i>=1120&&i<1128)||(i>=1632&&i<1640);
        assert(f.table[i]==(target?1:f.original[i]));
    }tests++;
    for(j=1;j<=16;j++){
        setup(&f);f.fail_set=j;
        assert(aott_qmap_correct(&f,&f.p,&ops)==AOTT_QMAP_RESTORED);
        unchanged(&f);tests++;
        setup(&f);f.fail_set=j;f.fail_restore=1;
        assert(aott_qmap_correct(&f,&f.p,&ops)==AOTT_QMAP_QUARANTINE);tests++;
    }
    for(j=1;j<=2;j++){
        setup(&f);f.fail_snapshot=j;
        assert(aott_qmap_correct(&f,&f.p,&ops)==(j==1?AOTT_QMAP_REJECTED:AOTT_QMAP_RESTORED));
        unchanged(&f);tests++;
    }
    for(j=0;j<32;j++){
        struct aott_qmap_key k={6,0x100,(j/8)%2,(j%8)+(j>=16?8:0)};
        setup(&f);f.table[index_of(&k)]=255;
        memcpy(f.original,f.table,sizeof(f.table));
        assert(aott_qmap_correct(&f,&f.p,&ops)==AOTT_QMAP_REJECTED);
        assert(!f.calls);unchanged(&f);tests++;
    }
    setup(&f);f.guard_lost=4;
    assert(aott_qmap_correct(&f,&f.p,&ops)==AOTT_QMAP_QUARANTINE);
    assert(f.calls==1);tests++;
    setup(&f);f.p.subif=0x101;
    assert(aott_qmap_correct(&f,&f.p,&ops)==AOTT_QMAP_REJECTED);unchanged(&f);tests++;
    setup(&f);f.p.old_queue[3]=f.p.cpu_queue;
    assert(aott_qmap_correct(&f,&f.p,&ops)==AOTT_QMAP_REJECTED);unchanged(&f);tests++;
    printf("PASS: %d transaction scenarios, including all 16 partial-write failures and all 32 owner mismatches\n",tests);
    return 0;
}

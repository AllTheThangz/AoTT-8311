/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Transaction core for the verified PRX126 mode-2 VUNI lookup correction.
 * Caller must own the assigned port/group, serialize the QoS writer and
 * keep the secondary endpoints isolated throughout this transaction.
 * Neither this header nor the API adapter enables traffic.
 */
#ifndef AOTT_VUNI_QMAP_TXN_H
#define AOTT_VUNI_QMAP_TXN_H
#define AOTT_QMAP_KEYS 32
#define AOTT_QMAP_CHANGED 16
enum aott_qmap_result {
    AOTT_QMAP_OK=0, AOTT_QMAP_REJECTED=-1,
    AOTT_QMAP_RESTORED=-2, AOTT_QMAP_QUARANTINE=-3
};
struct aott_qmap_key { unsigned int port, subif, mpe2, tc; };
struct aott_qmap_plan {
    unsigned int port, subif, cpu_queue;
    unsigned int old_queue[8]; /* independently verified DMA queue owners */
};
struct aott_qmap_ops {
    /* Verify isolation, actual mode, assigned port, and queue ownership.
     * Must hold true for the lifetime of all native API calls. */
    int (*guard)(void *ctx, const struct aott_qmap_plan *plan);
    int (*snapshot)(void *ctx, const struct aott_qmap_plan *plan,
                    const struct aott_qmap_key *keys, int *owners);
    int (*set)(void *ctx, const struct aott_qmap_key *key, unsigned int queue);
};
static inline int aott_qmap_valid(const struct aott_qmap_plan *p)
{
    unsigned int i,j;
    if (!p || !p->port || p->port>15 || !p->subif ||
        (p->subif & ~0xf00U) || !p->cpu_queue || p->cpu_queue>255)
        return 0;
    for(i=0;i<8;i++) {
        if (!p->old_queue[i] || p->old_queue[i]>255 ||
            p->old_queue[i]==p->cpu_queue) return 0;
        for(j=0;j<i;j++) if(p->old_queue[i]==p->old_queue[j]) return 0;
    }
    return 1;
}
static inline int aott_qmap_correct(void *ctx, const struct aott_qmap_plan *p,
                                    const struct aott_qmap_ops *ops)
{
    struct aott_qmap_key keys[AOTT_QMAP_KEYS];
    int before[AOTT_QMAP_KEYS],after[AOTT_QMAP_KEYS];
    unsigned int i,attempted=0;
    int restored=1;
    if(!aott_qmap_valid(p) || !ops || !ops->guard ||
       !ops->snapshot || !ops->set || !ops->guard(ctx,p))
        return AOTT_QMAP_REJECTED;
    /* Entries 0-15: low classes; 16-31: untouched high classes. */
    for(i=0;i<AOTT_QMAP_KEYS;i++) {
        keys[i].port=p->port; keys[i].subif=p->subif;
        keys[i].mpe2=(i/8)%2;
        keys[i].tc=(i%8)+(i>=16?8:0);
    }
    if(ops->snapshot(ctx,p,keys,before)) return AOTT_QMAP_REJECTED;
    for(i=0;i<AOTT_QMAP_KEYS;i++)
        if(before[i]!=(int)(i<16?p->old_queue[i%8]:p->cpu_queue))
            return AOTT_QMAP_REJECTED;
    if(!ops->guard(ctx,p)) return AOTT_QMAP_REJECTED;
    for(i=0;i<16;i++) {
        /* Include a failed write: vendor failure need not be atomic. */
        if(!ops->guard(ctx,p)) goto rollback;
        attempted=i+1;
        if(ops->set(ctx,&keys[i],p->cpu_queue)) goto rollback;
    }
    if(!ops->guard(ctx,p) || ops->snapshot(ctx,p,keys,after))
        goto rollback;
    for(i=0;i<AOTT_QMAP_KEYS;i++)
        if(after[i]!=(int)p->cpu_queue) goto rollback;
    return AOTT_QMAP_OK;
rollback:
    if(!attempted) return AOTT_QMAP_REJECTED;
    while(attempted) {
        if(!ops->guard(ctx,p)) return AOTT_QMAP_QUARANTINE;
        i=--attempted;
        if(ops->set(ctx,&keys[i],(unsigned int)before[i])) restored=0;
    }
    if(!ops->guard(ctx,p) || ops->snapshot(ctx,p,keys,after))
        return AOTT_QMAP_QUARANTINE;
    for(i=0;i<AOTT_QMAP_KEYS;i++) if(after[i]!=before[i]) restored=0;
    return restored?AOTT_QMAP_RESTORED:AOTT_QMAP_QUARANTINE;
}
#endif

/* SPDX-License-Identifier: GPL-2.0-only */
/* Offline integration candidate, NOT a loadable module or live command.
 * The caller must supply a kernel buffer and a fail-closed ownership guard.
 * The matching ABI alone does not establish writer serialization.
 */
#include <linux/types.h>
#include <linux/string.h>
#include <net/datapath_api.h>
#include <net/datapath_api_qos.h>
#include "aott_vuni_qmap_txn.h"

struct aott_native_qmap {
    void *owner_ctx;
    int (*guard)(void *, const struct aott_qmap_plan *);
    struct dp_queue_map_entry *buffer;
    unsigned int capacity;
};
static int native_guard(void *ctx,const struct aott_qmap_plan *p)
{
    struct aott_native_qmap *a=ctx;
    return a && a->guard && a->buffer && a->capacity>0 &&
        a->capacity<=16384 && a->guard(a->owner_ctx,p);
}
static int native_snapshot(void *ctx,const struct aott_qmap_plan *p,
                          const struct aott_qmap_key *keys,int *owners)
{
    struct aott_native_qmap *a=ctx;
    struct dp_queue_map_get get;
    unsigned int q,i;
    int j;
    for(i=0;i<AOTT_QMAP_KEYS;i++) owners[i]=-1;
    /* Only reviewed queues. Unknown/missing owners fail closed. */
    for(q=0;q<9;q++) {
        memset(&get,0,sizeof(get));
        get.q_id=q==8?p->cpu_queue:p->old_queue[q];
        if(dp_queue_map_get(&get,0)!=DP_SUCCESS ||
           get.num_entry<0 || get.num_entry>(int)a->capacity) return -1;
        if(!get.num_entry) continue;
        memset(a->buffer,0xff,a->capacity*sizeof(*a->buffer));
        get.qmap_size=a->capacity;
        get.qmap_entry=a->buffer;
        if(dp_queue_map_get(&get,0)!=DP_SUCCESS ||
           get.num_entry<0 || get.num_entry>(int)a->capacity) return -1;
        for(j=0;j<get.num_entry;j++) {
            const struct dp_q_map *m=&a->buffer[j].qmap;
            for(i=0;i<AOTT_QMAP_KEYS;i++) {
                if(m->dp_port!=keys[i].port || m->subif!=keys[i].subif ||
                   m->mpe1 || m->mpe2!=keys[i].mpe2 ||
                   m->class!=keys[i].tc) continue;
                if(owners[i]!=-1) return -1;
                owners[i]=get.q_id;
            }
        }
    }
    for(i=0;i<AOTT_QMAP_KEYS;i++) if(owners[i]<0) return -1;
    return 0;
}
static int native_set(void *ctx,const struct aott_qmap_key *key,unsigned int q)
{
    struct dp_queue_map_set set={0};
    (void)ctx;
    set.q_id=q;
    set.map.dp_port=key->port;
    set.map.subif=key->subif;
    set.map.mpe2=key->mpe2;
    set.map.class=key->tc;
    /* Zero masks: no wildcards. Mode 2 uses MPE, EP, subif[11:8], TC. */
    return dp_queue_map_set(&set,0)==DP_SUCCESS?0:-1;
}
int aott_vuni_qmap_native_correct(struct aott_native_qmap *a,
                                 const struct aott_qmap_plan *plan)
{
    static const struct aott_qmap_ops ops={
        .guard=native_guard,.snapshot=native_snapshot,.set=native_set
    };
    return aott_qmap_correct(a,plan,&ops);
}

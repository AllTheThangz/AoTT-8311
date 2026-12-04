/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Shared lifecycle engine, used verbatim by the kernel driver and host tests.
 * A positive acquire result means an ambiguous vendor failure. It must
 * not be interpreted as ownership of a cleanly reversible resource.
 */
#ifndef AOTT_VUNI_TXN_H
#define AOTT_VUNI_TXN_H
#define AOTT_VUNI_ENDPOINTS 5
#define AOTT_VUNI_PORT_STEP 5
#define AOTT_VUNI_DEVICE_STEP 6
#define AOTT_VUNI_ATTACH_BASE 7
#define AOTT_VUNI_POLICY_BASE 12
#define AOTT_VUNI_STEP_COUNT 16
#define AOTT_VUNI_UNCERTAIN 1
enum aott_vuni_txn_state {
    AOTT_VUNI_IDLE=0, AOTT_VUNI_STARTING, AOTT_VUNI_READY,
    AOTT_VUNI_ROLLED_BACK, AOTT_VUNI_QUARANTINED
};
struct aott_vuni_txn {
    unsigned int acquired;
    enum aott_vuni_txn_state state;
    int failed_step;
    int rollback_failed_step;
    int failure;
};
struct aott_vuni_txn_ops {
    int (*acquire)(void *ctx, unsigned int step);
    int (*release)(void *ctx, unsigned int step);
};
static inline int aott_vuni_txn_start(struct aott_vuni_txn *t,
                                     const struct aott_vuni_txn_ops *ops,
                                     void *ctx)
{
    unsigned int i;
    int rc, j;
    if (t->state != AOTT_VUNI_IDLE)
        return -1;
    t->failed_step = -1;
    t->rollback_failed_step = -1;
    t->failure = 0;
    t->acquired = 0;
    t->state = AOTT_VUNI_STARTING;
    for (i=0; i<AOTT_VUNI_STEP_COUNT; i++) {
        rc=ops->acquire(ctx,i);
        if (!rc) {
            t->acquired |= 1U << i;
            continue;
        }
        t->failed_step=(int)i;
        t->failure=rc;
        if (rc>0) {
            t->state=AOTT_VUNI_QUARANTINED;
            return AOTT_VUNI_UNCERTAIN;
        }
        for (j=(int)i-1;j>=0;j--) {
            if (!(t->acquired & (1U << j)))
                continue;
            if (ops->release(ctx,(unsigned int)j)) {
                t->rollback_failed_step=j;
                t->state=AOTT_VUNI_QUARANTINED;
                return AOTT_VUNI_UNCERTAIN;
            }
            t->acquired &= ~(1U << j);
        }
        t->state=AOTT_VUNI_ROLLED_BACK;
        return rc;
    }
    t->state=AOTT_VUNI_READY;
    return 0;
}
#endif

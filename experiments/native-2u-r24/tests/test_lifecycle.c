/* Tests exercise the same lifecycle implementation as the kernel source. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "aott_vuni_txn.h"

#define COUNT AOTT_VUNI_STEP_COUNT
struct fixture {
    unsigned live;
    int fail, release_fail, ambiguous, acq_count, rel_count;
    int acq[COUNT], rel[COUNT];
};
static int acquire(void *ctx,unsigned step) {
    struct fixture *f=ctx;
    assert(step<COUNT && f->acq_count<COUNT);
    f->acq[f->acq_count++]=step;
    assert(f->live == (1U<<step)-1U);
    if ((int)step==f->fail) return f->ambiguous?1:-5;
    f->live |= 1U<<step;
    return 0;
}
static int release(void *ctx,unsigned step) {
    struct fixture *f=ctx;
    assert(step<COUNT && f->rel_count<COUNT);
    f->rel[f->rel_count++]=step;
    assert(f->live == (1U<<(step+1))-1U);
    if ((int)step==f->release_fail) return -5;
    f->live &= ~(1U<<step);
    return 0;
}
static const struct aott_vuni_txn_ops ops={acquire,release};
int main(void) {
    int n=0, i,j,k,rc;
    struct fixture f;
    struct aott_vuni_txn t;
    for(i=-1;i<COUNT;i++) {
        memset(&f,0,sizeof(f)); memset(&t,0,sizeof(t));
        f.fail=i; f.release_fail=-1;
        rc=aott_vuni_txn_start(&t,&ops,&f);
        if(i<0) {
            assert(!rc && t.state==AOTT_VUNI_READY);
            assert(t.acquired==(1U<<COUNT)-1U && !f.rel_count);
            assert(aott_vuni_txn_start(&t,&ops,&f)==-1);
        } else {
            assert(rc==-5 && t.state==AOTT_VUNI_ROLLED_BACK);
            assert(t.failed_step==i && t.acquired==0 && f.live==0);
            assert(f.acq_count==i+1 && f.rel_count==i);
            for(k=0;k<i;k++) assert(f.rel[k]==i-1-k);
        }
        n++;
    }
    for(i=0;i<COUNT;i++) {
        memset(&f,0,sizeof(f)); memset(&t,0,sizeof(t));
        f.fail=i; f.release_fail=-1; f.ambiguous=1;
        assert(aott_vuni_txn_start(&t,&ops,&f)==1);
        assert(t.state==AOTT_VUNI_QUARANTINED && t.failed_step==i);
        assert(!f.rel_count && t.acquired==((1U<<i)-1U));
        assert(t.acquired==f.live);
        assert(aott_vuni_txn_start(&t,&ops,&f)==-1);
        n++;
    }
    for(i=1;i<COUNT;i++) for(j=0;j<i;j++) {
        memset(&f,0,sizeof(f)); memset(&t,0,sizeof(t));
        f.fail=i; f.release_fail=j;
        assert(aott_vuni_txn_start(&t,&ops,&f)==1);
        assert(t.state==AOTT_VUNI_QUARANTINED);
        assert(t.failed_step==i && t.rollback_failed_step==j);
        assert(t.acquired==((1U<<(j+1))-1U) && t.acquired==f.live);
        assert(f.rel_count==i-j);
        for(k=0;k<f.rel_count;k++) assert(f.rel[k]==i-1-k);
        n++;
    }
    printf("PASS: %d lifecycle scenarios, %d steps; no release below failed rollback step\n",n,COUNT);
    return 0;
}

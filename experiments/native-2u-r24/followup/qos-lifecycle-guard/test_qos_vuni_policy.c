/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdio.h>
#include "aott_qos_vuni_policy.h"
int main(void)
{
    unsigned long tests=0;
    int p,inst,req,wild,valid,flag;
    for(p=-1;p<=15;p++) for(inst=0;inst<2;inst++)
    for(req=0;req<=17;req++) for(wild=0;wild<2;wild++)
    for(valid=0;valid<2;valid++) for(flag=0;flag<2;flag++){
        enum aott_qos_action a=aott_qos_vuni_policy(p,inst,req,wild,valid,flag);
        enum aott_qos_action expected;
        if(!valid)expected=AOTT_QOS_REJECT;
        else if(p<=0||inst)expected=AOTT_QOS_FORWARD;
        else if(wild||req>15)expected=AOTT_QOS_REJECT;
        else if(req!=p)expected=AOTT_QOS_FORWARD;
        else expected=flag?AOTT_QOS_REJECT:AOTT_QOS_KEEP_VUNI_MAP;
        assert(a==expected);
        tests++;
    }
    assert(aott_qos_vuni_policy(6,0,4,0,1,0)==AOTT_QOS_FORWARD);
    assert(aott_qos_vuni_policy(6,0,2,0,1,0)==AOTT_QOS_FORWARD);
    assert(aott_qos_vuni_policy(6,0,6,0,1,0)==AOTT_QOS_KEEP_VUNI_MAP);
    assert(aott_qos_vuni_policy(6,0,6,1,1,0)==AOTT_QOS_REJECT);
    /* Each omission, duplicate and foreign entry must be detected. */
    for(int missing=-1;missing<32;missing++){
        unsigned int seen=0;
        for(int i=0;i<32;i++){
            if(i==missing)continue;
            assert(!aott_qos_vuni_seen(6,256,6,256,0,i/16,i%16,&seen));
        }
        assert((seen==~0U)==(missing==-1));tests++;
    }
    for(int duplicate=0;duplicate<32;duplicate++){
        unsigned int seen=0;
        assert(!aott_qos_vuni_seen(6,256,6,256,0,duplicate/16,duplicate%16,&seen));
        assert(aott_qos_vuni_seen(6,256,6,256,0,duplicate/16,duplicate%16,&seen)<0);
        tests++;
    }
    {
        unsigned int seen=0;
        assert(!aott_qos_vuni_seen(6,256,4,256,0,0,0,&seen)&&!seen);
        assert(!aott_qos_vuni_seen(6,256,6,512,0,0,0,&seen)&&!seen);
        assert(!aott_qos_vuni_seen(6,256,6,256,1,1,0,&seen)&&!seen);
        assert(aott_qos_vuni_seen(6,256,6,256,0,2,0,&seen)<0&&!seen);
        tests+=4;
    }
    printf("PASS: %lu policy combinations; primary, PON, native VUNI, invalid and wildcard guards\n",tests);
    return 0;
}

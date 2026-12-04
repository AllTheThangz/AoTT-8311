/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "aott_vuni_shutdown.h"
struct fixture {int fail,step;unsigned int down,detached;int gate,drain,device,port,verify;};
static int hit(struct fixture *f,int step){assert(f->step++==step);return f->fail==step;}
static int pre(void *v){struct fixture *f=v;return f->fail==-2?-1:0;}
static int gate(void *v){struct fixture *f=v;f->gate=1;return hit(f,0);}
static int quiesce(void *v,unsigned int i){struct fixture*f=v;assert(f->gate&&i<5);if(hit(f,1+i))return -1;f->down|=1U<<i;return 0;}
static int drain(void*v){struct fixture*f=v;assert(f->down==31);f->drain=1;return hit(f,6);}
static int detach(void*v,unsigned int i,unsigned int remain){struct fixture*f=v;assert(f->drain&&remain==i&&i<5);if(hit(f,7+4-i))return -1;f->detached|=1U<<i;return 0;}
static int device(void*v){struct fixture*f=v;assert(f->detached==31);if(hit(f,12))return -1;f->device=1;return 0;}
static int port(void*v){struct fixture*f=v;assert(f->device);if(hit(f,13))return -1;f->port=1;return 0;}
static int verify(void*v){struct fixture*f=v;assert(f->port);if(hit(f,14))return -1;f->verify=1;return 0;}
static const struct aott_shutdown_ops ops={pre,gate,quiesce,drain,detach,device,port,verify};
int main(void){
 unsigned int n=0;
 for(int fail=-2;fail<15;fail++){
  struct aott_shutdown_txn t={0};struct fixture f={.fail=fail};
  int ret=aott_shutdown_execute(&t,&ops,&f);
  if(fail==-2){assert(ret==-1&&t.state==0&&f.step==0&&!f.gate);}
  else if(fail==-1){assert(!ret&&t.state==2&&f.step==15&&f.verify&&t.detached==31);}
  else{
   assert(ret==-2&&t.state==3&&t.failed_step==fail&&f.step==fail+1);
   if(fail<12)assert(!f.device&&!f.port);
   if(fail<13)assert(!f.port);
   assert(!f.verify);
  }
  if(fail!=-2){int step=f.step;assert(aott_shutdown_execute(&t,&ops,&f)==-1&&f.step==step);}
  n++;
 }
 /* Missing dependency can be corrected before any changes; no partial retry. */
 {struct aott_shutdown_txn t={0};struct fixture f={.fail=-2};
  assert(aott_shutdown_execute(&t,&ops,&f)==-1);
  f.fail=-1;assert(!aott_shutdown_execute(&t,&ops,&f));n++;}
 printf("PASS: %u shutdown transaction cases; dependency failure, every partial fault and no retry\n",n);
 return 0;
}

/* SPDX-License-Identifier: GPL-2.0-only */
/* Reboot-only shutdown transaction. Never free callback memory, unload, or
 * retry a partially released resource. No implicit reboot permission.
 * Call with external writer exclusion and the driver's RTNL lock held.
 */
#ifndef AOTT_VUNI_SHUTDOWN_H
#define AOTT_VUNI_SHUTDOWN_H
#define AOTT_SHUTDOWN_ENDPOINTS 5
enum aott_shutdown_state {
 AOTT_SHUTDOWN_IDLE=0, AOTT_SHUTDOWN_RUNNING=1,
 AOTT_SHUTDOWN_SOFTWARE_RELEASED=2, AOTT_SHUTDOWN_QUARANTINED=3
};
struct aott_shutdown_txn {int state, failed_step; unsigned int detached;};
struct aott_shutdown_ops {
 int (*preflight)(void *ctx);
 int (*gate)(void *ctx);
 int (*quiesce)(void *ctx,unsigned int endpoint);
 int (*drain)(void *ctx);
 int (*detach)(void *ctx,unsigned int endpoint,unsigned int remaining);
 int (*device)(void *ctx);
 int (*port)(void *ctx);
 int (*verify)(void *ctx);
};
static inline int aott_shutdown_execute(struct aott_shutdown_txn *t,
 const struct aott_shutdown_ops *o,void *ctx)
{
 unsigned int i;
 int ret;
 if(t->state!=AOTT_SHUTDOWN_IDLE)return -1;
 /* No writes on a failed prerequisite. */
 ret=o->preflight(ctx);
 if(ret)return ret;
 t->state=AOTT_SHUTDOWN_RUNNING;
 t->failed_step=0;
 if(o->gate(ctx))goto uncertain;
 for(i=0;i<AOTT_SHUTDOWN_ENDPOINTS;i++){
  t->failed_step=1+i;
  if(o->quiesce(ctx,i))goto uncertain;
 }
 t->failed_step=6;
 if(o->drain(ctx))goto uncertain;
 /* Reverse registration order. Do not release a parent after a child error. */
 for(i=AOTT_SHUTDOWN_ENDPOINTS;i>0;i--){
  t->failed_step=7+(AOTT_SHUTDOWN_ENDPOINTS-i);
  if(o->detach(ctx,i-1,i-1))goto uncertain;
  t->detached|=1U<<(i-1);
 }
 t->failed_step=12;
 if(o->device(ctx))goto uncertain;
 t->failed_step=13;
 if(o->port(ctx))goto uncertain;
 t->failed_step=14;
 if(o->verify(ctx))goto uncertain;
 t->state=AOTT_SHUTDOWN_SOFTWARE_RELEASED;
 t->failed_step=-1;
 return 0;
uncertain:
 t->state=AOTT_SHUTDOWN_QUARANTINED;
 return -2;
}
#endif

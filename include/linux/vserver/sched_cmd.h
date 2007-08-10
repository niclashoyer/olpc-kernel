#ifndef _VX_SCHED_CMD_H
#define _VX_SCHED_CMD_H


/*  sched vserver commands */

#define VCMD_set_sched		VC_CMD(SCHED, 1, 5)
#define VCMD_get_sched		VC_CMD(SCHED, 2, 5)

struct	vcmd_sched_v5 {
	uint32_t mask;
	int32_t cpu_id;
	int32_t bucket_id;
	int32_t fill_rate[2];
	int32_t interval[2];
	int32_t tokens;
	int32_t tokens_min;
	int32_t tokens_max;
	int32_t prio_bias;
};

#define VXSM_FILL_RATE		0x0001
#define VXSM_INTERVAL		0x0002
#define VXSM_FILL_RATE2		0x0004
#define VXSM_INTERVAL2		0x0008
#define VXSM_TOKENS		0x0010
#define VXSM_TOKENS_MIN		0x0020
#define VXSM_TOKENS_MAX		0x0040
#define VXSM_PRIO_BIAS		0x0100

#define VXSM_IDLE_TIME		0x0200
#define VXSM_FORCE		0x0400

#define	VXSM_SET_MASK		0x01FF

#define VXSM_CPU_ID		0x1000
#define VXSM_BUCKET_ID		0x2000

#define VXSM_MSEC		0x4000

#ifdef	__KERNEL__

#include <linux/compiler.h>

extern int vc_set_sched(struct vx_info *, void __user *);
extern int vc_get_sched(struct vx_info *, void __user *);

#endif	/* __KERNEL__ */

#define VCMD_sched_info		VC_CMD(SCHED, 3, 0)

struct	vcmd_sched_info {
	int32_t cpu_id;
	int32_t bucket_id;
	uint64_t user_msec;
	uint64_t sys_msec;
	uint64_t hold_msec;
	uint32_t token_usec;
	int32_t vavavoom;
};

#ifdef	__KERNEL__

extern int vc_sched_info(struct vx_info *, void __user *);

#endif	/* __KERNEL__ */
#endif	/* _VX_SCHED_CMD_H */

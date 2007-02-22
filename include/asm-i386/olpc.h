/* OLPC machine specific definitions */

#ifndef ASM_OLPC_H_
#define ASM_OLPC_H_

#include <asm/geode.h>

struct olpc_platform_t {
	int flags;
	int boardrev;
	int ecver;
};

extern struct olpc_platform_t olpc_platform_info;

#define OLPC_F_PRESENT 0x01
#define OLPC_F_DCON    0x02
#define OLPC_F_VSA     0x04

#define OLPC_REV_UNKNOWN     0x00
#define OLPC_REV_A           0x01
#define OLPC_REV_B1          0x02
#define OLPC_REV_B2          0x03

static inline int
machine_is_olpc(void)
{
	return (olpc_platform_info.flags & OLPC_F_PRESENT) ? 1 : 0;
}

static inline int
olpc_has_dcon(void)
{
	return (olpc_platform_info.flags & OLPC_F_DCON) ? 1 : 0;
}

static inline int
olpc_has_vsa(void)
{
	return (olpc_platform_info.flags & OLPC_F_VSA) ? 1 : 0;
}

static inline int
olpc_get_rev(void)
{
	return olpc_platform_info.boardrev;
}

/* EC functions */

int lock_ec(void);
void unlock_ec(void);

unsigned char read_ec_byte(unsigned short adr);
void write_ec_byte(unsigned char datum, unsigned short adr);

unsigned short read_ec_word(unsigned short adr);
int write_ec_command(unsigned char command);

/* GPIO assignments */

#define OLPC_GPIO_MIC_AC      1
#define OLPC_GPIO_THRM_ALRM  10
#define OLPC_GPIO_WORKAUX    24
#define OLPC_GPIO_LID        26
#define OLPC_GPIO_ECSCI      27

#endif


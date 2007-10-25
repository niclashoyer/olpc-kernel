/* OLPC machine specific definitions */

#ifndef ASM_OLPC_H_
#define ASM_OLPC_H_

#include <asm/geode.h>

struct olpc_platform_t {
	int flags;
	u32 boardrev;
	int ecver;
};

#define OLPC_F_PRESENT 0x01
#define OLPC_F_DCON    0x02
#define OLPC_F_VSA     0x04

/*
 * OLPC board IDs contain the major build number within the mask 0x0ff0,
 * and the minor build number withing 0x000f.  Pre-builds have a minor
 * number less than 8, and normal builds start at 8.  For example, 0x0B10
 * is a PreB1, and 0x0C18 is a C1.
 */

static inline u32 olpc_board(u8 id)
{
	return (id << 4) | 0x8;
}

static inline u32 olpc_board_pre(u8 id)
{
	return id << 4;
}

enum
{
	OLPC_REV_A = 0x0a8,

	OLPC_REV_PRE_B1 = 0xb10,
	OLPC_REV_B1 = 0xb18,
	OLPC_REV_PRE_B2 = 0xb20,
	OLPC_REV_B2 = 0xb28,
	OLPC_REV_PRE_B3 = 0xb30,
	OLPC_REV_B3 = 0xb38,
	OLPC_REV_B4 = 0xb48,
	OLPC_REV_C1 = 0xc18,
	OLPC_REV_C2 = 0xc28,
};

#ifndef CONFIG_OLPC

static inline int machine_is_olpc(void) { return 0; }
static inline int olpc_has_dcon(void) { return 0; }
static inline int olpc_has_vsa(void) { return 0; }
static inline int olpc_get_rev(void) { return OLPC_REV_UNKNOWN; }

#else

extern struct olpc_platform_t olpc_platform_info;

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

static inline int
olpc_rev_after(u32 rev)
{
	return olpc_platform_info.boardrev > rev;
}

static inline int
olpc_rev_before(u32 rev)
{
	return olpc_platform_info.boardrev < rev;
}

#endif

/* EC functions */

int olpc_ec_cmd(unsigned char cmd, unsigned char *inbuf, size_t inlen,
		unsigned char *outbuf, size_t outlen);

void olpc_register_battery_callback(void (*f)(unsigned long));
void olpc_deregister_battery_callback(void);

/* EC commands and responses */

/* SCI source values */

#define EC_SCI_SRC_EMPTY   0x00
#define EC_SCI_SRC_GAME    0x01
#define EC_SCI_SRC_BATTERY 0x02
#define EC_SCI_SRC_BATSOC  0x04
#define EC_SCI_SRC_BATERR  0x08
#define EC_SCI_SRC_EBOOK   0x10
#define EC_SCI_SRC_WLAN    0x20
#define EC_SCI_SRC_ACPWR   0x40

/* GPIO assignments */

#define OLPC_GPIO_MIC_AC     geode_gpio(1)
#define OLPC_GPIO_DCON_IRQ   geode_gpio(7)
#define OLPC_GPIO_THRM_ALRM  geode_gpio(10)
#define OLPC_GPIO_SMB_CLK    geode_gpio(14)
#define OLPC_GPIO_SMB_DATA   geode_gpio(15)
#define OLPC_GPIO_WORKAUX    geode_gpio(24)
#define OLPC_GPIO_LID        geode_gpio(26)
#define OLPC_GPIO_ECSCI      geode_gpio(27)

#endif


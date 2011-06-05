#ifndef __OLPC_XO_1_75_H
#define __OLPC_XO_1_75_H

/*
 * Register and unregister a function to be used to submit commands
 * to the EC with.  Called by the olpc-ec-1-75 module.
 */
void olpc_xo_1_75_ec_cmd_handler_set(int (*fn)(void *cookie, u8 *cmd,
					       u8 *resp, int resp_len),
				     void *cookie);
void olpc_xo_1_75_ec_cmd_handler_clear(void);

/*
 * Submit an 8-byte command to the EC.  Returns the number of bytes
 * returned by the EC, or a negative error code.  If the EC driver is
 * not loaded, returns -EOPNOTSUPP.
 */
int olpc_xo_1_75_ec_cmd(u8 *cmd, u8 *resp, int resp_len);


#endif

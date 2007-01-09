/* prototypes for OLPC embedded controller interface functions. see 
arch/i386/kernel/olpc.c 
and currently used by battery driver and audio driver. see
drivers/battery/olpc-battery.c
sound/pci/cs5535audio/cs5535audio_olpc.c
*/
int lock_ec(void);
void unlock_ec(void);

unsigned char read_ec_byte(unsigned short adr);
void write_ec_byte(unsigned char datum, unsigned short adr);

unsigned short read_ec_word(unsigned short adr);
int write_ec_command(unsigned char command);

/** 
  * This file contains wlan driver version number.
  */
/********************************************************
Change log:
	10/04/05: Add Doxygen format comments
	
********************************************************/

#define DRIVER_RELEASE_VERSION		"320.p0"

const char libertas_driver_version[] = "COMM-USB8388-" DRIVER_RELEASE_VERSION
#ifdef	DEBUG
    "-dbg"
#endif
    " ";

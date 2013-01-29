/****************************************************************************
*
*    Copyright (c) 2005 - 2012 by Vivante Corp.  All rights reserved.
*
*    The material in this file is confidential and contains trade secrets
*    of Vivante Corporation. This is proprietary information owned by
*    Vivante Corporation. No part of this work may be disclosed,
*    reproduced, copied, transmitted, or used in any way for any purpose,
*    without the express written permission of Vivante Corporation.
*
*****************************************************************************/




#include <stdarg.h>

#ifndef __gc_hal_kernel_debugfs_h_
#define __gc_hal_kernel_debugfs_h_

 #define MAX_LINE_SIZE 768           /* Max bytes for a line of debug info */


 typedef struct _gcsDebugFileSystemNode gcsDebugFileSystemNode ;


/*******************************************************************************
 **
 **                             System Related
 **
 *******************************************************************************/

gctINT    gckDebugFileSystemIsEnabled(void);

gctINT   gckDebugFileSystemInitialize(void);

gctINT   gckDebugFileSystemTerminate(void);


/*******************************************************************************
 **
 **                             Node Related
 **
 *******************************************************************************/

gctINT gckDebugFileSystemCreateNode(
            IN gctINT SizeInKB,
                        IN gctCONST_STRING  ParentName ,
                        IN gctCONST_STRING  NodeName,
                        OUT gcsDebugFileSystemNode  **Node
                        );


void gckDebugFileSystemFreeNode(
            IN gcsDebugFileSystemNode  * Node
            );



void gckDebugFileSystemSetCurrentNode(
            IN gcsDebugFileSystemNode  * Node
            );



void gckDebugFileSystemGetCurrentNode(
            OUT gcsDebugFileSystemNode  ** Node
            );


void gckDebugFileSystemPrint(
                IN gctCONST_STRING  Message,
                ...
             );

#endif



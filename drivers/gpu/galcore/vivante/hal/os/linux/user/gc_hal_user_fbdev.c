/****************************************************************************
*
*    Copyright (c) 2005 - 2011 by Vivante Corp.  All rights reserved.
*
*    The material in this file is confidential and contains trade secrets
*    of Vivante Corporation. This is proprietary information owned by
*    Vivante Corporation. No part of this work may be disclosed,
*    reproduced, copied, transmitted, or used in any way for any purpose,
*    without the express written permission of Vivante Corporation.
*
*****************************************************************************/



#ifdef EGL_API_FB
/* Enable sigaction declarations. */
#if defined(LINUX)
#if !defined _XOPEN_SOURCE
#   define _XOPEN_SOURCE 501
#endif
#endif
#include "gc_hal_user_linux.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <termios.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <linux/kd.h>
#include <linux/vt.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <sys/time.h>
#include <dlfcn.h>
#include <string.h>
#include <pthread.h>
#include <signal.h>
#include "gc_hal_eglplatform.h"

/* Structure that defines a display. */
struct _FBDisplay
{
    int                         file;
    unsigned long               physical;
    int                         stride;
    int                         width;
    int                         height;
    int                         bpp;
    int                         size;
    void *                      memory;
    struct fb_fix_screeninfo    fixInfo;
    struct fb_var_screeninfo    varInfo;
    struct fb_var_screeninfo    orgVarInfo;
    int                         backBufferY;
    int                         multiBuffer;
    pthread_cond_t              cond;
    pthread_mutex_t             condMutex;
    unsigned int                alphaLength;
    unsigned int                alphaOffset;
    unsigned int                redLength;
    unsigned int                redOffset;
    unsigned int                greenLength;
    unsigned int                greenOffset;
    unsigned int                blueLength;
    unsigned int                blueOffset;
    gceSURF_FORMAT      format;
};

/* Structure that defines a window. */
struct _FBWindow
{
    EGLNativeDisplayType      display;
    unsigned int    offset;
    int             x, y;
    int             width;
    int             height;
    /* Color format. */
    gceSURF_FORMAT      format;
};

/* Structure that defines a pixmap. */
struct _FBPixmap
{
    /* Pointer to the display data structure that owns the window. */
    EGLNativeDisplayType  display;

    /* Pointer to memory bits. */
    void*       bits;

    /* Bits per pixel. */
    int         bpp;

    /* Size. */
    int         width, height;
    int         stride;
};

/*******************************************************************************
** Private functions.
*/

/*******************************************************************************
** Display. ********************************************************************
*/

EGLNativeDisplayType
gcoOS_GetDisplay(
    void
    )
{
    return gcoOS_GetDisplayByIndex(0);
}

EGLNativeDisplayType
gcoOS_GetDisplayByIndex(
    int DisplayIndex
    )
{
    EGLNativeDisplayType display;
    char *dev, *p;

    do
    {
        if((DisplayIndex > 3) || (DisplayIndex < 0))
            return NULL;
        display = (EGLNativeDisplayType) malloc(sizeof(struct _FBDisplay));

        if (display == NULL)
        {
            break;
        }

        display->memory   = NULL;
        display->file     = -1;

        p = getenv("FB_MULTI_BUFFER");
        if (p == NULL)
        {
            display->multiBuffer = 0;
        }
        else
        {
            display->multiBuffer = atoi(p);
        }
        switch(DisplayIndex)
        {
        case 0:
            dev = getenv("FB_FRAMEBUFFER_0");
            if (dev != NULL)
            {
                display->file = open(dev, O_RDWR);
            }

            if (display->file < 0)
            {
                unsigned char i = 0;
                char const * const GALDeviceName[] =
                {
                    "/dev/fb0",
                    "/dev/graphics/fb0",
                    NULL
                };

                /* Create a handle to the device. */
                while ((display->file == -1) && GALDeviceName[i])
                {
                    display->file = open(GALDeviceName[i], O_RDWR);
                    i++;
                }
            }
            break;
        case 1:
            dev = getenv("FB_FRAMEBUFFER_1");
            if (dev != NULL)
            {
                display->file = open(dev, O_RDWR);
            }

            if (display->file < 0)
            {
                unsigned char i = 0;
                char const * const GALDeviceName[] =
                {
                    "/dev/fb1",
                    "/dev/graphics/fb1",
                    NULL
                };

                /* Create a handle to the device. */
                while ((display->file == -1) && GALDeviceName[i])
                {
                    display->file = open(GALDeviceName[i], O_RDWR);
                    i++;
                }
            }
            break;
        case 2:
            dev = getenv("FB_FRAMEBUFFER_2");
            if (dev != NULL)
            {
                display->file = open(dev, O_RDWR);
            }

            if (display->file < 0)
            {
                unsigned char i = 0;
                char const * const GALDeviceName[] =
                {
                    "/dev/fb2",
                    "/dev/graphics/fb2",
                    NULL
                };

                /* Create a handle to the device. */
                while ((display->file == -1) && GALDeviceName[i])
                {
                    display->file = open(GALDeviceName[i], O_RDWR);
                    i++;
                }
            }
            break;
        case 3:
            dev = getenv("FB_FRAMEBUFFER_3");
            if (dev != NULL)
            {
                display->file = open(dev, O_RDWR);
            }

            if (display->file < 0)
            {
                unsigned char i = 0;
                char const * const GALDeviceName[] =
                {
                    "/dev/fb3",
                    "/dev/graphics/fb3",
                    NULL
                };

                /* Create a handle to the device. */
                while ((display->file == -1) && GALDeviceName[i])
                {
                    display->file = open(GALDeviceName[i], O_RDWR);
                    i++;
                }
            }
            break;
        default:
            break;
        }

        if (display->file < 0)
        {
            break;
        }

        if (ioctl(display->file, FBIOGET_FSCREENINFO, &display->fixInfo) < 0)
        {
            break;
        }
        display->physical = display->fixInfo.smem_start;
        display->stride   = display->fixInfo.line_length;
        display->size     = display->fixInfo.smem_len;

        if (ioctl(display->file, FBIOGET_VSCREENINFO, &display->varInfo) < 0)
        {
            break;
        }

        display->orgVarInfo = display->varInfo;

        display->width  = display->varInfo.xres;
        display->height = display->varInfo.yres;
        display->bpp    = display->varInfo.bits_per_pixel;

        /* Get the color format. */
        switch (display->varInfo.green.length)
        {
        case 4:
            if (display->varInfo.blue.offset == 0)
            {
                display->format = (display->varInfo.transp.length == 0) ? gcvSURF_X4R4G4B4 : gcvSURF_A4R4G4B4;
            }
            else
            {
                display->format = (display->varInfo.transp.length == 0) ? gcvSURF_X4B4G4R4 : gcvSURF_A4B4G4R4;
            }
            break;

        case 5:
            if (display->varInfo.blue.offset == 0)
            {
                display->format = (display->varInfo.transp.length == 0) ? gcvSURF_X1R5G5B5 : gcvSURF_A1R5G5B5;
            }
            else
            {
                display->format = (display->varInfo.transp.length == 0) ? gcvSURF_X1B5G5R5 : gcvSURF_A1B5G5R5;
            }
            break;

        case 6:
            display->format = gcvSURF_R5G6B5;
            break;

        case 8:
            if (display->varInfo.blue.offset == 0)
            {
                display->format = (display->varInfo.transp.length == 0) ? gcvSURF_X8R8G8B8 : gcvSURF_A8R8G8B8;
            }
            else
            {
                display->format = (display->varInfo.transp.length == 0) ? gcvSURF_X8B8G8R8 : gcvSURF_A8B8G8R8;
            }
            break;

        default:
            display->format = gcvSURF_UNKNOWN;
            break;
        }

        /* Get the color info. */
        display->alphaLength = display->varInfo.transp.length;
        display->alphaOffset = display->varInfo.transp.offset;

        display->redLength   = display->varInfo.red.length;
        display->redOffset   = display->varInfo.red.offset;

        display->greenLength = display->varInfo.green.length;
        display->greenOffset = display->varInfo.green.offset;

        display->blueLength  = display->varInfo.blue.length;
        display->blueOffset  = display->varInfo.blue.offset;





        display->memory = mmap(0,
                               display->size,
                               PROT_READ | PROT_WRITE,
                               MAP_SHARED,
                               display->file,
                               0);

        if (display->memory == MAP_FAILED)
        {
            break;
        }

        pthread_cond_init(&display->cond, NULL);
        pthread_mutex_init(&display->condMutex, NULL);

        return display;
    }
    while (0);

    if (display != NULL)
    {
        if (display->memory != NULL)
        {
            munmap(display->memory, display->size);
        }

        if (display->file >= 0)
        {
            ioctl(display->file, FBIOPUT_VSCREENINFO, &display->orgVarInfo);
            close(display->file);
        }

        free(display);
    }

    return NULL;
}

int
gcoOS_GetDisplayInfo(
    EGLNativeDisplayType Display,
    int * Width,
    int * Height,
    unsigned long * Physical,
    int * Stride,
    int * BitsPerPixel
    )
{
    if (Display == NULL)
    {
        return 0;
    }

    if (Width != NULL)
    {
        *Width = Display->width;
    }

    if (Height != NULL)
    {
        *Height = Display->height;
    }

    if (Physical != NULL)
    {
#if USE_SW_FB
        *Physical = ~0;
#else
        *Physical = Display->physical;
#endif
    }

    if (Stride != NULL)
    {
        *Stride = Display->stride;
    }

    if (BitsPerPixel != NULL)
    {
        *BitsPerPixel = Display->bpp;
    }

    return 1;
}

int
gcoOS_GetDisplayInfoEx(
    EGLNativeDisplayType Display,
    unsigned int DisplayInfoSize,
    halDISPLAY_INFO * DisplayInfo
    )
{
    /* Valid display? */
    if (Display == NULL)
    {
        /* Display is not a valid display data structure pointer. */
        return 0;
    }

    /* Valid structure size? */
    if (DisplayInfoSize != sizeof(halDISPLAY_INFO))
    {
        /* Invalid structure size. */
        return 0;
    }

    /* Return the size of the display. */
    DisplayInfo->width  = Display->width;
    DisplayInfo->height = Display->height;

    /* Return the stride of the display. */
    DisplayInfo->stride = Display->stride;

    /* Return the color depth of the display. */
    DisplayInfo->bitsPerPixel = Display->bpp;

    /* Return the logical pointer to the display. */
    DisplayInfo->logical = Display->memory;

    /* Return the physical address of the display. */
    DisplayInfo->physical = Display->physical;

    /* Return the color info. */
    DisplayInfo->alphaLength = Display->alphaLength;
    DisplayInfo->alphaOffset = Display->alphaOffset;
    DisplayInfo->redLength   = Display->redLength;
    DisplayInfo->redOffset   = Display->redOffset;
    DisplayInfo->greenLength = Display->greenLength;
    DisplayInfo->greenOffset = Display->greenOffset;
    DisplayInfo->blueLength  = Display->blueLength;
    DisplayInfo->blueOffset  = Display->blueOffset;

    /* Determine flip support. */
    DisplayInfo->flip = (Display->multiBuffer > 1);

    /* Success. */
    return 1;
}

int
gcoOS_GetDisplayVirtual(
    EGLNativeDisplayType Display,
    int * Width,
    int * Height
    )
{
    int i;

    if (Display == NULL)
    {
        /* Bad display pointer. */
        return 0;
    }

    if (Display->multiBuffer <= 1)
    {
        /* Turned off. */
        return 0;
    }

    for (i = Display->multiBuffer; i > 1; --i)
    {
        /* Try setting up multi buffering. */
        Display->varInfo.yres_virtual = Display->height * i;
        if (ioctl(Display->file, FBIOPUT_VSCREENINFO, &Display->varInfo) >= 0)
        {
            break;
        }
    }

    /* Get current virtual screen size. */
    ioctl(Display->file, FBIOGET_VSCREENINFO, &Display->varInfo);

    /* Compute number of buffers. */
    Display->multiBuffer = Display->varInfo.yres_virtual / Display->height;

    /* Move to off-screen memory. */
    Display->backBufferY = Display->varInfo.yoffset + Display->height;
    if (Display->backBufferY >= (int)Display->varInfo.yres_virtual)
    {
        /* Warp around. */
        Display->backBufferY = 0;
    }

    /* Save size of virtual buffer. */
    *Width  = Display->varInfo.xres_virtual;
    *Height = Display->varInfo.yres_virtual;

    /* Success. */
    return 1;
}

int
gcoOS_GetDisplayBackbuffer(
    EGLNativeDisplayType Display,
    NativeWindowType Window,
    gctPOINTER    context,
    gcoSURF       surface,
    unsigned int * Offset,
    int * X,
    int * Y
    )
{
    if (Display == NULL)
    {
        /* Invalid display pointer. */
        return 0;
    }

    if (Display->multiBuffer <= 1)
    {
        /* Turned off. */
        return 0;
    }

    pthread_mutex_lock(&Display->condMutex);

    /* Return current back buffer. */
    *X = 0;
    *Y = Display->backBufferY;

    while (Display->backBufferY == (volatile int) Display->varInfo.yoffset)
    {
        pthread_cond_wait(&Display->cond, &Display->condMutex);
    }

    /* Move to next back buffer. */
    Display->backBufferY += Display->height;
    if (Display->backBufferY >= (int)Display->varInfo.yres_virtual)
    {
        /* Wrap around. */
        Display->backBufferY = 0;
    }

    pthread_mutex_unlock(&Display->condMutex);

    /* Success. */
    return 1;
}

int
gcoOS_SetDisplayVirtual(
    EGLNativeDisplayType Display,
    unsigned int Offset,
    int X,
    int Y
    )
{
    if (Display == NULL)
    {
        /* Invalid display pointer. */
        return 0;
    }

    if (Display->multiBuffer > 1)
    {
        pthread_mutex_lock(&Display->condMutex);

        /* Set display offset. */
        Display->varInfo.xoffset  = X;
        Display->varInfo.yoffset  = Y;
        Display->varInfo.activate = FB_ACTIVATE_VBL;
        ioctl(Display->file, FBIOPAN_DISPLAY, &Display->varInfo);

        pthread_cond_broadcast(&Display->cond);
        pthread_mutex_unlock(&Display->condMutex);
    }

    /* Success. */
    return 1;
}

void
gcoOS_DestroyDisplay(
    EGLNativeDisplayType Display
    )
{
    if (Display != NULL)
    {
        if (Display->memory != NULL)
        {
            munmap(Display->memory, Display->size);
            Display->memory = NULL;
        }

        ioctl(Display->file, FBIOPUT_VSCREENINFO, &Display->orgVarInfo);

        if (Display->file >= 0)
        {
            close(Display->file);
            Display->file = -1;
        }

        pthread_mutex_destroy(&Display->condMutex);
        pthread_cond_destroy(&Display->cond);

        free(Display);
    }
}

/*******************************************************************************
** Windows. ********************************************************************
*/



EGLNativeWindowType
gcoOS_CreateWindow(
    EGLNativeDisplayType Display,
    int X,
    int Y,
    int Width,
    int Height
    )
{
    EGLNativeWindowType window = NULL;

    if (Display == NULL)
    {
        return NULL;
    }

    if (Width == 0)
    {
        Width = Display->width;
    }

    if (Height == 0)
    {
        Height = Display->height;
    }

    if (X == -1)
    {
        X = ((Display->width - Width) / 2) & ~15;
    }

    if (Y == -1)
    {
        Y = ((Display->height - Height) / 2) & ~7;
    }

    if (X < 0) X = 0;
    if (Y < 0) Y = 0;
    if (X + Width  > Display->width)  Width  = Display->width  - X;
    if (Y + Height > Display->height) Height = Display->height - Y;

    do
    {
        window = (EGLNativeWindowType) malloc(sizeof(struct _FBWindow));

        if (window == NULL)
        {
            break;
        }

        window->offset = Y * Display->stride + X * ((Display->bpp + 7) / 8);

        window->display = Display;
        window->format = Display->format;
        window->x = X;
        window->y = Y;

        window->width  = Width;
        window->height = Height;

        return window;
    }
    while (0);

    return window;
}

int
gcoOS_GetWindowInfo(
    EGLNativeWindowType Window,
    int * X,
    int * Y,
    int * Width,
    int * Height,
    int * BitsPerPixel,
    unsigned int * Offset
    )
{
    if (Window == NULL)
    {
        return 0;
    }

    if (X != NULL)
    {
            *X = Window->x;
    }

    if (Y != NULL)
    {
            *Y = Window->y;
    }

    if (Width != NULL)
    {
        *Width = Window->width;
    }

    if (Height != NULL)
    {
        *Height = Window->height;
    }

    if (BitsPerPixel != NULL)
    {
        *BitsPerPixel = Window->display->bpp;
    }

    if (Offset != NULL)
    {
        *Offset = Window->offset;
    }

    return 1;
}

void
gcoOS_DestroyWindow(
    EGLNativeWindowType Window
    )
{
    if (Window != NULL)
    {
        free(Window);
    }
}

int
gcoOS_DrawImage(
    EGLNativeWindowType Window,
    int Left,
    int Top,
    int Right,
    int Bottom,
    int Width,
    int Height,
    int BitsPerPixel,
    void * Bits
    )
{
    unsigned char * ptr;
    int y;
    unsigned int bytes     = (Right - Left) * BitsPerPixel / 8;
    unsigned char * source = (unsigned char *) Bits;
    EGLNativeDisplayType display;

    if (Window == NULL)
    {
        return 0;
    }
    else
    {
        display = Window->display;
    }

	if(Bits == NULL)
	{
		return 0;
	}

    ptr = (unsigned char *) display->memory + (Left * display->bpp / 8);

    if (BitsPerPixel != display->bpp)
    {
        return 0;
    }

    if (Height < 0)
    {
        for (y = Bottom - 1; y >= Top; --y)
        {
            unsigned char * line = ptr + y * display->stride;
            memcpy(line, source, bytes);

            source += Width * BitsPerPixel / 8;
        }
    }
    else
    {
        for (y = Top; y < Bottom; ++y)
        {
            unsigned char * line = ptr + y * display->stride;
            memcpy(line, source, bytes);

            source += Width * BitsPerPixel / 8;
        }
    }

    return 1;
}

int
gcoOS_GetImage(
    EGLNativeWindowType Window,
    int Left,
    int Top,
    int Right,
    int Bottom,
    int * BitsPerPixel,
    void ** Bits
    )
{
    return 0;
}



/*******************************************************************************
** Pixmaps. ********************************************************************
*/

EGLNativePixmapType
gcoOS_CreatePixmap(
    EGLNativeDisplayType Display,
    int Width,
    int Height,
    int BitsPerPixel
    )
{
    EGLNativePixmapType   pixmap = NULL;

    if ((Width <= 0) || (Height <= 0) || (BitsPerPixel <= 0))
    {
        return NULL;
    }

    do
    {
        Width   = (Width + 0x0F) & (~0x0F); /* 16 bytes alignment. */
        Height  = (Height+ 0x03) & (~0x03); /*  4 bytes alignment. */

        pixmap = (EGLNativePixmapType) malloc(sizeof (struct _FBPixmap));

        if (pixmap == NULL)
        {
            break;
        }

        pixmap->bits = malloc(Width * Height * (BitsPerPixel + 7) / 8);
        if (pixmap->bits == NULL)
        {
            free(pixmap);
            pixmap = NULL;

            break;
        }

        pixmap->display = Display;

        pixmap->width = Width;
        pixmap->height = Height;

        pixmap->bpp     = (BitsPerPixel + 0x07) & (~0x07);
        pixmap->stride  = Width * pixmap->bpp / 8;

        return pixmap;

    }
    while (0);

    return NULL;
}

int
gcoOS_GetPixmapInfo(
    EGLNativePixmapType Pixmap,
    int * Width,
    int * Height,
    int * BitsPerPixel,
    int * Stride,
    void ** Bits
    )
{
    if (Pixmap == NULL)
    {
        return 0;
    }

    if (Width != NULL)
    {
        *Width = Pixmap->width;
    }

    if (Height != NULL)
    {
        *Height = Pixmap->height;
    }

    if (BitsPerPixel != NULL)
    {
        *BitsPerPixel = Pixmap->bpp;
    }

    if (Stride != NULL)
    {
        *Stride = Pixmap->stride;
    }

    if (Bits != NULL)
    {
        *Bits = Pixmap->bits;
    }

    return 1;
}

void
gcoOS_DestroyPixmap(
    EGLNativePixmapType Pixmap
    )
{
    if (Pixmap == NULL)
    {
        return;
    }

    if (Pixmap->bits != NULL)
    {
        free(Pixmap->bits);
    }

    free(Pixmap);
}

int
gcoOS_DrawPixmap(
    EGLNativePixmapType Pixmap,
    int Left,
    int Top,
    int Right,
    int Bottom,
    int Width,
    int Height,
    int BitsPerPixel,
    void * Bits
    )
{
    return 0;
}
#endif

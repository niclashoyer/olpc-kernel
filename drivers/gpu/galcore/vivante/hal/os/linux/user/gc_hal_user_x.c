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



#ifndef EGL_API_FB
#include "gc_hal_user_linux.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <stdlib.h>
#include <sys/time.h>
#include <dlfcn.h>
#include <string.h>
#include <signal.h>
#include "gc_hal_eglplatform.h"

/*******************************************************************************
** Display.
*/

void
_GetColorBitsInfoFromMask(
    unsigned long Mask,
    unsigned int *Length,
    unsigned int *Offset
)
{
    int start, end;
    size_t i;

    if (Length == NULL && Offset == NULL)
    {
        return;
    }

    if (Mask == 0)
    {
        start = 0;
        end   = 0;
    }
    else
    {
        start = end = -1;

        for (i = 0; i < (sizeof(Mask) * 8); i++)
        {
            if (start == -1)
            {
                if ((Mask & (1 << i)) > 0)
                {
                    start = i;
                }
            }
            else if ((Mask & (1 << i)) == 0)
            {
                end = i;
                break;
            }
        }

        if (end == -1)
        {
            end = i;
        }
    }

    if (Length != NULL)
    {
        *Length = end - start;
    }

    if (Offset != NULL)
    {
        *Offset = start;
    }
}

EGLNativeDisplayType
gcoOS_GetDisplay(
	void
    )
{
    EGLNativeDisplayType display;
    XImage *image;
    int             screen;
    Visual *        visual;
    int             depth;
    do
    {

        display = XOpenDisplay(NULL);
        if (display == NULL)
        {
            break;
        }

        screen = DefaultScreen(display);

        visual = DefaultVisual(display, screen);


        depth = DefaultDepth(display, screen);

        image = XGetImage(display,
                          DefaultRootWindow(display),
                          0, 0, 1, 1, AllPlanes, ZPixmap);

        if (image == NULL)
        {
            /* Error. */
            break;
        }
        XDestroyImage(image);

        return display;
    }
    while (0);

    if (display != NULL)
    {
        XCloseDisplay(display);
    }

    return NULL;
}

EGLNativeDisplayType
gcoOS_GetDisplayByIndex(
    int DisplayIndex
    )
{
	return gcoOS_GetDisplay();
}

int
gcoOS_GetDisplayInfo(
    EGLNativeDisplayType Display,
    int * Width,
    int * Height,
    unsigned long * Physical,
    int * Stride,
    int * Bpp
    )
{
    Screen * screen;
    XImage *image;

    if (Display == NULL)
    {
        return 0;
    }

    screen = XScreenOfDisplay(Display, DefaultScreen(Display));

    if (Width != NULL)
    {
        *Width = XWidthOfScreen(screen);
    }

    if (Height != NULL)
    {
        *Height = XHeightOfScreen(screen);
    }

    if (Physical != NULL)
    {
        *Physical = ~0;
    }

    if (Stride != NULL)
    {
        *Stride = 0;
    }

    if (Bpp != NULL)
    {
        image = XGetImage(Display,
            DefaultRootWindow(Display),
            0, 0, 1, 1, AllPlanes, ZPixmap);

        if (image != NULL)
        {
            *Bpp = image->bits_per_pixel;
            XDestroyImage(image);
        }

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
    Screen * screen;
    XImage *image;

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

    image = XGetImage(Display,
        DefaultRootWindow(Display),
        0, 0, 1, 1, AllPlanes, ZPixmap);

    if (image == NULL)
    {
        /* Error. */
        return 0;
    }

    _GetColorBitsInfoFromMask(image->red_mask, &DisplayInfo->redLength, &DisplayInfo->redOffset);
    _GetColorBitsInfoFromMask(image->green_mask, &DisplayInfo->greenLength, &DisplayInfo->greenOffset);
    _GetColorBitsInfoFromMask(image->blue_mask, &DisplayInfo->blueLength, &DisplayInfo->blueOffset);

    XDestroyImage(image);

    screen = XScreenOfDisplay(Display, DefaultScreen(Display));

    /* Return the size of the display. */
    DisplayInfo->width  = XWidthOfScreen(screen);
    DisplayInfo->height = XHeightOfScreen(screen);

    /* The stride of the display is not known in the X environment. */
    DisplayInfo->stride = ~0;

    DisplayInfo->bitsPerPixel = image->bits_per_pixel;

    /* Get the color info. */
    DisplayInfo->alphaLength = image->bits_per_pixel - image->depth;
    DisplayInfo->alphaOffset = image->depth;

    /* The logical address of the display is not known in the X
    ** environment. */
    DisplayInfo->logical = NULL;

    /* The physical address of the display is not known in the X
    ** environment. */
    DisplayInfo->physical = ~0;

    /* No flip. */
    DisplayInfo->flip = 0;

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
    return 0;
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
    return 0;
}

int
gcoOS_SetDisplayVirtual(
    EGLNativeDisplayType Display,
    unsigned int Offset,
    int X,
    int Y
    )
{
    return 0;
}

void
gcoOS_DestroyDisplay(
    EGLNativeDisplayType Display
    )
{
    if (Display != NULL)
    {
        XCloseDisplay(Display);
    }
}

/*******************************************************************************
** Windows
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
    EGLNativeWindowType window = 0;
    XSetWindowAttributes attr;

    do
    {
        Screen * screen;
        int width, height;

        screen = XScreenOfDisplay(Display, DefaultScreen(Display));
        width  = XWidthOfScreen (screen);
        height = XHeightOfScreen(screen);

        attr.background_pixmap = 0;
        attr.border_pixel      = 0;
        attr.event_mask        = ButtonPressMask
                               | ButtonReleaseMask
                               | KeyPressMask
                               | KeyReleaseMask
                               | ResizeRedirectMask
                               | PointerMotionMask;


        /* Test for zero width. */
        if (Width == 0)
        {
            /* Use display width instead. */
            Width = width;
        }

        /* Test for zero height. */
        if (Height == 0)
        {
            /* Use display height instead. */
            Height = height;
        }

        /* Test for auto-center X coordinate. */
        if (X == -1)
        {
            /* Center the window horizontally. */
            X = (width - Width) / 2;
        }

        /* Test for auto-center Y coordinate. */
        if (Y == -1)
        {
            /* Center the window vertically. */
            Y = (height - Height) / 2;
        }

        /* Clamp coordinates to display. */
        if (X < 0) X = 0;
        if (Y < 0) Y = 0;
        if (X + Width  > width)  Width  = width  - X;
        if (Y + Height > height) Height = height - Y;

        window = XCreateWindow(Display,
                               RootWindow(Display,
                                          DefaultScreen(Display)),
                               X, Y,
                               Width, Height,
                               0,
                               DefaultDepth(Display, DefaultScreen(Display)),
                               InputOutput,
                               DefaultVisual(Display, DefaultScreen(Display)),
                               CWBackPixel
                               | CWBorderPixel
                               | CWEventMask,
                               &attr);

        if (!window)
        {
            break;
        }

        XMoveWindow(Display, window, X, Y);

        return window;
    }
    while (0);

    if (window)
    {
        XUnmapWindow(Display, window);
        XDestroyWindow(Display, window);
    }

    return 0;
}

int
gcoOS_GetWindowInfo(
    EGLNativeDisplayType Display,
    EGLNativeWindowType Window,
    int * X,
    int * Y,
    int * Width,
    int * Height,
    int * BitsPerPixel,
    unsigned int * Offset
    )
{
    XWindowAttributes attr;
    XImage *image;

    if (Window == 0)
    {
        return 0;
    }

        XGetWindowAttributes(Display, Window, &attr);

        if (X != NULL)
        {
            *X = attr.x;
        }

        if (Y != NULL)
        {
            *Y = attr.y;
        }

        if (Width != NULL)
        {
            *Width = attr.width;
        }

        if (Height != NULL)
        {
            *Height = attr.height;
        }

        if (BitsPerPixel != NULL)
        {
            image = XGetImage(Display,
                DefaultRootWindow(Display),
                0, 0, 1, 1, AllPlanes, ZPixmap);

            if (image != NULL)
            {
                *BitsPerPixel = image->bits_per_pixel;
                XDestroyImage(image);
            }
        }

        if (Offset != NULL)
        {
            *Offset = 0;
        }

        return 1;
}

void
gcoOS_DestroyWindow(
    EGLNativeDisplayType Display,
    EGLNativeWindowType Window
    )
{
    if((Display == NULL) || (Window == 0))
        return;
    XUnmapWindow(Display, Window);
    XDestroyWindow(Display, Window);
}

/*
    vdkDrawImage

    Draw a rectangle from a bitmap to the window client area.

    PARAMETERS:

        vdkWindow Window
            Pointer to the window data structure returned by vdkCreateWindow.

        int Left
            Left coordinate of rectangle.

        int Top
            Top coordinate of rectangle.

        int Right
            Right coordinate of rectangle.

        int Bottom
            Bottom coordinate of rectangle.

        int Width
            Width of the specified bitmap.

        int Height
            Height of the specified bitmap.  If height is negative, the bitmap
            is bottom-to-top.

        int BitsPerPixel
            Color depth of the bitmap.

        void * Bits
            Pointer to the bits of the bitmap.

    RETURNS:

        1 if the rectangle has been copied to the window, or 0 if there is an
        error.

*/
int
gcoOS_DrawImage(
    EGLNativeDisplayType Display,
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
    GC gc = NULL;
    XImage * image = NULL;
    int result = 0;
    void * bits = Bits;

        do
        {
            gc = XCreateGC(Display,
                Window,
                0,
                NULL);

            if (gc == NULL)
            {
                break;
            }

            if (Height < 0)
            {
                int stride = Width * BitsPerPixel / 8;
                int bitmapSize = -Height * stride;

                char * dest;
                char * src;
                int i;

                Height = -Height;

                bits = malloc(bitmapSize);
                if (bits == NULL)
                {
                    break;
                }

                dest = (char *) bits;
                src  = (char *) Bits + stride * (Height - 1);

                for (i = 0; i < Height; i++)
                {
                    memcpy(dest, src, stride);

                    dest = dest + stride;
                    src  = src  - stride;
                }
            }

            image = XCreateImage(Display,
                DefaultVisual(Display, DefaultScreen(Display)),
                DefaultDepth(Display, DefaultScreen(Display)),
                ZPixmap,
                0,
                bits,
                Width,
                Height,
                8,
                Width * BitsPerPixel / 8);

            if (image == NULL)
            {
                break;
            }

            if (XPutImage(Display,
                Window,
                gc,
                image,
                Left, Top,
                Left, Top,
                Right - Left, Bottom - Top) != Success)
            {
                break;
            }

            XFlush(Display);

            result = 1;
        }
        while (0);

        if (image != NULL)
        {
            image->data = NULL;
            XDestroyImage(image);
        }

        if (gc != NULL)
        {
            XFreeGC(Display, gc);
        }

        if ((bits != Bits) && (bits != NULL))
        {
            free(bits);
        }

    /* Success. */
    return result;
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
    /* Get default root window. */
    XImage *image;
    EGLNativePixmapType pixmap;
    Window rootWindow = DefaultRootWindow(Display);

    /* Check BitsPerPixel, only support 16bit and 32bit now. */
    switch (BitsPerPixel)
    {
    case 0:
        image = XGetImage(Display,
            rootWindow,
            0, 0, 1, 1, AllPlanes, ZPixmap);

        if (image == NULL)
        {
            /* Error. */
            return 0;
        }
        BitsPerPixel = image->bits_per_pixel;
        break;

    case 16:
    case 32:
        break;

    default:
        return 0;
    }

    do
    {
        /* Create native pixmap, ie X11 Pixmap. */
        pixmap = XCreatePixmap(Display,
            rootWindow,
            Width,
            Height,
            BitsPerPixel);

        if (pixmap == 0)
        {
            break;
        }

        /* Flush command buffer. */
        XFlush(Display);

        return pixmap;
    }
    while (0);

    /* Roll back. */
    if (pixmap != 0)
    {
        XFreePixmap(Display, pixmap);
        XFlush(Display);
    }

    return 0;
}

int
gcoOS_GetPixmapInfo(
    EGLNativeDisplayType Display,
    EGLNativePixmapType Pixmap,
    int * Width,
    int * Height,
    int * BitsPerPixel,
    int * Stride,
    void ** Bits
    )
{
    Window rootWindow;
    int x, y;
    unsigned int width, height, borderWidth, bitsPerPixel;

    if (Pixmap == 0)
    {
        return 0;
    }

    /* Query pixmap parameters. */
    if (XGetGeometry(Display,
        Pixmap,
        &rootWindow,
        &x, &y, &width, &height,
        &borderWidth,
        &bitsPerPixel) == False)
    {
        return 0;
    }

    /* Set back values. */
    if (Width != NULL)
    {
        *Width = width;
    }

    if (Height != NULL)
    {
        *Height = height;
    }

    if (BitsPerPixel != NULL)
    {
        *BitsPerPixel = bitsPerPixel;
    }

    /* Can not get stride or Bits from Pixmap. */
    if (((Stride != NULL) && (*Stride != -1)) ||
        ((Bits != NULL) && (*Bits != NULL)))
    {
        return 0;
    }

    return 1;
}

void
gcoOS_DestroyPixmap(
    EGLNativeDisplayType Display,
    EGLNativePixmapType Pixmap
    )
{
    if (Pixmap != 0)
    {
        XFreePixmap(Display, Pixmap);
        XFlush(Display);
    }
}

/*
    vdkDrawPixmap

    Draw a rectangle from a bitmap to the pixmap client area.

    PARAMETERS:

        vdkPixmap Pixmap
            Pointer to the pixmap data structure returned by vdkCreatePixmap.

        int Left
            Left coordinate of rectangle.

        int Top
            Top coordinate of rectangle.

        int Right
            Right coordinate of rectangle.

        int Bottom
            Bottom coordinate of rectangle.

        int Width
            Width of the specified bitmap.

        int Height
            Height of the specified bitmap.  If height is negative, the bitmap
            is bottom-to-top.

        int BitsPerPixel
            Color depth of the bitmap.

        void * Bits
            Pointer to the bits of the bitmap.

    RETURNS:

        1 if the rectangle has been copied to the pixmap, or 0 if there is an
        error.
*/
int
gcoOS_DrawPixmap(
    EGLNativeDisplayType Display,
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
    int result = 0;
    Screen* xScreen;
    Visual* xVisual;
    int     status;
    XImage* xImage = NULL;
    GC gc = NULL;

    Drawable pixmap = Pixmap;

    do
    {
        /* Create graphics context. */
        gc = XCreateGC(Display, pixmap, 0, NULL);

        /* Fetch defaults. */
        xScreen = DefaultScreenOfDisplay(Display);
        xVisual = DefaultVisualOfScreen(xScreen);

        /* Create image from the bits. */
        xImage = XCreateImage(Display,
            xVisual,
            BitsPerPixel,
            ZPixmap,
            0,
            (char*) Bits,
            Width,
            Height,
            8,
            Width * BitsPerPixel / 8);

        if (xImage == NULL)
        {
            /* Error. */
            break;
        }

        /* Draw the image. */
        status = XPutImage(Display,
            Pixmap,
            gc,
            xImage,
            Left, Top,           /* Source origin. */
            Left, Top,           /* Destination origin. */
            Right - Left, Bottom - Top);

        if (status != Success)
        {
            /* Error. */
            break;
        }

        /* Flush buffers. */
        status = XFlush(Display);

        if (status != Success)
        {
            /* Error. */
            break;
        }

        /* Success. */
        result = 1;
    }
    while (0);

    /* Destroy the image. */
    if (xImage != NULL)
    {
        xImage->data = NULL;
        XDestroyImage(xImage);
    }

    /* Free graphics context. */
    XFreeGC(Display, gc);

    /* Return result. */
    return result;
}
#endif


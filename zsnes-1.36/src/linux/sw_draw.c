//Copyright (C) 1997-2001 ZSNES Team ( zsknight@zsnes.com / _demo_@zsnes.com )
//
//This program is free software; you can redistribute it and/or
//modify it under the terms of the GNU General Public License
//as published by the Free Software Foundation; either
//version 2 of the License, or (at your option) any later
//version.
//
//This program is distributed in the hope that it will be useful,
//but WITHOUT ANY WARRANTY; without even the implied warranty of
//MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//GNU General Public License for more details.
//
//You should have received a copy of the GNU General Public License
//along with this program; if not, write to the Free Software
//Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.

#include "gblhdr.h"
#include "sw_draw.h"

#define BYTE  unsigned char
#define WORD  unsigned short
#define DWORD unsigned long

enum { FALSE = 0, TRUE = !FALSE };

// VIDEO VARIABLES
extern unsigned char cvidmode;
extern SDL_Surface *surface;
extern int SurfaceX, SurfaceY;
extern int SurfaceLocking;

extern void LinuxExit();

extern unsigned int vidbuffer;
extern DWORD converta;
extern unsigned int BitConv32Ptr;
extern unsigned char curblank;
void UpdateVFrame(void);

int sw_start(int width, int height, int req_depth, int FullScreen)
{
    unsigned int color32, p;
    int i;
    Uint32 flags = SDL_DOUBLEBUF | SDL_HWSURFACE | SDL_HWPALETTE;
    DWORD GBitMask;
    
    p = BitConv32Ptr;
    for(i=0; i<65536; i++) {
        color32 = ((i&0xF800)<<8) + ((i&0x07E0)<<5) + ((i&0x001F)<<3)+0xFF000000;
	    (*(unsigned int *)(p)) = color32;
	    p += 4;
    }
    
    flags |= (FullScreen ? SDL_FULLSCREEN : 0);
    
    {
        SDL_Surface *new_surface = SDL_SetVideoMode(width,height,req_depth,flags);
        if (!new_surface) {
            fprintf(stderr,"Could not set %dx%d video mode.\n",width,height);
            return FALSE;
        }
        surface = new_surface;
        SurfaceX = surface->w;
        SurfaceY = surface->h;
    }
    
    SurfaceLocking = SDL_MUSTLOCK(surface);
    SDL_WarpMouse(SurfaceX/4,SurfaceY/4);

    // Grab mouse in fullscreen mode
    FullScreen ? SDL_WM_GrabInput(SDL_GRAB_ON) : SDL_WM_GrabInput(SDL_GRAB_OFF);

#ifdef ZSNES_137N
    extern int UpdateSeasonalTitle(void);
    UpdateSeasonalTitle();
#else
    SDL_WM_SetCaption ("ZSNES","ZSNES");
#endif
    SDL_ShowCursor(0);

    // Check hardware for 565/555
    GBitMask = surface->format->Gmask;
    if(GBitMask != 0x07E0) {
        converta = 1;
    } else {
        converta = 0;
    }

    return TRUE;
}

void sw_end() {
    // Do nothing
}

static void LockSurface(void)
{
    if (SurfaceLocking) SDL_LockSurface(surface);
}

static void UnlockSurface(void)
{
    if (SurfaceLocking) SDL_UnlockSurface(surface);
    SDL_Flip(surface);
}

extern DWORD AddEndBytes;
extern DWORD NumBytesPerLine;
extern unsigned char *WinVidMemStart;
extern unsigned char NGNoTransp;
extern unsigned char newengen;
extern unsigned short resolutn;
extern void copy640x480x16bwin(void);
extern void ClearWin16 (void);
extern void DrawWin256x224x16(void);
extern void DrawWin320x240x16(void);

DWORD ScreenPtr;
DWORD SurfBufD;
DWORD pitch;

#ifdef ZSNES_137N
/* A nonzero row count selects the unfiltered doubled raster in copyvwin.asm. */
unsigned char SDLIntegerRows;
extern unsigned char scanlines;
static WORD doubled[512*480];

int SDLIntegerScale(int width,int height,int rows)
{
    int x=width/256, y=height/rows;
    int scale=x<y?x:y;
    return scale>0?scale:1;
}

static void draw_integer_frame(void)
{
    int rows=resolutn==239?239:224;
    int scale=SDLIntegerScale(SurfaceX,SurfaceY,rows);
    int left=(SurfaceX-256*scale)/2, top=(SurfaceY-rows*scale)/2;
    int right=left+256*scale, bottom=top+rows*scale;
    int first=left>0?left:0, end=right<SurfaceX?right:SurfaceX;
    int repeat=scale, source_pitch=288, y;
    const WORD *source=(const WORD *)ScreenPtr;
    if (!(scale&1)) {
        unsigned char previous_scanlines=scanlines;
        SDLIntegerRows=(unsigned char)rows;
        scanlines=0;
        WinVidMemStart=(unsigned char *)doubled;
        NumBytesPerLine=sizeof(doubled[0])*512;
        AddEndBytes=0;
        copy640x480x16bwin();
        scanlines=previous_scanlines;
        SDLIntegerRows=0;
        source=doubled;
        source_pitch=512;
        repeat=scale/2;
    }
    for (y=0;y<SurfaceY;++y) {
        unsigned char *row_start=(unsigned char *)surface->pixels+y*pitch;
        WORD *row=(WORD *)row_start;
        if (y<top || y>=bottom) {
            memset(row,0,SurfaceX*sizeof(*row));
        } else if (y>0 && (y-top)%repeat) {
            memcpy(row,row_start-pitch,SurfaceX*sizeof(*row));
        } else {
            const WORD *line=source+(y-top)/repeat*source_pitch;
            int x=first;
            memset(row,0,first*sizeof(*row));
            while (x<end) {
                int column=(x-left)/repeat;
                int next=left+(column+1)*repeat;
                if (next>end) next=end;
                do {row[x++]=line[column];} while (x<next);
            }
            memset(row+end,0,(SurfaceX-end)*sizeof(*row));
        }
    }
}
#endif

void sw_clearwin()
{
    pitch = surface->pitch;
    SurfBufD = (DWORD) surface->pixels;

    LockSurface();
    ClearWin16();
    UnlockSurface();
}

void sw_drawwin()
{
    NGNoTransp = 0;             // Set this value to 1 within the appropriate
                                // video mode if you want to add a custom
                                // transparency routine or hardware
                                // transparency.  This only works if
                                // the value of newengen is equal to 1.
                                // (see ProcessTransparencies in newgfx16.asm
                                //  for ZSNES' current transparency code)
    UpdateVFrame();
    if (curblank != 0) return;

    LockSurface();

    ScreenPtr = vidbuffer;
    ScreenPtr += 16*2+32*2+256*2;

    pitch = surface->pitch;
    SurfBufD = (DWORD) surface->pixels;

    if (SurfBufD == 0) {
	UnlockSurface();
	return;
    }

#ifdef ZSNES_137N
    if (SDLIntegerMode) {
        draw_integer_frame();
        UnlockSurface();
        return;
    }
#endif
    if (resolutn == 239) ScreenPtr+=8*288*2;

    if (SurfaceX == 256 && SurfaceY == 224) {
	    DrawWin256x224x16();
    } else if (SurfaceX == 320 && SurfaceY == 240) {
	    DrawWin320x240x16();
    } else if(SurfaceX == 512 && SurfaceY == 448) {
	AddEndBytes = pitch-1024;
	NumBytesPerLine = pitch;
	WinVidMemStart = (void*)SurfBufD;
	copy640x480x16bwin();
    } else if (SurfaceX == 640 && SurfaceY == 480) {
	AddEndBytes = pitch-1024;
	NumBytesPerLine = pitch;
	WinVidMemStart = (void*) (SurfBufD + 16*640*2 + 64*2);
	copy640x480x16bwin();
    }
    UnlockSurface();
}

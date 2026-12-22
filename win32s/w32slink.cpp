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

// ZSNES-N for Win32s 1.25a, Windows NT 3.1, WinOS/2 and Windows 95: the Windows front end without
// DirectX. Derived from winlink.cpp. Video goes through GDI (and optionally WinG), sound through
// waveOut, the keyboard through key messages, the mouse through the cursor position and the
// joysticks through winmm. It runs from one thread and one message loop.

extern "C" {
   #include <windows.h>
   #include <stdio.h>
   #include <mmsystem.h>
   #include <time.h>
}
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "w32srt.h"

// Milliseconds. timeGetTime is unusable under WinOS/2 (it stops advancing), so it is checked against
// GetTickCount (55 ms steps on Windows 3.1): during the first second, and afterwards whenever it has
// not moved for 250 ms of GetTickCount. GetTickCount is used from then on. The result stays continuous.
extern "C" DWORD W32sMs(void)
{
   static int mode;               // 0 deciding, 1 timeGetTime, 2 GetTickCount
   static DWORD tick0, mm0, offset, lastMm, lastMove, lastTick, same;
   DWORD tick = GetTickCount();
   // Under WinOS/2 the clocks of a Windows session may only advance while it yields: when the time has
   // not changed for many calls (the emulator waiting for the next frame), give up the time slice.
   if (tick == lastTick) { if (++same >= 2000) { same = 0; Sleep(1); tick = GetTickCount(); } }
   else { lastTick = tick; same = 0; }
   if (mode == 2) return tick + offset;
   DWORD mm = timeGetTime();
   if (mode == 1) {
      // Forward and in step with GetTickCount (within a second): keep it.
      if (mm != lastMm && (LONG)(mm - lastMm) > 0 && (LONG)((mm - lastMm) - (tick - lastMove)) < 1000) { lastMm = mm; lastMove = tick; return mm + offset; }
      if (mm == lastMm && tick - lastMove < 250) return mm + offset;
      W32sTrace("clock: timeGetTime went from %lu to %lu in %lu ms of GetTickCount, using GetTickCount", lastMm, mm, tick - lastMove);
      mm = lastMm + (tick - lastMove);
      offset = mm + offset - tick;
      mode = 2;
      return tick + offset;
   }
   if (!tick0) { tick0 = tick ? tick : 1; mm0 = mm; return tick; }
   DWORD dt = tick - tick0;
   if (dt >= 1000) {
      DWORD dm = mm - mm0;
      mode = (dm > dt / 2 && dm < dt * 2) ? 1 : 2;
      offset = mode == 1 ? tick - mm : 0;
      lastMm = mm; lastMove = tick;
      W32sTrace("clock: %s (GetTickCount +%lu ms, timeGetTime +%lu ms)", mode == 1 ? "timeGetTime" : "GetTickCount", dt, dm);
   }
   return tick;
}
#define timeGetTime W32sMs
#include "resource.h"
#include <string.h>

DWORD WindowWidth = 256;
DWORD WindowHeight = 224;

DWORD FullScreen=0;
DWORD Moving=0;
DWORD SoundBufferSize=1024*18;
DWORD FirstSound=1;

int SoundEnabled=1;

DWORD FirstActivate = 1;

#define BYTE   unsigned char
#define WORD   unsigned short
#define DWORD  unsigned long

extern "C" { HWND hMainWindow; }

extern "C"
{
HINSTANCE hInst;
}

RECT                    rcWindow;
int                     SndDummy;

DWORD                   BitDepth;
DWORD                   GBitMask;
BYTE                    BackColor=0;
DEVMODE                 mode;

float                   MouseMinX=0;
float                   MouseMaxX=256;
float                   MouseMinY=0;
float                   MouseMaxY=223;
float                   MouseX;
float                   MouseY;
float                   MouseMoveX;
float                   MouseMoveY;
int                     MouseMove2X;
int                     MouseMove2Y;
BYTE                    MouseButtonPressed;

DWORD                   SurfaceX=0;
DWORD                   SurfaceY=0;

BYTE                    IsActivated=1;
BYTE                    AltTimer=0;
WORD                    PrevRes=0;
RECT                    BlitArea;

extern "C" {
DWORD                   MouseButton;
}

extern "C" void FreeDirectX()
{
   exit(0);
}

static const char *IniFile();
extern "C" DWORD WhichRemote;   // gui.asm (CNetType is declared with the other GUI variables below)

// Windows 3.1 programs cannot be given environment variables of their own, and the VC6 C runtime does
// not see variables that _putenv adds on Windows NT 3.1, so the netplay test settings (ZSNES_NETPLAY_TEST_*)
// and the other variables ZSNES reads can be put in the [Environment] section of <exe>.INI.
// getenv is W32sGetenv in every C source of this build (w32senv.h).
extern "C" char *W32sGetenv(const char *name)
{
   // Callers keep the pointers (netrepl.c reads a dozen variables before it opens a file), so every
   // value found is kept in its own allocation, one per name.
   static struct { char *name, *value; } cache[32];
   static int used;
   char value[512];
   int k;
   if (!name || !*name) return NULL;
   // Look the name up in the list of keys: Windows 3.1 and 95 do not return the default for a
   // missing key reliably, so a sentinel default cannot tell "absent" from "present".
   static char keys[2048];
   char *key;
   bool found = false;
   DWORD n = GetPrivateProfileString("Environment", NULL, "", keys, sizeof(keys), IniFile());
   for (key = keys; n && *key; key += strlen(key) + 1)
      if (!lstrcmpi(key, name)) { found = true; break; }
   if (found) GetPrivateProfileString("Environment", key, "", value, sizeof(value), IniFile());
   else
   {
      DWORD n = GetEnvironmentVariable(name, value, sizeof(value));
      static int traced;
      if (n && traced++ < 40) W32sTrace("getenv: %s from the environment (%lu): %.40s", name, n, value);
      if (!n || n >= sizeof(value)) return NULL;
   }
   for (k = 0; k < used; ++k)
      if (!lstrcmpi(cache[k].name, name))
      {
         if (strcmp(cache[k].value, value)) { free(cache[k].value); cache[k].value = _strdup(value); }
         return cache[k].value;
      }
   if (used == 32) return NULL;
   cache[used].name = _strdup(name);
   cache[used].value = _strdup(value);
   return cache[used++].value;
}
// Called first by WinMain: logs the INI settings.
extern "C" void ImportDirectX()
{
   static char names[2048];
   char *name;
   DWORD n = GetPrivateProfileString("Environment", NULL, "", names, sizeof(names), IniFile());
   W32sTrace("code: ImportDirectX at %08lX", (DWORD)ImportDirectX);
   for (name = names; n && *name; name += strlen(name) + 1)
      W32sTrace("environment: %s=%s", name, W32sGetenv(name));
}
#define UPDATE_TICKS_GAME 1000.855001760297741789468390082/60      // milliseconds per world update
#define UPDATE_TICKS_GAMEPAL 1000/50   // milliseconds per world update
#define UPDATE_TICKS_GUI 1000/36       // milliseconds per world update
#define UPDATE_TICKS_UDP 1000/60       // milliseconds per world update

_int64 start, end, freq, update_ticks_pc, start2, end2, update_ticks_pc2;
static DWORD lastTime;
static __int64 totalMs;
static __int64 W32sNow(void)
{
   DWORD now = timeGetTime();
   DWORD step = now - lastTime;
   if (lastTime && step > 1000) step = 0;   // a clock jump must not make the emulator catch up for ages
   totalMs += step;
   lastTime = now;
   return totalMs * 1000;
}
#define QueryPerformanceCounter(x) (*(__int64 *)(x) = W32sNow(), TRUE)
#define QueryPerformanceFrequency(x) (*(__int64 *)(x) = 1000000, TRUE)

void ReleaseDirectDraw();
void ReleaseDirectSound();
void ReleaseDirectInput();

extern "C"
{
   void drawscreenwin(void);
   DWORD LastUsedPos=0;
   DWORD CurMode=-1;
}

#ifdef ZSNES_137N
struct IntegerMode { WORD width, height, scale, fullscreen; };
extern "C" const IntegerMode IntegerModeTable[];
static const IntegerMode *integerMode;
// The desktop regression sends GUI mouse samples to its own window. This
// opt-in path keeps the host pointer and other applications out of the test.
static bool testGuiMouse;
static int testMouseX, testMouseY, testLeftButton;
#endif
#ifdef ZSNES_138N
static bool testEscapeDown;
#endif

static bool ExclusiveDisplay()
{
    return false;
}

extern "C" BYTE vsyncon;
extern "C" BYTE TripleBufferWin;

DWORD InputEn=0;
extern "C" void MouseUnacquire(void);
#include "video.inc"

void DrawScreen()
{
   PresentFrame();
}

extern "C" {
void initwinvideo();
void DosExit(void);
extern BYTE GUIOn2;
#ifdef ZSNES_136N
extern BYTE CNetType;
#endif
extern BYTE StereoSound;
extern DWORD SoundQuality;
extern BYTE HighPriority;
extern BYTE AlwaysOnTop;
extern BYTE SaveMainWindowPos;
extern BYTE AlternateTimer;
extern BYTE AllowMultipleInst;
extern BYTE DisableScreenSaver;
extern BYTE TrapMouseCursor;
extern signed short int MainWindowX;
extern signed short int MainWindowY;
extern int CurKeyPos;
extern int CurKeyReadPos;
extern int KeyBuffer[16];
}

static bool KeepNetplayRunning()
{
#ifdef ZSNES_136N
   return CNetType == 15 || (CNetType >= 20 && CNetType <= 22);
#else
   return false;
#endif
}

extern "C" void CheckPriority()
{
   if (HighPriority == 1) SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
      else SetPriorityClass(GetCurrentProcess(), NORMAL_PRIORITY_CLASS);
}

extern "C" void CheckAlwaysOnTop()
{
   if (AlwaysOnTop == 1) SetWindowPos(hMainWindow, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
      else SetWindowPos(hMainWindow, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
}

extern "C" void CheckScreenSaver()
{
   if (DisableScreenSaver == 1 && IsActivated == 1) SystemParametersInfo(SPI_SETSCREENSAVEACTIVE, FALSE, 0, SPIF_SENDCHANGE);
      else SystemParametersInfo(SPI_SETSCREENSAVEACTIVE, TRUE, 0, SPIF_SENDCHANGE);
}

extern "C" void MinimizeWindow()
{
   ShowWindow(hMainWindow, SW_MINIMIZE);
   IsActivated = 0;
}

extern "C" BYTE MouseWheel;

#include "input.inc"
#include "sound.inc"

BOOL InputAcquire(void)
{
   InputEn = 1;
   MouseAcquire();
   return TRUE;
}

BOOL InputDeAcquire(void)
{
   MouseUnacquire();
   InputEn = 0;
   ClearKeys();
#ifdef ZSNES_136N
   MouseButton = MouseButtonPressed = 0;
   MouseMoveX = MouseMoveY = 0;
#endif
   return TRUE;
}

BOOL InputRead(void)
{
   MouseMoveX=0;
   MouseMoveY=0;
   if (!InputEn) return FALSE;
   if (mouseAcq)
   {
      POINT p, c = MouseCenter();
      GetCursorPos(&p);
      MouseMoveX = (float)(p.x - c.x);
      MouseMoveY = (float)(p.y - c.y);
      if (p.x != c.x || p.y != c.y) SetCursorPos(c.x, c.y);
      DWORD nb = PhysicalButtons();
      if (nb != MouseButton) W32sTrace("mouse: buttons %lu", nb);
      MouseButton = nb;
   }
   return TRUE;
}

extern "C" void SaveSramData(void);

void ExitFunction()
{
   if (GUIOn2 == 0)
   {
      _asm
      {
         pushad
         call SaveSramData
         popad
      }
   }
   IsActivated = 0;
   CheckScreenSaver();
   ReleaseDirectInput();
   ReleaseDirectSound();
   ReleaseDirectDraw();
   timeEndPeriod(1);
   DestroyWindow(hMainWindow);
}

LRESULT CALLBACK Main_Proc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
   static bool shiftpr;
   bool accept;
   int vkeyval;
   short zDelta;

	switch (uMsg)
   {
#ifdef ZSNES_137N
      case WM_APP + 137:
         if (testGuiMouse) {
            testMouseX = min(255, (int)LOWORD(lParam));
            testMouseY = min(223, (int)HIWORD(lParam));
            testLeftButton = wParam == 1;
         }
         return 0;
#endif
      case WM_SYSKEYDOWN:
         KeyMsg(wParam, lParam, true);
         return 0;
      case WM_SYSKEYUP:
         KeyMsg(wParam, lParam, false);
         return 0;
      case WM_SYSCHAR:
         return 0;
      case WM_LBUTTONDOWN: msgButtons |= 1; break;
      case WM_LBUTTONUP: msgButtons &= ~1; break;
      case WM_RBUTTONDOWN: msgButtons |= 2; break;
      case WM_RBUTTONUP: msgButtons &= ~2; break;
      case WM_MBUTTONDOWN: msgButtons |= 4; break;
      case WM_MBUTTONUP: msgButtons &= ~4; break;
      case WM_SETCURSOR:
         if (mouseAcq && LOWORD(lParam) == HTCLIENT) { SetCursor(NULL); return TRUE; }
         return DefWindowProc(hWnd,uMsg,wParam,lParam);
      case WM_QUERYNEWPALETTE:
      {
         HDC dc = GetDC(hWnd);
         RealizeOurPalette(dc, false);
         ReleaseDC(hWnd, dc);
         return TRUE;
      }
      case WM_PALETTECHANGED:
         if ((HWND)wParam != hWnd)
         {
            HDC dc = GetDC(hWnd);
            RealizeOurPalette(dc, true);
            ReleaseDC(hWnd, dc);
         }
         break;
      case WM_KEYDOWN:        // sent when user presses a key
         KeyMsg(wParam, lParam, true);
#ifdef ZSNES_138N
         if (testGuiMouse && !GUIOn2 && wParam == VK_ESCAPE) {
            testEscapeDown = true;
            return 0;
         }
#endif
         if (!((CurKeyPos+1==CurKeyReadPos) || ((CurKeyPos+1==16)
            && (CurKeyReadPos==0)))){
            accept=false;

            if (wParam==16)
              shiftpr=true;
            if (((wParam>='A') && (wParam<='Z')) ||
                ((wParam>='a') && (wParam<='z')) || (wParam==27) ||
                (wParam==32) || (wParam==8) || (wParam==13) || (wParam==9)) {
              accept=true; vkeyval=wParam;
            }
            if ((wParam>='0') && (wParam<='9')) {
              accept=true; vkeyval=wParam;
              if (shiftpr) {
                switch (wParam) {
                  case '1': vkeyval='!'; break;
                  case '2': vkeyval='@'; break;
                  case '3': vkeyval='#'; break;
                  case '4': vkeyval='$'; break;
                  case '5': vkeyval='%'; break;
                  case '6': vkeyval='^'; break;
                  case '7': vkeyval='&'; break;
                  case '8': vkeyval='*'; break;
                  case '9': vkeyval='('; break;
                  case '0': vkeyval=')'; break;
                }
              }
            }
            if ((wParam>=VK_NUMPAD0) && (wParam<=VK_NUMPAD9)) {
              accept=true; vkeyval=wParam-VK_NUMPAD0+'0';
            }
            if (!shiftpr){
              switch (wParam) {
                case 189: vkeyval='-'; accept=true; break;
                case 187: vkeyval='='; accept=true; break;
                case 219: vkeyval='['; accept=true; break;
                case 221: vkeyval=']'; accept=true; break;
                case 186: vkeyval=';'; accept=true; break;
                case 222: vkeyval=39; accept=true; break;
                case 188: vkeyval=','; accept=true; break;
                case 190: vkeyval='.'; accept=true; break;
                case 191: vkeyval='/'; accept=true; break;
                case 192: vkeyval='`'; accept=true; break;
                case 220: vkeyval=92; accept=true; break;
              }
            } else {
              switch (wParam) {
                case 189: vkeyval='_'; accept=true; break;
                case 187: vkeyval='+'; accept=true; break;
                case 219: vkeyval='{'; accept=true; break;
                case 221: vkeyval='}'; accept=true; break;
                case 186: vkeyval=':'; accept=true; break;
                case 222: vkeyval='"'; accept=true; break;
                case 188: vkeyval='<'; accept=true; break;
                case 190: vkeyval='>'; accept=true; break;
                case 191: vkeyval='?'; accept=true; break;
                case 192: vkeyval='~'; accept=true; break;
                case 220: vkeyval='|'; accept=true; break;
              }
            }
            switch (wParam) {
              case 33: vkeyval=256+73; accept=true; break;
              case 38: vkeyval=256+72; accept=true; break;
              case 36: vkeyval=256+71; accept=true; break;
              case 39: vkeyval=256+77; accept=true; break;
              case 12: vkeyval=256+76; accept=true; break;
              case 37: vkeyval=256+75; accept=true; break;
              case 34: vkeyval=256+81; accept=true; break;
              case 40: vkeyval=256+80; accept=true; break;
              case 35: vkeyval=256+79; accept=true; break;
              case 107: vkeyval='+'; accept=true; break;
              case 109: vkeyval='-'; accept=true; break;
              case 106: vkeyval='*'; accept=true; break;
              case 111: vkeyval='/'; accept=true; break;
              case 110: vkeyval='.'; accept=true; break;
            }
            if (accept){
              KeyBuffer[CurKeyPos]=vkeyval;
              CurKeyPos++;
              if (CurKeyPos==16) CurKeyPos=0;
            }
         }
         break;
      case WM_KEYUP:          // sent when user releases a key
         KeyMsg(wParam, lParam, false);
#ifdef ZSNES_138N
         if (testGuiMouse && wParam == VK_ESCAPE) testEscapeDown = false;
#endif
         if (wParam==16)
            shiftpr=false;
         break;
      case WM_MOUSEMOVE:
         MouseAcquire();
         break;
      case WM_MOVE:
         break;
      case WM_PAINT:
      {
         PAINTSTRUCT ps;
         BeginPaint(hWnd, &ps);
         EndPaint(hWnd, &ps);
         PresentFrame();
         break;
      }
      case WM_ACTIVATE: 
         if (LOWORD(wParam) != WA_INACTIVE)
         {
            IsActivated = 1;
            if (FirstActivate == 0) initwinvideo(); 
            InputAcquire();
            if (FirstActivate == 1) FirstActivate = 0;
            CheckPriority();
            CheckScreenSaver();
         }
         if (LOWORD(wParam) == WA_INACTIVE)
         {
            IsActivated = 0;
            InputDeAcquire();
            if (GUIOn2 == 1) SetPriorityClass(GetCurrentProcess(), KeepNetplayRunning() ? NORMAL_PRIORITY_CLASS : IDLE_PRIORITY_CLASS);
            CheckScreenSaver();
         }
         break;
      case WM_SETFOCUS:
         if (FullScreen == 0) ShowWindow(hMainWindow, SW_SHOWNORMAL);
         CheckPriority();
         CheckScreenSaver();
         InputAcquire();
         break;
      case WM_KILLFOCUS:
         InputDeAcquire();
         IsActivated = 0;
         if (GUIOn2 == 1) SetPriorityClass(GetCurrentProcess(), KeepNetplayRunning() ? NORMAL_PRIORITY_CLASS : IDLE_PRIORITY_CLASS);
         CheckScreenSaver();
         break;
      case WM_DESTROY:
         break;
      case WM_CLOSE:
         break;
      default:
         return DefWindowProc(hWnd,uMsg,wParam,lParam);
   }
	return 0;
}

int RegisterWinClass(void)
{
#ifndef ZSNES_136N
   if (AllowMultipleInst == 0)
   {
      HWND hFindWindow;
      hFindWindow = FindWindow("ZSNESWIN", NULL);

      if (hFindWindow != NULL)
      {
         ShowWindow(hFindWindow, SW_SHOWNORMAL);
         SetForegroundWindow(hFindWindow);
         DosExit();
      }
   }

#endif
   WNDCLASS wcl;

   wcl.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW | CS_NOCLOSE;
   wcl.cbClsExtra	= 0;
   wcl.cbWndExtra = 0;
   wcl.hIcon = LoadIcon(NULL,"ZSNESW.ICO");
   wcl.hCursor = NULL;
   wcl.hInstance = hInst;
   wcl.lpfnWndProc = (WNDPROC)Main_Proc;
   wcl.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
   wcl.lpszMenuName = NULL;
   wcl.lpszClassName = "ZSNESWIN";

   if (RegisterClass(&wcl) == 0) return FALSE;

   return TRUE;
}

// (sound.inc, input.inc and video.inc hold the sound, input and video code)

void ReleaseDirectInput()
{
   MouseUnacquire();
}

void ReleaseDirectDraw()
{
   ReleaseVideo();
}

bool InitInput()
{
   InitJoysticks();
   InputAcquire();
   return TRUE;
}

void TestJoy()
{
}

extern "C" DWORD converta;
extern "C" unsigned int BitConv32Ptr;

int InitDirectDraw()
{
   unsigned int color32,*table;
   int i;

   table=(unsigned int *)BitConv32Ptr;
   if (table)
   {
      for(i=0;i<65536;i++)
      {
         color32=((i&0xF800)<<8)+
                 ((i&0x07E0)<<5)+
                 ((i&0x001F)<<3)+0xFF000000;
         table[i]=color32;
      }
   }

   if (!hMainWindow)
   {
      exit(1);
   }

   ReleaseDirectDraw();

   GetClientRect(hMainWindow, &rcWindow);
   ClientToScreen(hMainWindow, ( LPPOINT )&rcWindow);
   ClientToScreen(hMainWindow, ( LPPOINT )&rcWindow + 1);

   VideoSetup();
   // The frame buffer is always 16-bit RGB565, whatever the display is.
   BitDepth=16;
   GBitMask=0x07E0;
   converta=0;

   surfMemSize = SurfaceX * SurfaceY * 2;
   surfMem = (BYTE *)calloc(1, surfMemSize + 64);
   if (!surfMem)
   {
      MessageBox(NULL, "Out of memory for the video frame.", "ZSNES", MB_ICONERROR);
      return FALSE;
   }
   SurfBuf = surfMem;
   return TRUE;
}

DWORD LockSurface()
{
   if (surfMem == NULL) return(0);
   SurfBuf = surfMem;
   return(SurfaceX * 2);
}

void UnlockSurface()
{
   DrawScreen();
}

extern "C" {

void WinUpdateDevices();

DWORD NeedBuffer=1;
short Buffer[1800*2];
int Running=0;

unsigned char Noise[]={ 27,232,234,138,187,246,176,81,25,241,1,127,154,190,195,103,231,165,220,238,
232,189,57,201,123,75,63,143,145,159,13,236,191,142,56,164,222,80,88,13,
148,118,162,212,157,146,176,0,241,88,244,238,51,235,149,50,77,212,186,241,
88,32,23,206,1,24,48,244,248,210,253,77,19,100,83,222,108,68,11,58,
152,161,223,245,4,105,3,82,15,130,171,242,141,2,172,218,152,97,223,157,
93,75,83,238,104,238,131,70,22,252,180,82,110,123,106,133,183,209,48,230,
157,205,27,21,107,63,85,164};

   int X, Y;
   DWORD Temp1;
	MSG msg;
   DWORD SurfBufD;
   int count, x,count2;
	int i;
	short *Sound;
	DWORD CurrentPos;
	DWORD WritePos;
   DWORD SoundBufD;
   DWORD SoundBufD2;

DWORD T60HZEnabled=0;
DWORD T36HZEnabled=0;

extern unsigned int pressed;
extern unsigned char romispal;
void Start60HZ(void)
{
   update_ticks_pc2 = UPDATE_TICKS_UDP * freq / 1000;

   if (romispal==1)
   {
      update_ticks_pc = UPDATE_TICKS_GAMEPAL * freq / 1000;
   }
   else
   {
      update_ticks_pc = UPDATE_TICKS_GAME * freq / 1000;
   }

   if (AltTimer == 0)
   {
      QueryPerformanceCounter((LARGE_INTEGER*)&start);
      QueryPerformanceCounter((LARGE_INTEGER*)&start2);
   }
   else
   {
      start = timeGetTime();
      start2 = timeGetTime();
   }

   T36HZEnabled=0;
   T60HZEnabled=1;
}

void Stop60HZ(void)
{
   T60HZEnabled=0;
}

void Start36HZ(void)
{
   update_ticks_pc2 = UPDATE_TICKS_UDP * freq / 1000;
   update_ticks_pc = UPDATE_TICKS_GUI * freq / 1000;

   if (AltTimer == 0)
   {
      QueryPerformanceCounter((LARGE_INTEGER*)&start);
      QueryPerformanceCounter((LARGE_INTEGER*)&start2);
   }
   else
   {
      start = timeGetTime();
      start2 = timeGetTime();
   }

   T60HZEnabled=0;
   T36HZEnabled=1;
}

void Stop36HZ(void)
{
   T36HZEnabled=0;
}

char WinMessage[256];
extern unsigned char cvidmode;
DWORD FirstVid=1;
DWORD FirstFull=1;
DWORD SMode=0;
DWORD DSMode=0;
extern BYTE GUIWFVID[];
extern BYTE GUISMODE[];
extern BYTE GUIDSMODE[];
extern unsigned short resolutn;
void clearwin();

#ifdef ZSNES_136N
#ifdef ZSNES_137N
#ifdef ZSNES_138N
#define CLIENT_RELEASE "1.38N"
#else
#define CLIENT_RELEASE "1.37N"
#endif
char WinName[64]="ZSNES " CLIENT_RELEASE;
extern "C" int SeasonalFlags(void);
extern "C" int UpdateSeasonalTitle(void)
{
   int flags = SeasonalFlags();
   strcpy(WinName, (flags & 2) ? "ZSENES " CLIENT_RELEASE " - April Fools!" : "ZSNES " CLIENT_RELEASE);
   if (hMainWindow) SetWindowTextA(hMainWindow, WinName);
   return flags;
}
#else
char WinName[]="ZSNES 1.36N";
#endif
#else
char WinName[]={"ZSNESW\0"};
#endif

void initwinvideo(void)
{
   { static int n; if (n < 40) { ++n; W32sTrace("initwinvideo: mode %d (current %ld), moving %lu", cvidmode, (long)CurMode, Moving); } }
   RECT zwindowrect;
   WINDOWPLACEMENT wndpl;
   RECT rc1, swrect;
   DWORD newmode=0;

   if (CurMode!=cvidmode)
   {
      CurMode=cvidmode;
      newmode=1;
      SurfaceX=256;
      SurfaceY=240;
      X=0;
      Y=0;
      FullScreen=GUIWFVID[cvidmode];
      SMode=GUISMODE[cvidmode];
      DSMode=GUIDSMODE[cvidmode];

#ifdef ZSNES_137N
      integerMode = cvidmode >= 33 ? &IntegerModeTable[cvidmode - 33] : NULL;
      if (integerMode) {
         WindowWidth = integerMode->width;
         WindowHeight = integerMode->height;
         if (integerMode->fullscreen) {
            WindowWidth = GetSystemMetrics(SM_CXSCREEN);
            WindowHeight = GetSystemMetrics(SM_CYSCREEN);
         } else if (integerMode->scale && resolutn == 239) {
            WindowHeight = 239 * integerMode->scale;
         }
         SurfaceX = WindowWidth;
         SurfaceY = WindowHeight;
         PrevRes = resolutn;
      } else
#endif
      switch (cvidmode)
      {
      case 0:
         WindowWidth=256;
         WindowHeight=224;
         break;
      case 1:
         WindowWidth=640;
         WindowHeight=480;
         SurfaceX=320;
         SurfaceY=240;
         break;
      case 2:
         WindowWidth=512;
         WindowHeight=448;
         break;
      case 3:
         WindowWidth=512;
         WindowHeight=448;
         SurfaceX=512;
         SurfaceY=480;
         break;
      case 4:
         WindowWidth=640;
         WindowHeight=480;
         break;
      case 5:
         WindowWidth=640;
         WindowHeight=480;
         SurfaceX=512;
         SurfaceY=448;
         break;
      case 6:
         WindowWidth=640;
         WindowHeight=480;
         SurfaceX=640;
         SurfaceY=480;
         break;
      case 7:
         WindowWidth=640;
         WindowHeight=480;
         SurfaceX=512;
         SurfaceY=448;
         break;
      case 8:
         WindowWidth=640;
         WindowHeight=480;
         break;
      case 9:
         WindowWidth=768;
         WindowHeight=672;
         break;
      case 10:
         WindowWidth=768;
         WindowHeight=672;
         SurfaceX=512;
         SurfaceY=480;
         break;
      case 11:
         WindowWidth=800;
         WindowHeight=600;
         break;
      case 12:
         WindowWidth=800;
         WindowHeight=600;
         SurfaceX=512;
         SurfaceY=448;
         break;
      case 13:
         WindowWidth=800;
         WindowHeight=600;
         break;
      case 14:
         WindowWidth=800;
         WindowHeight=600;
         SurfaceX=640;
         SurfaceY=480;
         break;
      case 15:
         WindowWidth=800;
         WindowHeight=600;
         SurfaceX=512;
         SurfaceY=448;
         break;
      case 16:
         WindowWidth=1024;
         WindowHeight=768;
         break;
      case 17:
         WindowWidth=1024;
         WindowHeight=768;
         SurfaceX=512;
         SurfaceY=448;
         break;
      case 18:
         WindowWidth=1024;
         WindowHeight=768;
         break;
      case 19:
         WindowWidth=1024;
         WindowHeight=768;
         SurfaceX=640;
         SurfaceY=480;
         break;
      case 20:
         WindowWidth=1024;
         WindowHeight=768;
         SurfaceX=512;
         SurfaceY=448;
         break;
      case 21:
         WindowWidth=1024;
         WindowHeight=896;
         break;
      case 22:
         WindowWidth=1024;
         WindowHeight=896;
         SurfaceX=512;
         SurfaceY=480;
         break;
      case 23:
         WindowWidth=1280;
         WindowHeight=960;
         break;
      case 24:
         WindowWidth=1280;
         WindowHeight=960;
         SurfaceX=512;
         SurfaceY=448;
         break;
      case 25:
         WindowWidth=1280;
         WindowHeight=960;
         break;
      case 26:
         WindowWidth=1280;
         WindowHeight=960;
         SurfaceX=640;
         SurfaceY=480;
         break;
      case 27:
         WindowWidth=1280;
         WindowHeight=960;
         SurfaceX=512;
         SurfaceY=448;
         break;
      case 28:
         WindowWidth=1280;
         WindowHeight=1024;
         break;
      case 29:
         WindowWidth=1280;
         WindowHeight=1024;
         SurfaceX=512;
         SurfaceY=448;
         break;
      case 30:
         WindowWidth=1280;
         WindowHeight=1024;
         break;
      case 31:
         WindowWidth=1280;
         WindowHeight=1024;
         SurfaceX=640;
         SurfaceY=480;
         break;
      case 32:
         WindowWidth=1280;
         WindowHeight=1024;
         SurfaceX=512;
         SurfaceY=448;
         break;
      default:
         WindowWidth=256;
         WindowHeight=224;
         break;
      }

#ifdef ZSNES_137N
      // Reserve room for both normal and overscan doubled frames.
      if (!integerMode && !FullScreen && SurfaceX == 512) SurfaceY = 480;
#endif
      if (FullScreen == 1)
      {
         // No mode change on Win32s: cover the screen in its current mode.
         WindowWidth = GetSystemMetrics(SM_CXSCREEN);
         WindowHeight = GetSystemMetrics(SM_CYSCREEN);
      }
      BlitArea.top = 0;
      BlitArea.left = 0;
      BlitArea.right = SurfaceX;


     if (FullScreen == 0)
     {
        if (SurfaceX == 256) BlitArea.bottom = (SurfaceY/240)*resolutn;
        if (SurfaceX == 512)
        {
           BlitArea.bottom = (SurfaceY/240)*resolutn;
           if (DSMode == 1) BlitArea.bottom = SurfaceY;
        }
     }
     else
     {
        if (SMode == 1)
           BlitArea.bottom = (SurfaceY/240)*resolutn;
        else
           BlitArea.bottom = SurfaceY;
     }

#ifdef ZSNES_137N
     if (integerMode) BlitArea.bottom = SurfaceY;
#endif
     if (PrevRes == 0) PrevRes = resolutn;

   }

   if (((PrevStereoSound!=StereoSound)||(PrevSoundQuality!=SoundQuality))&&FirstSound!=1)
      ReInitSound();

   if (!FirstVid)
   {   
      if (X<0)X=0;
      if (X>(GetSystemMetrics(SM_CXSCREEN) - WindowWidth)) X=(GetSystemMetrics(SM_CXSCREEN) - WindowWidth);
      if (Y<0)Y=0;
      if (Y>(GetSystemMetrics(SM_CYSCREEN) - WindowHeight)) Y=(GetSystemMetrics(SM_CYSCREEN) - WindowHeight);

      if (FullScreen==1) {X=0; Y=0;}

      if (FullScreen==0 && newmode == 1) { X = MainWindowX; Y = MainWindowY; }
         else if (FullScreen==0) { MainWindowX = X; MainWindowY = Y; }

      MoveWindow(hMainWindow, X, Y, WindowWidth, WindowHeight, TRUE);
      if (FullScreen == 1 && !W32S_IS_WIN32S()) SetWindowPos(hMainWindow, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
      else CheckAlwaysOnTop();

      wndpl.length = sizeof(wndpl);
      GetWindowPlacement(hMainWindow, &wndpl);
      SetRect(&rc1, 0, 0, WindowWidth, WindowHeight);

      AdjustWindowRectEx(&rc1,GetWindowLong(hMainWindow, GWL_STYLE),
      GetMenu(hMainWindow) != NULL, GetWindowLong(hMainWindow, GWL_EXSTYLE)); 

      GetClientRect(hMainWindow, &rcWindow);
      ClientToScreen(hMainWindow, (LPPOINT) &rcWindow);
      ClientToScreen(hMainWindow, (LPPOINT) &rcWindow + 1);
   }
   else
   {
      atexit(ExitFunction);

      AltTimer = 0;
      timeBeginPeriod(1);

      if (AltTimer == 0)
      {
         if (!QueryPerformanceFrequency((LARGE_INTEGER*)&freq)) return;
      }
      else
      {
         freq = CLOCKS_PER_SEC;
      }

      if (!RegisterWinClass())
      { 
          exit(1);
      }
#ifdef ZSNES_137N
      X=max(0, (GetSystemMetrics(SM_CXSCREEN) - (int)WindowWidth) / 2);
      Y=max(0, (GetSystemMetrics(SM_CYSCREEN) - (int)WindowHeight) / 2);
#else
      X=(GetSystemMetrics(SM_CXSCREEN) - WindowWidth) / 2;
      Y=(GetSystemMetrics(SM_CYSCREEN) - WindowHeight) / 2;
#endif

      if (FullScreen==1) {X=0; Y=0;}

      if (hMainWindow) 
      {
         CloseWindow(hMainWindow);
      }

      if (SaveMainWindowPos == 1 && MainWindowX != -1 && FullScreen == 0) { X = MainWindowX; Y = MainWindowY; }

#ifdef ZSNES_137N
      testGuiMouse = getenv("ZSNES_TEST_GUI_MOUSE") != NULL;
      UpdateSeasonalTitle();
#endif
      hMainWindow = CreateWindow( "ZSNESWIN", WinName, WS_VISIBLE|WS_POPUP,X,Y,  //WS_OVERLAPPED "ZSNESWIN"
                                 WindowWidth,WindowHeight,NULL,NULL,hInst,NULL);

      CheckPriority();
      CheckAlwaysOnTop();
      CheckScreenSaver();

      if (!hMainWindow)
      { 
         return;
      }

      ShowWindow(hMainWindow, SW_SHOWNORMAL);
#ifndef ZSNES_136N
      SetWindowText(hMainWindow,"ZSNESWIN");
#endif
      InitInput();
      InitSound();
      TestJoy();
   }

   if (FirstVid == 1)
   {
      FirstVid = 0;
      InitDirectDraw();
      clearwin();
      return;
   }

   if (Moving == 1) return;

   if (newmode == 1)
   {
      ReleaseDirectDraw();
      InitDirectDraw();
      clearwin();
      return;
   }

}

extern unsigned int vidbuffer;
extern void SoundProcess();
extern int DSPBuffer;
int * DSPBuffer1;
DWORD ScreenPtr;
DWORD ScreenPtr2;
extern void GUI36hzcall(void);
extern void Game60hzcall(void);
extern int packettimeleft[256];
extern int PacketCounter;
extern int CounterA;
extern int CounterB;

void CheckTimers(void)
{
   if (AltTimer == 0) QueryPerformanceCounter((LARGE_INTEGER*)&end2);
      else end2 = timeGetTime();

   while ((end2 - start2) >= update_ticks_pc2)
      {
         if (CounterA>0) CounterA--;
         if (CounterB>0) CounterB--;
         if (PacketCounter){
           for (int i=0;i<256;i++){
             if (packettimeleft[i]>0)
               packettimeleft[i]--;
           }
         }
         start2 += update_ticks_pc2;
      }                                     

   if (T60HZEnabled == 1)
   {
      if (AltTimer == 0) QueryPerformanceCounter((LARGE_INTEGER*)&end);
         else end = timeGetTime();

   while ((end - start) >= update_ticks_pc)
      {
         Game60hzcall();
         start += update_ticks_pc;
      }                                     
   }

   if (T36HZEnabled == 1)
   {
      if (AltTimer == 0) QueryPerformanceCounter((LARGE_INTEGER*)&end);
         else end = timeGetTime();

   while ((end - start) >= update_ticks_pc)
      {
         GUI36hzcall();
         start += update_ticks_pc;
      }                                     
   }
}

extern unsigned char MMXSupport;
#ifdef ZSNES_138N
extern "C" int CartFastPoll(void);
extern "C" int UDPEnable;
#endif

void UpdateVFrame(void)
{
   if (GUIOn2 == 1) {
      // TCP reads and the 36 Hz lobby timer both depend on this pump.
      if (IsActivated || KeepNetplayRunning()) {
#ifdef ZSNES_138N
         /* The system's default sleep quantum can pace an otherwise full
            reliable UDP window at one cartridge block per display tick. */
         Sleep(UDPEnable && CartFastPoll() ? 0 : 1);
#else
         Sleep(1);
#endif
      }
      else WaitMessage();
   }

   int DataNeeded;
   int SPCSize=256;

   if (StereoSound==1)SPCSize=256;

   while (PeekMessage(&msg,NULL,0,0,PM_REMOVE))
   {
      TranslateMessage(&msg);
      DispatchMessage(&msg);
   }

   {
      static DWORD beat;
      DWORD now = timeGetTime();
      if (now - beat >= 5000) {
         int down = 0, k;
         for (k = 0; k < 256; ++k) if (keyDown[k]) ++down;
         W32sTrace("loop: GUI %d, active %d, input %d, keys down %d, esc %d, T60 %lu T36 %lu, net type %d, remote %lu", GUIOn2, IsActivated, InputEn, down, keyDown[1], T60HZEnabled, T36HZEnabled, CNetType, WhichRemote);
         beat = now;
      }
   }
   WinUpdateDevices();
   CheckTimers();

   if (SoundEnabled == 0) return;

   if (!hWave)
   {
      if (timeGetTime() - waveTry > 2000) OpenWave();
      if (!hWave) return;
   }
   WaveCollect();

   while (waveQueued < waveTarget)
   {
      DWORD block = (waveHead + waveQueued) % WAVE_BLOCKS;
      BYTE *dest = waveData + block * waveBlockBytes;
      DWORD chunk;
      // Bytes one 256-sample chunk becomes on the device (8-bit and mono devices take fewer).
      DWORD chunkOut = SPCSize * 2 / (waveBits == 8 ? 2 : 1) / (waveDownmix ? 2 : 1);

      for (chunk = 0; chunk < waveBlockBytes / chunkOut; chunk++)
      {
      _asm
      {
         pushad
         call SoundProcess
         popad
      }

      DSPBuffer1=(int *)&DSPBuffer;

      int buffer_ptr = (int)&Buffer[0];

      if (T36HZEnabled == 1)
         for(i=0;i<SPCSize;i++) Buffer[i]=0;
      else
         if (MMXSupport == 1)
            _asm
            {
               mov esi,DSPBuffer1
               mov edi,buffer_ptr
               mov ecx,SPCSize
               shr ecx,2
_top_mmx:
               movq mm0,[esi]
               packssdw mm0,[esi+8]
               movq [edi],mm0
               add esi,16
               add edi,8
               dec ecx
               jne _top_mmx
               emms
            }
         else
            for(i=0;i<SPCSize;i++)
            {
               Buffer[i]=DSPBuffer1[i];
               if (DSPBuffer1[i]>32767)Buffer[i]=32767;
               if (DSPBuffer1[i]<-32767)Buffer[i]=-32767;
            }

      if (waveBits == 16 && !waveDownmix)
         memcpy(dest + chunk * chunkOut, &Buffer[0], chunkOut);
      else
      {
         BYTE *out = dest + chunk * chunkOut;
         int s, step = waveDownmix ? 2 : 1;
         for (i = 0; i < SPCSize; i += step)
         {
            s = waveDownmix ? (Buffer[i] + Buffer[i + 1]) / 2 : Buffer[i];
            if (waveBits == 8) *out++ = (BYTE)((s >> 8) + 128);
            else { *(short *)out = (short)s; out += 2; }
         }
      }
      }

      if (!WaveQueue(block)) break;
   }

}

extern unsigned char curblank;
extern DWORD AddEndBytes;
extern DWORD NumBytesPerLine;
extern unsigned char * WinVidMemStart;
extern void copy640x480x16bwin(void);
extern unsigned char NGNoTransp;
extern unsigned char newengen;

void clearwin()
{
   DWORD i,j,color32;
   DWORD *SURFDW;

   Temp1=LockSurface();
   if (Temp1==0) { return; }

   SurfBufD=(DWORD) &SurfBuf[0];
   SURFDW=(DWORD *) &SurfBuf[0];

   switch (BitDepth)
   {
      case 16:
         _asm {
            push es
            mov ax,ds
            mov es,ax
            xor eax,eax
            mov edi,SurfBufD
            xor ebx,ebx
         Blank2:
            xor eax,eax
            mov ecx,SurfaceX
            rep stosw
            add edi,Temp1
            sub edi,SurfaceX
            sub edi,SurfaceX
            add ebx,1
            cmp ebx,SurfaceY
            jne Blank2
            pop es  // BUGFIX
         }
         break;
      case 32:
         _asm {
            push es
            mov ax,ds
            mov es,ax
            xor eax,eax
            mov edi,SurfBufD
            xor ebx,ebx
         Blank3:
            xor eax,eax
            mov ecx,SurfaceX
            rep stosd
            add edi,Temp1
            sub edi,SurfaceX
            sub edi,SurfaceX
            sub edi,SurfaceX
            sub edi,SurfaceX
            add ebx,1
            cmp ebx,SurfaceY
            jne Blank3
            pop es  // BUGFIX
         }
         break;
   }
   UnlockSurface();
}

#ifdef ZSNES_137N
extern "C" unsigned char NetReplayCheckVideo;
extern "C" unsigned char WinVisibleRows;
unsigned char WinVisibleRows;
// Keep the original doubled/filtered renderer in its native pixel format.
static WORD windowPixels[512 * 480];
extern "C" unsigned char antienab, scanlines, En2xSaI, FilteredGUI;
static void ExtendFilterEdges(WORD *frame, int rows)
{
    // SaI filters sample one preceding and two following pixels and lines.
    const int pitch = 288;
    for (int y = 0; y < rows; ++y) {
        WORD *line = frame + y * pitch;
        line[-1] = line[0];
        line[256] = line[257] = line[255];
    }
    WORD *first = frame - 16;
    WORD *last = first + (rows - 1)*pitch;
    memcpy(first - pitch, first, pitch*sizeof(WORD));
    memcpy(last + pitch, last, pitch*sizeof(WORD));
    memcpy(last + 2*pitch, last, pitch*sizeof(WORD));
}

static void BuildDoubledFrame(void)
{
    WinVidMemStart = (BYTE *)windowPixels;
    NumBytesPerLine = 512 * sizeof(WORD);
    AddEndBytes = 0;
    _asm {
        pushad
        call copy640x480x16bwin
        popad
    }
    const int rows = WinVisibleRows * 2;
    if (rows && antienab && !scanlines && !En2xSaI && (!GUIOn2 || FilteredGUI)) {
        // A vertical interpolation kernel has no next source line at the bottom.
        memcpy(windowPixels + (rows-1)*512, windowPixels + (rows-2)*512, 512*sizeof(WORD));
    }
}

static void CopyDoubledWindow(void)
{
    BuildDoubledFrame();
    for (int row = 0; row < WinVisibleRows * 2; ++row) {
        BYTE *dst = SurfBuf + row * Temp1;
        const WORD *src = windowPixels + row * 512;
        if (BitDepth == 16) memcpy(dst, src, 512*sizeof(WORD));
        else for (int col = 0; col < 512; ++col)
            ((DWORD *)dst)[col] = ((const DWORD *)BitConv32Ptr)[src[col]];
    }
}

// Keep the DirectDraw source and client the same size. DirectDraw only copies
// the finished frame, including its borders, and never resamples these pixels.
static bool SizeIntegerSurface()
{
    RECT r;
    if (!GetClientRect(hMainWindow, &r) || IsRectEmpty(&r) || IsIconic(hMainWindow)) return false;
    if (r.right == (LONG)SurfaceX && r.bottom == (LONG)SurfaceY && surfMem) return true;
    BYTE *replacement = (BYTE *)calloc(1, (size_t)r.right * r.bottom * 2 + 64);
    if (!replacement) return false;
    free(surfMem);
    surfMem = replacement;
    SurfBuf = replacement;
    SurfaceX = r.right;
    SurfaceY = r.bottom;
    surfMemSize = SurfaceX * SurfaceY * 2;
    BlitArea = r;
    return true;
}

extern "C++" {
template <typename Pixel>
static void CopyIntegerFrame(int scale, const WORD *source, int sourcePitch, int repeat)
{
    const int width = SurfaceX, height = SurfaceY;
    const int pictureW = 256 * scale, pictureH = resolutn * scale;
    const int left = (width - pictureW) / 2, top = (height - pictureH) / 2;
    const int firstX = max(0, left), endX = min(width, left + pictureW);
    const DWORD *colors = (const DWORD *)BitConv32Ptr;
    for (int y = 0; y < height; ++y) {
        Pixel *row = (Pixel *)(SurfBuf + y * Temp1);
        if (y < top || y >= top + pictureH) {
            memset(row, 0, width * sizeof(Pixel));
        } else if (y && (y - top) % repeat) {
            memcpy(row, SurfBuf + (y-1)*Temp1, width * sizeof(Pixel));
        } else {
            memset(row, 0, firstX * sizeof(Pixel));
            const WORD *line = source + ((y - top) / repeat) * sourcePitch;
            for (int x = firstX; x < endX;) {
                int i = (x-left) / repeat;
                int next = min(endX, left + (i+1)*repeat);
                Pixel value = (Pixel)(sizeof(Pixel) == 2 ? line[i] : colors[line[i]]);
                do { row[x++] = value; } while (x < next);
            }
            memset(row + endX, 0, (width - endX) * sizeof(Pixel));
        }
    }
}

} // C++ linkage for the two pixel formats

static void RenderIntegerFrame()
{
    int scale = min((int)SurfaceX / 256, (int)SurfaceY / resolutn);
    if (scale < 1) scale = 1; // Center and clip a client smaller than one SNES frame.
    int repeat = scale, pitch = 288;
    const WORD *source = (const WORD *)ScreenPtr;
    if (!(scale & 1)) {
        WinVisibleRows = (unsigned char)resolutn;
        if (En2xSaI) ExtendFilterEdges((WORD *)ScreenPtr, WinVisibleRows);
        BuildDoubledFrame();
        source = windowPixels;
        pitch = 512;
        repeat = scale / 2;
    }
    if (BitDepth == 16) CopyIntegerFrame<WORD>(scale, source, pitch, repeat);
    else CopyIntegerFrame<DWORD>(scale, source, pitch, repeat);
}

static void CopyNativeSurface(void)
{
    const int left = (SurfaceX - 256) / 2;
    const int top = SurfaceX == 320 ? (SurfaceY - resolutn) / 2 : 0;
    const int pixelSize = BitDepth / 8;
    for (int row = 0; row < SurfaceY; ++row) {
        unsigned char *dst = SurfBuf + row * Temp1;
        const int sourceRow = row - top;
        if (sourceRow < 0 || sourceRow >= resolutn) {
            memset(dst, 0, SurfaceX * pixelSize);
            continue;
        }
        const WORD *src = (const WORD *)ScreenPtr + sourceRow * 288;
        memset(dst, 0, left * pixelSize);
        dst += left * pixelSize;
        if (BitDepth == 16) memcpy(dst, src, 512);
        else for (int col = 0; col < 256; ++col)
            ((DWORD *)dst)[col] = ((const DWORD *)BitConv32Ptr)[src[col]];
        memset(dst + 256 * pixelSize, 0, left * pixelSize);
    }
}
#endif

void drawscreenwin(void)
{
   DWORD i,j,color32;
   DWORD *SURFDW;

   NGNoTransp = 0;              // Set this value to 1 within the appropriate
                                // video mode if you want to add a custom
                                // transparency routine or hardware
                                // transparency.  This only works if
                                // the value of newengen is equal to 1.
                                // (see ProcessTransparencies in newgfx16.asm
                                //  for ZSNES' current transparency code)

   UpdateVFrame();
   if (curblank!=0) return;

#ifdef ZSNES_137N
   if (integerMode && resolutn != 224 && resolutn != 239) return;
   if (!FullScreen && (resolutn == 224 || resolutn == 239)) {
      if (PrevRes && PrevRes != resolutn && !SMode && !DSMode && (!integerMode || integerMode->scale)) {
         RECT client;
         GetClientRect(hMainWindow, &client);
         WindowWidth = client.right;
         WindowHeight = MulDiv(client.bottom, resolutn, PrevRes);
         SetWindowPos(hMainWindow, NULL, 0, 0, WindowWidth, WindowHeight,
                      SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
      }
      PrevRes = resolutn;
      if (!integerMode) BlitArea.bottom = (SurfaceX == 512 ? 2 : 1) * resolutn;
   }
   if (integerMode && !SizeIntegerSurface()) return;
#endif
   if (!(Temp1 = LockSurface()))
   { 
      return;
   }

   ScreenPtr=vidbuffer;
   ScreenPtr+=16*2+32*2+256*2;

#ifndef ZSNES_137N
   if (resolutn == 224 && FullScreen == 0 && PrevRes != resolutn)
   {
      BlitArea.bottom = (SurfaceY/240)*224;
      if (SurfaceX == 512 && DSMode == 1) BlitArea.bottom = SurfaceY;
      if ((SurfaceX == 256 || SurfaceX == 512) && (SMode == 0 && DSMode == 0)) WindowHeight = (WindowHeight/239)*224;
      initwinvideo();
      PrevRes = resolutn;
   }

   if (resolutn == 239 && FullScreen == 0 && PrevRes != resolutn)
   {
      BlitArea.bottom = (SurfaceY/240)*239;
      if (SurfaceX == 512 && DSMode == 1) BlitArea.bottom = SurfaceY;
      if ((SurfaceX == 256 || SurfaceX == 512) && (SMode == 0 && DSMode == 0)) WindowHeight = (WindowHeight/224)*239;
      initwinvideo();
      PrevRes = resolutn;
   }
#endif

   SurfBufD=(DWORD) &SurfBuf[0];
   SURFDW=(DWORD *) &SurfBuf[0];

#ifdef ZSNES_137N
   WinVisibleRows = (unsigned char)(resolutn < SurfaceY/2 ? resolutn : SurfaceY/2);
   if (integerMode) {
      RenderIntegerFrame();
      UnlockSurface();
      return;
   }
   if (En2xSaI && SurfaceX >= 512 && WinVisibleRows)
      ExtendFilterEdges((WORD *)ScreenPtr, WinVisibleRows);
   if ((SurfaceX == 256 || SurfaceX == 320) && SurfaceY == 240 && (BitDepth == 16 || BitDepth == 32)) {
      CopyNativeSurface();
   } else
#endif
   if (SurfaceX == 256 && SurfaceY == 240)
   {
      switch (BitDepth)
      {
         case 16:
             if (MMXSupport == 1) {
                  _asm {
                     push es
                     mov ax,ds
                     mov es,ax
                     xor eax,eax
                     mov esi,ScreenPtr
                     mov edi,SurfBufD
                     movsx edx,resolutn
                     sub edx,2
                  Copying3:
                     mov ecx,32
                  CopyLoop:
                     movq mm0,[esi]
                     movq mm1,[esi+8]
                     movq [edi],mm0
                     movq [edi+8],mm1
                     add esi,16
                     add edi,16
                     dec ecx
                     jnz CopyLoop
                     inc eax            
                     add edi,Temp1
                     sub edi,512
                     sub esi,512
                     add esi,576
                     cmp eax,edx
                     jne Copying3
                     xor eax,eax
                     mov ecx,128
                     rep stosd
                     pop es
                     emms
                  }
             } else {
                  _asm {
                     push es
                     mov ax,ds
                     mov es,ax
                     xor eax,eax
                     mov esi,ScreenPtr
                     mov edi,SurfBufD
                     movsx edx,resolutn
                     sub edx,2
                  Copying:
                     mov ecx,128
                     rep movsd
                     inc eax            
                     add edi,Temp1
                     sub edi,512
                     sub esi,512
                     add esi,576
                     cmp eax,239
                     jne Copying
                     xor eax,edx
                     mov ecx,128
                     rep stosd
                     pop es
                  }
            }
            break;
      case 32:
                  _asm {
                     push es
                     mov ax,ds
                     mov es,ax
                     xor eax,eax
                     mov ebx,BitConv32Ptr
                     mov esi,ScreenPtr
                     mov edi,SurfBufD
                  Copying32b:
                     mov ecx,256
                     push eax
                     xor eax,eax
                  CopyLoop32b:
                     mov ax,[esi]
                     add esi,2
                     mov edx,[ebx+eax*4]
                     mov [edi],edx
                     add edi,4
                     dec ecx
                     jnz CopyLoop32b
                     pop eax
                     inc eax
                     add edi,Temp1
                     sub edi,1024
                     sub esi,512
                     add esi,576
                     cmp eax,239
                     jne Copying32b
                     pop es
                  }

            SURFDW=(DWORD *) &SurfBuf[(resolutn-1)*Temp1];
            color32=0x7F000000;
            
               for(i=0;i<256;i++)
               {
                  SURFDW[i]=color32;
               }

            SURFDW=(DWORD *) &SurfBuf[resolutn*Temp1];
            color32=0x7F000000;
         
               for(i=0;i<256;i++)
               {
                  SURFDW[i]=color32;
               }         
            break;
      case 24:
            MessageBox (NULL, "Sorry.  ZSNESw does not work in windowed 24 bit color modes. \nClick 'OK' to switch to a full screen mode.", "DDRAW Error" , MB_ICONERROR );
            cvidmode=3;
            initwinvideo();
            Sleep(1000);
            drawscreenwin();
            break;
      default:
            UnlockSurface();
            MessageBox (NULL, "Mode only available in 16 and 32 bit color", "DDRAW Error" , MB_ICONERROR );
            cvidmode=2;
            initwinvideo();
            Sleep(1000);
            drawscreenwin();
            break;
      }
   }

   if (SurfaceX == 320 && SurfaceY == 240
#ifdef ZSNES_137N
       && BitDepth != 16 && BitDepth != 32
#endif
      )
   {
      switch (BitDepth)
      {
         case 16:
             if (MMXSupport == 1) {
                  _asm {
                     push es
                     mov ax,ds
                     mov es,ax
                     xor eax,eax
                     xor ebx,ebx
                     mov esi,ScreenPtr
                     mov edi,SurfBufD
                     movsx edx,resolutn
                     sub edx,2
                  Blank1MMX:
                     xor eax,eax
                     mov ecx,160
                     rep stosd
                     sub edi,640
                     add edi,Temp1
                     add ebx,1
                     cmp ebx,8
                     jne Blank1MMX
                     xor ebx,ebx
                     pxor mm0,mm0
                  Copying2MMX:
                     mov ecx,4
                  MMXLoopA:
                     movq [edi],mm0
                     movq [edi+8],mm0
                     add edi,16
                     dec ecx
                     jnz MMXLoopA
                     mov ecx,32
                  MMXLoopB:
                     movq mm1,[esi]
                     movq mm2,[esi+8]
                     movq [edi],mm1
                     movq [edi+8],mm2
                     add esi,16
                     add edi,16
                     dec ecx
                     jnz MMXLoopB
                     mov ecx,4
                  MMXLoopC:
                     movq [edi],mm0
                     movq [edi+8],mm0
                     add edi,16
                     dec ecx
                     jnz MMXLoopC
                     inc ebx
                     add edi,Temp1
                     sub edi,640
                     sub esi,512
                     add esi,576
                     cmp ebx,edx
                     jne Copying2MMX
                     xor eax,eax
                     mov ecx,128
                     rep stosd
                     pop es
                     emms
                  }
             } else {
                  _asm {
                     push es
                     mov ax,ds
                     mov es,ax
                     xor eax,eax
                     xor ebx,ebx
                     mov esi,ScreenPtr
                     mov edi,SurfBufD
                     movsx edx,resolutn
                     sub edx,2
                  Blank1:
                     xor eax,eax
                     mov ecx,160
                     rep stosd
                     sub edi,640
                     add edi,Temp1
                     add ebx,1
                     cmp ebx,8
                     jne Blank1
                     xor ebx,ebx
                  Copying2:
                     xor eax,eax
                     mov ecx,16
                     rep stosd
                     mov ecx,128
                     rep movsd
                     xor eax,eax
                     mov ecx,16
                     rep stosd
                     inc ebx
                     add edi,Temp1
                     sub edi,640
                     sub esi,512
                     add esi,576
                     cmp ebx,edx
                     jne Copying2
                     xor eax,eax
                     mov ecx,128
                     rep stosd
                     pop es
                  }
             }
            break;
      case 32:
            for(j=0;j<8;j++)
            {
               SURFDW=(DWORD *) &SurfBuf[j*Temp1];
               color32=0x7F000000;
            
               for(i=0;i<320;i++)
               {
                  SURFDW[i]=color32;
               }
            }

            for(j=8;j<(resolutn-1)+8;j++)
            {
               color32=0x7F000000;
               for(i=0;i<32;i++)
               {
                  SURFDW[i]=color32;
               }

               for(i=32;i<(256+32);i++)
               {
                  color32=(((*(WORD *)(ScreenPtr))&0xF800)<<8)+
                          (((*(WORD *)(ScreenPtr))&0x07E0)<<5)+
                          (((*(WORD *)(ScreenPtr))&0x001F)<<3)+0xFF000000;
//                  SURFDW[i]=color32;
                  ScreenPtr+=2;
               }

               color32=0x7F000000;
               for(i=(256+32);i<320;i++)
               {
                  SURFDW[i]=color32;
               }

               ScreenPtr=ScreenPtr+576-512;
               SURFDW=(DWORD *) &SurfBuf[(j)*Temp1];
            }
   
            for(j=((resolutn-1)+8);j<240;j++)
            {
               SURFDW=(DWORD *) &SurfBuf[j*Temp1];

               color32=0x7F000000;
               for(i=0;i<320;i++)
               {
                  SURFDW[i]=color32;
               }
            }
            break;
      default:
            UnlockSurface();
            MessageBox (NULL, "Mode only available in 16 and 32 bit color", "DDRAW Error" , MB_ICONERROR );
            cvidmode=2;
            initwinvideo();
            Sleep(1000);
            drawscreenwin();
            break;
      }
   }

#ifdef ZSNES_137N
   if (!FullScreen && SurfaceX == 512 && (BitDepth == 16 || BitDepth == 32)) {
      CopyDoubledWindow();
   } else
#endif
   if (SurfaceX==512 && (SurfaceY==448 || SurfaceY==480))
   {
      switch (BitDepth)
      {
         case 16:
            AddEndBytes=Temp1-1024;
            NumBytesPerLine=Temp1;
            WinVidMemStart=&SurfBuf[0];
            _asm
            {
               pushad
               call copy640x480x16bwin
               popad
            }
            break;
         default:
            UnlockSurface();
            MessageBox (NULL, "Mode only available in 16 bit color", "DDRAW Error" , MB_ICONERROR );
            cvidmode=2;
            initwinvideo();
            Sleep(1000);
            drawscreenwin();
         }
   }

   if (SurfaceX == 640 && SurfaceY == 480)
   {
      switch (BitDepth)
      {
         case 16:
            AddEndBytes=Temp1-1024;
            NumBytesPerLine=Temp1;
#ifdef ZSNES_137N
            WinVidMemStart = &SurfBuf[((SurfaceY - 2*WinVisibleRows)/2)*Temp1 + 64*2];
#else
            WinVidMemStart=&SurfBuf[16*640*2+64*2];
#endif
            _asm
            {
               pushad
               call copy640x480x16bwin
               popad
            }
            break;
         default:
            UnlockSurface();
            MessageBox (NULL, "Mode only available in 16 bit color", "DDRAW Error" , MB_ICONERROR );
            cvidmode=2;
            initwinvideo();
            Sleep(1000);
            drawscreenwin();
         }
   }

#ifdef ZSNES_137N
   if (NetReplayCheckVideo && !GUIOn2 && SurfaceX == 256 && resolutn == 224) {
      const unsigned char *p = SurfBuf + 223 * Temp1 + 128 * (BitDepth / 8);
      const bool red = BitDepth == 16 ? (*(const WORD *)p & 0xf800) == 0xf800 :
                       BitDepth == 32 && (*(const DWORD *)p & 0xffffff) == 0xf80000;
      if (red) {
         FILE *out = fopen("scanline224.ok","wb");
         if (out) { fputs("red",out); fclose(out); NetReplayCheckVideo = 0; }
      }
   }
#endif
   UnlockSurface();
}

extern void SwitchFullScreen(void);

void WinUpdateDevices()
{
   int i;
   unsigned char * keys;
   unsigned char keys2[256];

   keys = (unsigned char *)&pressed;

#ifdef ZSNES_136N
   if (!InputEn) {
      memset(keys, 0, 256 + 5 * 32);
#ifdef ZSNES_138N
      if (testEscapeDown) keys[1] = 1;
#endif
      MouseButton = MouseButtonPressed = 0;
      return;
   }
#endif
   if (!InputEn) return;
   for (i = 0; i < 256; i++)
   {
      if (keyLatch[i] && GetTickCount() - keyLatch[i] > 150) keyLatch[i] = 0;
      keys2[i] = (keyDown[i] || keyLatch[i]) ? 0x80 : 0;
   }
#ifdef ZSNES_138N
   if (testEscapeDown) keys2[1] = 0x80;
#endif
   if (keys2[0x38] != 0 && keys2[0x3E] != 0) exit(0);
   const bool altEnter = (keys2[0xB8] || keys2[0x38]) && keys2[0x1C];
#ifdef ZSNES_137N
   static bool fullscreenKeyDown;
   if (altEnter && fullscreenKeyDown) return;
   fullscreenKeyDown = altEnter;
#endif
   if (altEnter)
   {
      _asm
      {
         pushad
         call SwitchFullScreen
         popad
      }
      return;
   }

   for(i=0; i<256; i++)
   {
      if (keys2[i] == 0) keys[i] = 0;
      if (keys2[i] != 0 && keys[i] == 0) keys[i] = 1;
   }

   keys[0] = 0;

   ReadJoysticks(keys);
}

extern BYTE snesmouse;

int GetMouseX(void)
{
#ifdef ZSNES_137N
   if (testGuiMouse && GUIOn2) return testMouseX;
#endif
   InputRead();
   MouseX += MouseMoveX;

   if (MouseX > MouseMaxX)
   {
      MouseX = MouseMaxX;

      if (TrapMouseCursor == 1)
      {
         if (fabs(MouseMoveX) > 10 && T36HZEnabled == 1 && FullScreen == 0 && MouseButtonPressed == 0)
         {
            MouseUnacquire();
            SetCursorPos(X + WindowWidth + 32, Y + (MouseY * WindowHeight / 224));
         }
      }
      else if (FullScreen == 0 && snesmouse == 0 && MouseButtonPressed == 0 && GUIOn2 == 1)
      {
         MouseUnacquire();
         SetCursorPos(X + WindowWidth + 1, Y + (MouseY * WindowHeight / 224));
      }
   }

   if (MouseX < MouseMinX)
   {
      MouseX = MouseMinX;

      if (TrapMouseCursor == 1)
      {
         if (fabs(MouseMoveX) > 10 && T36HZEnabled == 1 && FullScreen == 0 && MouseButtonPressed == 0)
         {
            MouseUnacquire();
            SetCursorPos(X - 32, Y + (MouseY * WindowHeight / 224));
         }
      }
      else if (FullScreen == 0 && snesmouse == 0 && MouseButtonPressed == 0 && GUIOn2 == 1)
      {
         MouseUnacquire();
         SetCursorPos(X - 1, Y + (MouseY * WindowHeight / 224));
      }
   }
   return((int) MouseX);
}

int GetMouseY(void)
{
#ifdef ZSNES_137N
   if (testGuiMouse && GUIOn2) return testMouseY;
#endif
   MouseY += MouseMoveY;

   if (MouseY > MouseMaxY)
   {
      MouseY = MouseMaxY;

      if (TrapMouseCursor == 1)
      {
         if (fabs(MouseMoveY) > 10 && T36HZEnabled == 1 && FullScreen == 0 && MouseButtonPressed == 0)
         {
            MouseUnacquire();
            SetCursorPos(X+(MouseX * WindowWidth / 256), Y + WindowHeight + 32);
         }
      }
      else if (FullScreen == 0 && snesmouse == 0 && MouseButtonPressed == 0 && GUIOn2 == 1)
      {
         MouseUnacquire();
         SetCursorPos(X+(MouseX * WindowWidth / 256), Y + WindowHeight + 1);
      }
   }

   if (MouseY < MouseMinY)
   {
      MouseY = MouseMinY;

      if (TrapMouseCursor == 1)
      {
         if (fabs(MouseMoveY) > 10 && T36HZEnabled == 1 && FullScreen == 0 && MouseButtonPressed == 0)
         {
            MouseUnacquire();
            SetCursorPos(X + (MouseX * WindowWidth / 256), Y - 32);
         }
      }
      else if (FullScreen == 0 && snesmouse == 0 && MouseButtonPressed == 0 && GUIOn2 == 1)
      {
         MouseUnacquire();
         SetCursorPos(X + (MouseX * WindowWidth / 256), Y - 1);
      }
   }

   return((int) MouseY);
}

int GetMouseMoveX(void)
{
   MouseMove2X=MouseMoveX;
   return(MouseMove2X);
}

int GetMouseMoveY(void)
{
   MouseMove2Y=MouseMoveY;
   return(MouseMove2Y);
}

int GetMouseButton(void)
{
#ifdef ZSNES_137N
   if (testGuiMouse && GUIOn2) return testLeftButton;
#endif
   if (MouseButton == 1) MouseButtonPressed = 1;
      else MouseButtonPressed = 0;
   // Right button in the GUI of a window: move the window with the cursor. The cursor is shown and
   // left alone while moving (no recentering), messages keep being dispatched so the program stays
   // responsive, and the loop ends when the button is released or the window loses the focus.
   if ((MouseButton & 2) && T36HZEnabled && FullScreen == 0 && !Moving)
   {
      POINT grab, p;
      RECT start;
      MSG m;
      MouseUnacquire();
      Moving = 1;
      GetCursorPos(&grab);
      GetWindowRect(hMainWindow, &start);
      DWORD began = GetTickCount();
      while (IsActivated && (PhysicalButtons() & 2) && GetTickCount() - began < 60000)
      {
         while (PeekMessage(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessage(&m); }
         GetCursorPos(&p);
         int nx = start.left + p.x - grab.x, ny = start.top + p.y - grab.y;
         if (nx < 0) nx = 0;
         if (nx > GetSystemMetrics(SM_CXSCREEN) - (int)WindowWidth) nx = GetSystemMetrics(SM_CXSCREEN) - WindowWidth;
         if (ny < 0) ny = 0;
         if (ny > GetSystemMetrics(SM_CYSCREEN) - (int)WindowHeight) ny = GetSystemMetrics(SM_CYSCREEN) - WindowHeight;
         if (nx != X || ny != Y)
         {
            X = nx; Y = ny;
            SetWindowPos(hMainWindow, NULL, X, Y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
         }
         Sleep(10);
      }
      MainWindowX = (short)X; MainWindowY = (short)Y;
      Moving = 0;
      MouseButton = 0;
      MouseMoveX = MouseMoveY = 0;
      if (IsActivated) MouseAcquire();
      PresentFrame();
   }   return((int) MouseButton);
}

void SetMouseMinX(int MinX)
{
   MouseMinX = MinX;
}

void SetMouseMaxX(int MaxX)
{
   MouseMaxX = MaxX;
}

void SetMouseMinY(int MinY)
{
   MouseMinY = MinY;
}

void SetMouseMaxY(int MaxY)
{
   MouseMaxY = MaxY;
}

void SetMouseX(int X)
{
   MouseX = X;
}

void SetMouseY(int Y)
{
   MouseY = Y;
}

void ZsnesPage()
{
   ShellExecute(NULL, NULL, "http://www.zsnes.com/", NULL, NULL, 0);
}

}

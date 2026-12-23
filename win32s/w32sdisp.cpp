// Picks the Windows front end of the Win32s build once, at start-up, and forwards the calls of the
// rest of the program to it:
//   DX_*  the regular Windows build's front end (zsnes-1.36/src/win/winlink.cpp, unchanged):
//         DirectDraw 7, DirectSound 8 and DirectInput 8, as on Windows 98 and later, or Windows 95
//         and NT 4 with DirectX 8;
//   W32_* the front end for Win32s, Windows NT 3.1, WinOS/2 and Windows without DirectX 8
//         (win32s/w32slink.cpp): WinG or GDI, waveOut, key messages and winmm joysticks.
// The DirectX front end needs all three DLLs with the entry points winlink.cpp imports, and a
// DirectDraw 7 object that can be created. It is not used when the INI file says
// [Win32s] DirectX=0 or when "Don't use DirectX" is set in the ZSNES-N options (zsnesw.cfg).
// The DLLs are loaded at run time only, so the program still starts where they do not exist.

#define DIRECTINPUT_VERSION 0x0800
#define DIRECTSOUND_VERSION 0x0800
extern "C" {
   #include <windows.h>
   #include <stdio.h>
   #include <string.h>
   #include <ddraw.h>
}
#include <dinput.h>

extern "C" void W32sTrace(const char *, ...);
extern "C" const char *W32sIniFile(void);
extern "C" int W32sConfigNoDirectX(void);

extern "C" { int W32sUseDirectX; }
static int failed;            // a DirectX error since the last check
static char failure[160];
static int soundWanted, failTest;

// winlink.cpp's own state, to see whether its initialization worked (it carries on without a
// surface, a sound buffer or a keyboard when one cannot be created).
extern LPDIRECTDRAW7 lpDD;
extern LPDIRECTDRAWSURFACE7 DD_Primary, DD_CFB;
extern LPDIRECTINPUTDEVICE8 KeyboardInput;
extern int SoundEnabled;
extern DWORD FirstActivate, FirstSound;
extern "C" { extern BYTE AllowMultipleInst; extern DWORD FirstVid, FirstFull, NeedBuffer, CurMode, T60HZEnabled, T36HZEnabled; extern HWND hMainWindow; extern HINSTANCE hInst; }
void DX_ReleaseDirectDraw();
void DX_ReleaseDirectSound();
void DX_ReleaseDirectInput();
extern "C" void W32_initwinvideo(void);
extern "C" void W32_Start60HZ(void);
extern "C" void W32_Start36HZ(void);

// winlink.cpp's message boxes (dxnames.h): logged, never shown. The DirectDraw, DirectInput and
// initialization errors switch to the other front end after the current call; the other messages
// (a video mode that needs another desktop depth) only explain what winlink.cpp does next.
extern "C" int W32sDXMessage(HWND window, LPCSTR text, LPCSTR caption, UINT type)
{
   static int logged;
   (void)window;
   if (logged++ < 20) W32sTrace("DirectX front end message (not shown): %s: %s", caption ? caption : "", text ? text : "");
   if (caption && (!strcmp(caption, "DirectDraw Error") || !strcmp(caption, "DirectInput Error") || !strcmp(caption, "Init"))) {
      if (!failed) _snprintf(failure, sizeof failure - 1, "%s: %s", caption, text ? text : "");
      failed = 1;
   }
   return (type & 0x0F) == MB_YESNO ? IDNO : IDOK;
}

// Leaves the DirectX front end: its objects are released, its window is closed without its window
// procedure (which would end the program) and the WinG/GDI front end opens its own window.
static void SwitchFrontEnd(const char *why)
{
   W32sTrace("front end: DirectX failed (%s), using GDI/WinG", why);
   W32sUseDirectX = 0;
   failed = 0;
   DX_ReleaseDirectInput();
   DX_ReleaseDirectSound();
   DX_ReleaseDirectDraw();
   if (hMainWindow) {
      SetWindowLong(hMainWindow, GWL_WNDPROC, (LONG)DefWindowProc);
      if (!DestroyWindow(hMainWindow)) W32sTrace("front end: DestroyWindow failed (%lu)", GetLastError());
      hMainWindow = NULL;
   }
   if (!UnregisterClass("ZSNESWIN", hInst)) W32sTrace("front end: UnregisterClass failed (%lu)", GetLastError());
   if (soundWanted) SoundEnabled = 1;
   // The first-run state both front ends share goes back to its initial values (winlink.cpp's),
   // and the mode is set up again for the new window and surfaces.
   FirstVid = 1;
   FirstFull = 1;
   FirstActivate = 1;
   FirstSound = 1;
   NeedBuffer = 1;
   CurMode = (DWORD)-1;
   {
      // This is the same instance: its single-instance check must not find the old window.
      BYTE multiple = AllowMultipleInst;
      AllowMultipleInst = 1;
      W32_initwinvideo();
      AllowMultipleInst = multiple;
   }
   W32sTrace("front end: GDI/WinG window %08lX", (DWORD)hMainWindow);
   if (T60HZEnabled) W32_Start60HZ();
   if (T36HZEnabled) W32_Start36HZ();
}

static void CheckDirectX(void)
{
   if (W32sUseDirectX && failed) SwitchFrontEnd(failure);
}

// After winlink.cpp has set up its window: everything it needs must exist.
static void CheckDirectXSetup(void)
{
   if (!W32sUseDirectX) return;
   if (failed) SwitchFrontEnd(failure);
   else if (failTest) { failTest = 0; SwitchFrontEnd("[Win32s] DirectXFailTest=1"); }
   else if (!lpDD || !DD_Primary || !DD_CFB) SwitchFrontEnd("no DirectDraw surface");
   else if (!KeyboardInput) SwitchFrontEnd("no DirectInput keyboard");
   else if (soundWanted && !SoundEnabled) SwitchFrontEnd("no DirectSound buffer");
}

#define FRONT_END(name) extern "C" void DX_##name(void); extern "C" void W32_##name(void); \
   extern "C" void name(void) { if (W32sUseDirectX) { DX_##name(); CheckDirectX(); } else W32_##name(); }
#define FRONT_END_INT(name) extern "C" int DX_##name(void); extern "C" int W32_##name(void); \
   extern "C" int name(void) { return W32sUseDirectX ? DX_##name() : W32_##name(); }
#define FRONT_END_ARG(name) extern "C" void DX_##name(int); extern "C" void W32_##name(int); \
   extern "C" void name(int value) { if (W32sUseDirectX) DX_##name(value); else W32_##name(value); }

extern "C" void DX_initwinvideo(void);
extern "C" void initwinvideo(void)
{
   if (!W32sUseDirectX) { W32_initwinvideo(); return; }
   if (FirstVid) soundWanted = SoundEnabled;
   DX_initwinvideo();
   CheckDirectXSetup();
}

FRONT_END(CheckAlwaysOnTop)
FRONT_END(CheckPriority)
FRONT_END(CheckScreenSaver)
FRONT_END(CheckTimers)
FRONT_END(clearwin)
FRONT_END(drawscreenwin)
FRONT_END(MinimizeWindow)
FRONT_END(Start36HZ)
FRONT_END(Start60HZ)
FRONT_END(Stop36HZ)
FRONT_END(Stop60HZ)
FRONT_END(UpdateVFrame)
FRONT_END(WinUpdateDevices)
FRONT_END(ZsnesPage)
FRONT_END(FreeDirectX)
FRONT_END_INT(GetMouseButton)
FRONT_END_INT(GetMouseMoveX)
FRONT_END_INT(GetMouseMoveY)
FRONT_END_INT(GetMouseX)
FRONT_END_INT(GetMouseY)
FRONT_END_INT(UpdateSeasonalTitle)
FRONT_END_ARG(SetMouseMaxX)
FRONT_END_ARG(SetMouseMaxY)
FRONT_END_ARG(SetMouseMinX)
FRONT_END_ARG(SetMouseMinY)
FRONT_END_ARG(SetMouseX)
FRONT_END_ARG(SetMouseY)

static FARPROC Entry(const char *dll, const char *name, HMODULE *module)
{
   UINT mode = SetErrorMode(SEM_NOOPENFILEERRORBOX | SEM_FAILCRITICALERRORS);
   *module = LoadLibraryA(dll);
   SetErrorMode(mode);
   return *module ? GetProcAddress(*module, name) : NULL;
}

// The interface winlink.cpp asks DirectDrawCreateEx for: {15E65EC0-3B9C-11D2-B92F-00609797EA5B}.
static const GUID DirectDraw7 = {0x15e65ec0, 0x3b9c, 0x11d2, {0xb9, 0x2f, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b}};

static const char *DirectXMissing(void)
{
   typedef HRESULT (WINAPI *CreateEx)(GUID *, LPVOID *, REFIID, IUnknown *);
   HMODULE input, draw, sound;
   const char *missing = NULL;
   FARPROC inputCreate = Entry("dinput8.dll", "DirectInput8Create", &input);
   FARPROC drawCreate = Entry("ddraw.dll", "DirectDrawCreateEx", &draw);
   FARPROC soundCreate = Entry("dsound.dll", "DirectSoundCreate8", &sound);
   if (!inputCreate) missing = "dinput8.dll!DirectInput8Create";
   else if (!drawCreate) missing = "ddraw.dll!DirectDrawCreateEx";
   else if (!soundCreate) missing = "dsound.dll!DirectSoundCreate8";
   else {
      IUnknown *object = NULL;
      if (FAILED(((CreateEx)drawCreate)(NULL, (LPVOID *)&object, DirectDraw7, NULL)) || !object)
         missing = "a DirectDraw 7 object";
      else
         object->Release();
   }
   if (input) FreeLibrary(input);
   if (draw) FreeLibrary(draw);
   if (sound) FreeLibrary(sound);
   return missing;
}

extern "C" void DX_ImportDirectX(void);
extern "C" void W32_ImportDirectX(void);

// Called first by WinMain (zloaderw.c), before the configuration is loaded.
extern "C" void ImportDirectX(void)
{
   const char *missing = NULL;
   W32_ImportDirectX();   // logs the INI settings
   if (!GetPrivateProfileInt("Win32s", "DirectX", 1, W32sIniFile()))
      W32sTrace("front end: GDI/WinG, DirectX off in the INI file");
   else if (W32sConfigNoDirectX())
      W32sTrace("front end: GDI/WinG, \"Don't use DirectX\" is set");
   else if ((missing = DirectXMissing()) != NULL)
      W32sTrace("front end: GDI/WinG, no %s", missing);
   else {
      // winlink.cpp draws windows at 16 and 32 bits per pixel only (the regular build stops with a
      // message at 8 and 24); the other front end handles every depth.
      HDC screen = GetDC(NULL);
      int depth = screen ? GetDeviceCaps(screen, BITSPIXEL) * GetDeviceCaps(screen, PLANES) : 0;
      if (screen) ReleaseDC(NULL, screen);
      if (depth != 16 && depth != 32)
         W32sTrace("front end: GDI/WinG, the desktop has %d bits per pixel", depth);
      else
         W32sUseDirectX = 1;
   }
   failTest = GetPrivateProfileInt("Win32s", "DirectXFailTest", 0, W32sIniFile());
   if (W32sUseDirectX) {
      W32sTrace("front end: DirectX (DirectDraw 7, DirectSound 8, DirectInput 8)");
      DX_ImportDirectX();
   }
}

// "Don't use DirectX" (ZSNES-N options): NoDirectX = 1 in zsnesw.cfg. ImportDirectX runs before
// cfgload.asm reads that file, so this looks for the line itself, in the same place (the current
// directory, which is where ZSNES starts).
extern "C" int W32sConfigNoDirectX(void)
{
   char line[160];
   int set = 0;
   FILE *file = fopen("zsnesw.cfg", "r");
   if (!file) return 0;
   while (fgets(line, sizeof line, file)) {
      char *p = line, *q;
      while (*p == ' ' || *p == '\t') ++p;
      if (_strnicmp(p, "NODIRECTX", 9)) continue;
      q = p + 9;
      while (*q == ' ' || *q == '\t') ++q;
      if (*q != '=') continue;
      ++q;
      while (*q == ' ' || *q == '\t') ++q;
      set = *q == '1';
   }
   fclose(file);
   return set;
}

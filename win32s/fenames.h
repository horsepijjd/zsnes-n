/* Forced into both Windows front ends of the Win32s build, after W32S_FE is defined:
     the original zsnes-1.36/src/win/winlink.cpp (DirectX) with W32S_FE(n) = DX_##n (dxnames.h),
     win32s/w32slink.cpp (WinG, GDI, waveOut, winmm joysticks) with W32S_FE(n) = W32_##n (w32snames.h).
   It renames the functions both files define. The program calls the C ones through
   win32s/w32sdisp.cpp, which picks the DirectX front end when DirectX is there. The globals both
   files use are defined once, by winlink.cpp. */
#ifndef ZSNES_W32S_FENAMES_H
#define ZSNES_W32S_FENAMES_H
/* C++ functions used only inside each front end */
#define DrawScreen W32S_FE(DrawScreen)
#define ExitFunction W32S_FE(ExitFunction)
#define InitDirectDraw W32S_FE(InitDirectDraw)
#define InitInput W32S_FE(InitInput)
#define InitSound W32S_FE(InitSound)
#define InputAcquire W32S_FE(InputAcquire)
#define InputDeAcquire W32S_FE(InputDeAcquire)
#define InputRead W32S_FE(InputRead)
#define LockSurface W32S_FE(LockSurface)
#define Main_Proc W32S_FE(Main_Proc)
#define RegisterWinClass W32S_FE(RegisterWinClass)
#define ReInitSound W32S_FE(ReInitSound)
#define ReleaseDirectDraw W32S_FE(ReleaseDirectDraw)
#define ReleaseDirectInput W32S_FE(ReleaseDirectInput)
#define ReleaseDirectSound W32S_FE(ReleaseDirectSound)
#define TestJoy W32S_FE(TestJoy)
#define UnlockSurface W32S_FE(UnlockSurface)
/* C functions the rest of the program calls (dispatched by w32sdisp.cpp) */
#define CheckAlwaysOnTop W32S_FE(CheckAlwaysOnTop)
#define CheckPriority W32S_FE(CheckPriority)
#define CheckScreenSaver W32S_FE(CheckScreenSaver)
#define CheckTimers W32S_FE(CheckTimers)
#define clearwin W32S_FE(clearwin)
#define drawscreenwin W32S_FE(drawscreenwin)
#define FreeDirectX W32S_FE(FreeDirectX)
#define GetMouseButton W32S_FE(GetMouseButton)
#define GetMouseMoveX W32S_FE(GetMouseMoveX)
#define GetMouseMoveY W32S_FE(GetMouseMoveY)
#define GetMouseX W32S_FE(GetMouseX)
#define GetMouseY W32S_FE(GetMouseY)
#define ImportDirectX W32S_FE(ImportDirectX)
#define initwinvideo W32S_FE(initwinvideo)
#define MinimizeWindow W32S_FE(MinimizeWindow)
#define SetMouseMaxX W32S_FE(SetMouseMaxX)
#define SetMouseMaxY W32S_FE(SetMouseMaxY)
#define SetMouseMinX W32S_FE(SetMouseMinX)
#define SetMouseMinY W32S_FE(SetMouseMinY)
#define SetMouseX W32S_FE(SetMouseX)
#define SetMouseY W32S_FE(SetMouseY)
#define Start36HZ W32S_FE(Start36HZ)
#define Start60HZ W32S_FE(Start60HZ)
#define Stop36HZ W32S_FE(Stop36HZ)
#define Stop60HZ W32S_FE(Stop60HZ)
#define UpdateSeasonalTitle W32S_FE(UpdateSeasonalTitle)
#define UpdateVFrame W32S_FE(UpdateVFrame)
#define WinUpdateDevices W32S_FE(WinUpdateDevices)
#define ZsnesPage W32S_FE(ZsnesPage)
#endif

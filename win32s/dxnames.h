/* The original DirectX front end (zsnes-1.36/src/win/winlink.cpp) in the Win32s build: see fenames.h.
   Its message boxes go to W32sDXMessage (w32sdisp.cpp), which writes them to the trace instead of
   showing them. A DirectDraw, DirectInput or initialization error makes the dispatcher switch to
   the WinG/GDI front end, so a failing DirectX never stops the program with a dialog. windows.h is
   included first so that its own MessageBox definition cannot replace this one. */
#define W32S_FE(n) DX_##n
#include "fenames.h"
#include <windows.h>
#undef MessageBox
#define MessageBox W32sDXMessage
#ifdef __cplusplus
extern "C"
#endif
int W32sDXMessage(HWND window, LPCSTR text, LPCSTR caption, UINT type);

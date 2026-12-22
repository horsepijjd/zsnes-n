// ---- Input: keyboard from key messages, mouse from the cursor, joysticks through winmm ----
// There is no DirectInput. Key messages carry the scan code that DirectInput numbers keys by, so the
// key table is indexed like DIK_*: scan code, plus 0x80 for extended keys. A key tapped between two
// polls still counts once (the latch).
static BYTE keyDown[256];
// Time of the last press: a key tapped and released between two frames still reads as pressed for
// 150 ms, so slow guests (a frame can take 80 ms under WinOS/2) see short taps.
static DWORD keyLatch[256];
static BYTE msgButtons;
static bool mouseAcq;

static void KeyMsg(WPARAM vk, LPARAM lp, bool down)
{
   int scan = (int)((lp >> 16) & 0xFF), ext = (int)((lp >> 24) & 1);
   if (!scan) {
      // A posted message (test automation) has no scan code.
      scan = (int)MapVirtualKey((UINT)vk, 0);
      switch (vk) {
         case VK_UP: if (!scan) scan = 0x48; break;
         case VK_DOWN: if (!scan) scan = 0x50; break;
         case VK_LEFT: if (!scan) scan = 0x4B; break;
         case VK_RIGHT: if (!scan) scan = 0x4D; break;
         case VK_HOME: if (!scan) scan = 0x47; break;
         case VK_END: if (!scan) scan = 0x4F; break;
         case VK_PRIOR: if (!scan) scan = 0x49; break;
         case VK_NEXT: if (!scan) scan = 0x51; break;
         case VK_INSERT: if (!scan) scan = 0x52; break;
         case VK_DELETE: if (!scan) scan = 0x53; break;
      }
      switch (vk) {
         case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT: case VK_HOME: case VK_END: case VK_PRIOR:
         case VK_NEXT: case VK_INSERT: case VK_DELETE: case VK_DIVIDE: ext = 1; break;
      }
   }
   if (!scan || scan > 0x7F) return;
   int dik = scan | (ext ? 0x80 : 0);
   { static int n; if (n < 40) { ++n; W32sTrace("key: vk %02X scan %02X %s", (unsigned)vk, dik, down ? "down" : "up"); } }
   keyDown[dik] = down;
   if (down) keyLatch[dik] = GetTickCount() | 1;
}

static void ClearKeys()
{
   memset(keyDown, 0, sizeof(keyDown));
   memset(keyLatch, 0, sizeof(keyLatch));
   msgButtons = 0;
}

static POINT MouseCenter()
{
   RECT rc;
   POINT c;
   GetClientRect(hMainWindow, &rc);
   c.x = rc.right / 2;
   c.y = rc.bottom / 2;
   ClientToScreen(hMainWindow, &c);
   return c;
}

extern DWORD Moving;
// Mouse buttons from the hardware state. GetAsyncKeyState reports physical buttons, so swapped
// buttons are swapped back. Button messages are not used: an up message that goes to another
// window would leave a button held forever.
static DWORD PhysicalButtons()
{
   bool swap = GetSystemMetrics(SM_SWAPBUTTON) != 0;
   DWORD b = 0;
   if (GetAsyncKeyState(swap ? VK_RBUTTON : VK_LBUTTON) & 0x8000) b |= 1;
   if (GetAsyncKeyState(swap ? VK_LBUTTON : VK_RBUTTON) & 0x8000) b |= 2;
   if (GetAsyncKeyState(VK_MBUTTON) & 0x8000) b |= 4;
   return b;
}

static void MouseAcquire()
{
   // Not while the window is moved or inactive: recentering the cursor would fight the user.
   if (mouseAcq || !hMainWindow || !InputEn || Moving || !IsActivated) return;
   mouseAcq = true;
   W32sTrace("mouse: acquired");
   POINT c = MouseCenter();
   SetCursorPos(c.x, c.y);
   SetCursor(NULL);
}

void MouseUnacquire()
{
   if (!mouseAcq) return;
   mouseAcq = false;
   W32sTrace("mouse: released");
   SetCursor(LoadCursor(NULL, IDC_ARROW));
}

// ---- joysticks (winmm: IBMJOY.DRV on Windows 3.1, the system driver on NT and 95) ----
#define MAXJOY 5
struct Joy {
   bool present;
   UINT id;
   DWORD caps;
   int count;
   int min[6], max[6], ctr[6];
   bool haveCtr;
   int buttons;
   DWORD lastBits, lastButtons;
} joy[MAXJOY];
static int joyCount;
static MMRESULT (WINAPI *pJoyGetPosEx)(UINT, LPJOYINFOEX);
static DWORD joyTraceCount;

static void InitJoysticks()
{
   joyCount = 0;
   UINT n = joyGetNumDevs(), id;
   HMODULE mm = GetModuleHandle("WINMM.DLL");
   if (mm) *(FARPROC*)&pJoyGetPosEx = GetProcAddress(mm, "joyGetPosEx");
   W32sTrace("joystick: %u device(s), joyGetPosEx %s", n, pJoyGetPosEx ? "available" : "missing");
   for (id = 0; id < n && joyCount < MAXJOY; ++id) {
      JOYCAPS caps;
      JOYINFO info;
      memset(&caps, 0, sizeof(caps));
      MMRESULT c = joyGetDevCaps(id, &caps, sizeof(caps));
      MMRESULT p = joyGetPos(id, &info);
      W32sTrace("joystick %u: caps %u pos %u, buttons %u, axes %u, X %u-%u Y %u-%u", id, c, p, caps.wNumButtons, caps.wNumAxes,
                caps.wXmin, caps.wXmax, caps.wYmin, caps.wYmax);
      if (c != JOYERR_NOERROR || p != JOYERR_NOERROR) continue;
      Joy &j = joy[joyCount];
      memset(&j, 0, sizeof(j));
      j.present = true;
      j.id = id;
      j.caps = caps.wCaps;
      j.count = 2;
      j.min[0] = caps.wXmin; j.max[0] = caps.wXmax;
      j.min[1] = caps.wYmin; j.max[1] = caps.wYmax;
      if (caps.wCaps & JOYCAPS_HASZ) { j.count = 3; j.min[2] = caps.wZmin; j.max[2] = caps.wZmax; }
      if (caps.wCaps & JOYCAPS_HASR) { j.count = 4; j.min[3] = caps.wRmin; j.max[3] = caps.wRmax; }
      if (caps.wCaps & JOYCAPS_HASU) { j.count = 5; j.min[4] = caps.wUmin; j.max[4] = caps.wUmax; }
      if (caps.wCaps & JOYCAPS_HASV) { j.count = 6; j.min[5] = caps.wVmin; j.max[5] = caps.wVmax; }
      j.buttons = caps.wNumButtons > 32 ? 32 : caps.wNumButtons;
      if (j.buttons < 4) j.buttons = 4;
      ++joyCount;
   }
}

// Sets pressed[] entries 0x100 + 32 * stick + n: 0/1 X+/-, 2/3 Y+/-, 4/5 Z, 6/7 U, 8/9 R, 10/11 V,
// POV as the directions, 16.. buttons.
static void ReadJoysticks(unsigned char *keys)
{
   int s;
   for (s = 0; s < MAXJOY; ++s) {
      unsigned char *k = keys + 0x100 + s * 32;
      memset(k, 0, 32);
      if (s >= joyCount) continue;
      Joy &j = joy[s];
      long v[6] = {0, 0, 0, 0, 0, 0};
      DWORD buttons = 0, pov = 0xFFFF;
      if (pJoyGetPosEx) {
         JOYINFOEX ex;
         memset(&ex, 0, sizeof(ex));
         ex.dwSize = sizeof(ex);
         ex.dwFlags = JOY_RETURNALL;
         if (pJoyGetPosEx(j.id, &ex) != JOYERR_NOERROR) continue;
         v[0] = ex.dwXpos; v[1] = ex.dwYpos; v[2] = ex.dwZpos; v[3] = ex.dwRpos; v[4] = ex.dwUpos; v[5] = ex.dwVpos;
         buttons = ex.dwButtons;
         pov = ex.dwPOV;
      } else {
         JOYINFO info;
         if (joyGetPos(j.id, &info) != JOYERR_NOERROR) continue;
         v[0] = info.wXpos; v[1] = info.wYpos; v[2] = info.wZpos;
         buttons = info.wButtons;
      }
      int a;
      if (!j.haveCtr) {
         // An uncalibrated IBMJOY.DRV rests far from the middle of its range: the first reading is the center.
         for (a = 0; a < j.count; ++a) j.ctr[a] = v[a];
         j.haveCtr = true;
         W32sTrace("joystick %u: center X %ld Y %ld Z %ld R %ld", j.id, v[0], v[1], v[2], v[3]);
      }
      static const int plus[6] = {0, 2, 4, 8, 6, 10};
      for (a = 0; a < j.count; ++a) {
         long range = (long)j.max[a] - (long)j.min[a];
         long dead = range / 4;
         if (dead < 1) dead = 1;
         if (v[a] > j.ctr[a] + dead) k[plus[a]] = 1;
         else if (v[a] < j.ctr[a] - dead) k[plus[a] + 1] = 1;
      }
      if (pov != 0xFFFF && (j.caps & (JOYCAPS_HASPOV)) && pov < 36000) {
         int d = (int)((pov + 2250) / 4500) % 8;       // 0 up, 1 up-right, 2 right ...
         static const int dx[8] = {0, 1, 1, 1, 0, -1, -1, -1}, dy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
         if (dx[d] > 0) k[0] = 1;
         if (dx[d] < 0) k[1] = 1;
         if (dy[d] > 0) k[2] = 1;
         if (dy[d] < 0) k[3] = 1;
      }
      int b;
      for (b = 0; b < j.buttons && b < 16; ++b)
         if (buttons & (1UL << b)) k[16 + b] = 1;
      DWORD bits = 0;
      for (b = 0; b < 32; ++b) if (k[b]) bits |= 1UL << b;
      if (bits != j.lastBits && joyTraceCount < 400) {
         ++joyTraceCount;
         W32sTrace("joystick %u: X %ld Y %ld Z %ld R %ld buttons %08lX -> controls %08lX", j.id, v[0], v[1], v[2], v[3], buttons, bits);
      }
      j.lastBits = bits;
   }
}

void InputRead_Mouse_Unused() {}

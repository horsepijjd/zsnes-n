// ---- Video: the emulator draws 16-bit RGB565 frames into SurfBuf; GDI puts them on the screen ----
// Win32s has no DirectDraw. Windows 3.1's GDI only knows 1/4/8/24-bit DIBs and converts 24-bit ones
// slowly, so on Win32s frames become 8-bit DIBs, as in the DOS port's 8-bit modes: a frame normally
// has at most a few hundred colors (256 CGRAM entries, the GUI's own palette), so each frame gets its
// own palette of the colors it uses (up to 236). Only frames with more colors (color math) fall back
// to a 6x6x6 color cube. On 256-color displays the colors go into the program's logical palette
// (PC_RESERVED entries changed with AnimatePalette, drawn with DIB_PAL_COLORS); on other displays
// they are the DIB's color table. [Win32s] Video=24 asks for 24-bit true color. Windows NT and 95
// take the 16-bit frame as it is (BI_BITFIELDS) on displays with more than 256 colors.
extern BYTE* SurfBuf;
static BYTE *surfMem;
static DWORD surfMemSize;

enum { VID_8 = 8, VID_16 = 16, VID_24 = 24 };
enum { PAL_COLORS = 236 };      // 256 minus the 20 static colors of a palette display
static int vidMode = VID_8;
static int dispBits;
static bool palDisplay, vidReady, vidDither;
static HPALETTE hPal;
static BYTE lutCube[65536];     // RGB565 -> cube index 0..215
static BYTE frameIndex[65536];  // RGB565 -> index of the color in this frame's palette
static WORD frameStamp[65536];  // frame number in which frameIndex[] was set
static WORD frameNo;
static WORD frameColors[256];   // the palette as RGB565 colors
static int frameCount;          // entries in use; 0: the color cube
static bool frameCube;          // the palette currently holds the cube
static DWORD paletteSerial;     // changes whenever the palette changes
static BYTE *dibMem;
static DWORD dibMemSize;
static struct { BITMAPINFOHEADER h; DWORD c[256]; } bmi;
static BYTE r5[32], g6[64];
static DWORD statFrames, statStart, statPresent, statConvert, statCube, statPalette;

static char iniPath[MAX_PATH];
static const char *IniFile()
{
   if (!iniPath[0]) {
      DWORD n = GetModuleFileName(NULL, iniPath, MAX_PATH);
      while (n && iniPath[n - 1] != '.' && iniPath[n - 1] != '\\') --n;
      if (n && iniPath[n - 1] == '.') iniPath[n] = 0; else lstrcat(iniPath, ".");
      lstrcat(iniPath, "INI");
   }
   return iniPath;
}
extern "C" const char *W32sIniFile(void) { return IniFile(); }

// ---- WinG (optional; WING32.DLL is loaded only when it is installed) ----
struct WinGApi {
   bool tried, usable;
   HMODULE dll;
   HDC (WINAPI* createDC)(void);
   BOOL (WINAPI* recommend)(BITMAPINFO*);
   HBITMAP (WINAPI* createBitmap)(HDC, const BITMAPINFO*, void**);
   UINT (WINAPI* setColors)(HDC, UINT, UINT, const RGBQUAD*);
   BOOL (WINAPI* stretch)(HDC, int, int, int, int, HDC, int, int, int, int);
   BOOL (WINAPI* blit)(HDC, int, int, int, int, HDC, int, int);
   HDC dc;
   HBITMAP bitmap;
   HGDIOBJ oldBitmap;
   BYTE* bits;
   int width, height;
   bool topDown;
   DWORD serial;                // paletteSerial of the color table
} wing;

static bool WinGLoad()
{
   if (wing.tried) return wing.usable;
   wing.tried = true;
   if (!GetPrivateProfileInt("Win32s", "WinG", 1, IniFile())) { W32sTrace("WinG: off in the INI file"); return false; }
   UINT mode = SetErrorMode(SEM_NOOPENFILEERRORBOX | SEM_FAILCRITICALERRORS);
   wing.dll = LoadLibrary("WING32.DLL");
   SetErrorMode(mode);
   W32sTrace("WinG: WING32.DLL %s", wing.dll ? "loaded" : "not installed");
   if (!wing.dll) return false;
   *(FARPROC*)&wing.createDC = GetProcAddress(wing.dll, "WinGCreateDC");
   *(FARPROC*)&wing.recommend = GetProcAddress(wing.dll, "WinGRecommendDIBFormat");
   *(FARPROC*)&wing.createBitmap = GetProcAddress(wing.dll, "WinGCreateBitmap");
   *(FARPROC*)&wing.setColors = GetProcAddress(wing.dll, "WinGSetDIBColorTable");
   *(FARPROC*)&wing.stretch = GetProcAddress(wing.dll, "WinGStretchBlt");
   *(FARPROC*)&wing.blit = GetProcAddress(wing.dll, "WinGBitBlt");
   if (!wing.createDC || !wing.recommend || !wing.createBitmap || !wing.setColors || !wing.stretch || !wing.blit) return false;
   wing.dc = wing.createDC();
   wing.usable = wing.dc != NULL;
   W32sTrace("WinG: WinGCreateDC %08lX", (DWORD)wing.dc);
   return wing.usable;
}

static void WinGFail()
{
   wing.usable = false;
   if (wing.dc) {
      if (wing.bitmap) { SelectObject(wing.dc, wing.oldBitmap); DeleteObject(wing.bitmap); }
      DeleteDC(wing.dc);
   }
   wing.dc = NULL;
   wing.bitmap = NULL;
   wing.bits = NULL;
}

static DWORD CubeRGB(int i)
{
   return ((DWORD)((i / 36) * 51) << 16) | ((DWORD)(((i / 6) % 6) * 51) << 8) | (DWORD)((i % 6) * 51);
}

static DWORD ColorRGB(int i)
{
   if (frameCube) return i < 216 ? CubeRGB(i) : 0;
   if (i >= frameCount) return 0;
   WORD p = frameColors[i];
   return ((DWORD)r5[p >> 11] << 16) | ((DWORD)g6[(p >> 5) & 63] << 8) | r5[p & 31];
}

static void BuildVideoTables()
{
   int i, r, g, b;
   for (i = 0; i < 32; ++i) r5[i] = (BYTE)((i << 3) | (i >> 2));
   for (i = 0; i < 64; ++i) g6[i] = (BYTE)((i << 2) | (i >> 4));
   for (i = 0; i < 65536; ++i) {
      int rr = r5[i >> 11], gg = g6[(i >> 5) & 63], bb = r5[i & 31];
      r = (rr * 5 + 127) / 255; g = (gg * 5 + 127) / 255; b = (bb * 5 + 127) / 255;
      lutCube[i] = (BYTE)(r * 36 + g * 6 + b);
   }
   // The logical palette: PC_RESERVED entries so that AnimatePalette can change them per frame.
   static struct { WORD ver, num; PALETTEENTRY e[PAL_COLORS]; } lp;
   lp.ver = 0x300;
   lp.num = PAL_COLORS;
   for (i = 0; i < PAL_COLORS; ++i) {
      DWORD c = i < 216 ? CubeRGB(i) : 0;
      lp.e[i].peRed = (BYTE)(c >> 16); lp.e[i].peGreen = (BYTE)(c >> 8); lp.e[i].peBlue = (BYTE)c;
      lp.e[i].peFlags = PC_RESERVED;
   }
   if (hPal) DeleteObject(hPal);
   hPal = CreatePalette((LOGPALETTE*)&lp);
   frameCube = true;
   frameCount = 0;
   ++paletteSerial;
}

static void VideoSetup()
{
   HDC dc = GetDC(hMainWindow);
   dispBits = GetDeviceCaps(dc, BITSPIXEL) * GetDeviceCaps(dc, PLANES);
   palDisplay = (GetDeviceCaps(dc, RASTERCAPS) & RC_PALETTE) != 0 && dispBits <= 8;
   SetStretchBltMode(dc, COLORONCOLOR);
   ReleaseDC(hMainWindow, dc);
   if (!vidReady) {
      BuildVideoTables();
      vidReady = true;
   }
   int want = GetPrivateProfileInt("Win32s", "Video", 0, IniFile());
   bool win32s = W32S_IS_WIN32S() != 0;
   if (palDisplay || dispBits < 15) vidMode = VID_8;
   else if (want == 8) vidMode = VID_8;
   else if (want == 24) vidMode = VID_24;
   else if (want == 16 && !win32s) vidMode = VID_16;
   else vidMode = win32s ? VID_8 : VID_16;
   vidDither = GetPrivateProfileInt("Win32s", "Dither", 0, IniFile()) != 0;
   if (vidMode == VID_8) WinGLoad();
   W32sTrace("video: display %d bits%s, output %d-bit%s%s", dispBits, palDisplay ? " (palette)" : "", vidMode,
             (vidMode == VID_8 && wing.usable) ? ", WinG" : "", win32s ? ", Win32s" : "");
   statFrames = statPresent = statConvert = statCube = statPalette = 0; statStart = timeGetTime();
}

static void RealizeOurPalette(HDC dc, bool background)
{
   if (!palDisplay || !hPal) return;
   SelectPalette(dc, hPal, background);
   RealizePalette(dc);
}

// Finds the colors of the frame (w x h of RGB565 rows) and makes them the palette. Returns the
// RGB565 -> index table to convert it with.
static const BYTE *FramePalette(const BYTE *src, int spitch, int w, int h)
{
   static WORD found[PAL_COLORS];
   int n = 0, x, y;
   if (++frameNo == 0) { memset(frameStamp, 0, sizeof(frameStamp)); frameNo = 1; }
   for (y = 0; y < h && n <= PAL_COLORS; ++y) {
      const WORD *s = (const WORD *)(src + y * spitch);
      for (x = 0; x < w; ++x) {
         WORD p = s[x];
         if (frameStamp[p] == frameNo) continue;
         frameStamp[p] = frameNo;
         if (n == PAL_COLORS) { n = PAL_COLORS + 1; break; }
         found[n] = p;
         frameIndex[p] = (BYTE)n++;
      }
   }
   bool cube = n > PAL_COLORS || vidDither;
   bool changed;
   if (cube) {
      changed = !frameCube;
      frameCube = true;
      frameCount = 0;
      ++statCube;
   } else {
      // Keep the entries of colors that stay, so the palette changes as little as possible: in the
      // order of the previous palette, then the new colors.
      static WORD order[PAL_COLORS];
      int m = 0, i;
      changed = frameCube || n != frameCount;
      if (!frameCube) {
         for (i = 0; i < frameCount; ++i) {
            WORD p = frameColors[i];
            if (frameStamp[p] == frameNo && m < n) { order[m] = p; frameIndex[p] = (BYTE)m; ++m; frameStamp[p] = (WORD)(frameNo ^ 0x8000); }
            else changed = true;
         }
      }
      for (i = 0; i < n; ++i) {
         WORD p = found[i];
         if (frameStamp[p] == frameNo) { order[m] = p; frameIndex[p] = (BYTE)m; ++m; changed = true; }
      }
      for (i = 0; i < n; ++i) frameStamp[order[i]] = frameNo;
      memcpy(frameColors, order, n * sizeof(WORD));
      frameCount = n;
      frameCube = false;
   }
   if (changed) {
      ++paletteSerial;
      ++statPalette;
      if (palDisplay && hPal) {
         static PALETTEENTRY pe[PAL_COLORS];
         int i;
         for (i = 0; i < PAL_COLORS; ++i) {
            DWORD c = ColorRGB(i);
            pe[i].peRed = (BYTE)(c >> 16); pe[i].peGreen = (BYTE)(c >> 8); pe[i].peBlue = (BYTE)c; pe[i].peFlags = PC_RESERVED;
         }
         AnimatePalette(hPal, 0, PAL_COLORS, pe);
      }
   }
   return frameCube ? lutCube : frameIndex;
}

static BYTE *GetDib(DWORD bytes)
{
   if (dibMemSize < bytes) {
      free(dibMem);
      dibMem = (BYTE*)malloc(bytes);
      dibMemSize = dibMem ? bytes : 0;
   }
   return dibMem;
}

// 565 -> 8-bit indices through map, rows written bottom-up unless the target is top-down, each
// pixel repeated kx times and each row ky times.
static void Convert8(const BYTE *map, const BYTE *src, int spitch, BYTE *dst, int dpitch, int w, int h, bool bottomUp, int kx, int ky)
{
   int x, y, j;
   for (y = 0; y < h; ++y) {
      const WORD *s = (const WORD *)(src + y * spitch);
      BYTE *d = dst + (bottomUp ? (h - 1 - y) * ky : y * ky) * dpitch;
      if (vidDither) {
         static const BYTE thr[4][4] = { {0,8,2,10}, {12,4,14,6}, {3,11,1,9}, {15,7,13,5} };
         const BYTE *t = thr[y & 3];
         for (x = 0; x < w; ++x) {
            WORD p = s[x];
            int add = (t[x & 3] * 51 / 16) - 25;           // -25..+25 of 255
            int rr = r5[p >> 11] + add, gg = g6[(p >> 5) & 63] + add, bb = r5[p & 31] + add;
            if (rr < 0) rr = 0; else if (rr > 255) rr = 255;
            if (gg < 0) gg = 0; else if (gg > 255) gg = 255;
            if (bb < 0) bb = 0; else if (bb > 255) bb = 255;
            d[x] = (BYTE)(((rr * 5 + 127) / 255) * 36 + ((gg * 5 + 127) / 255) * 6 + (bb * 5 + 127) / 255);
         }
      } else {
         for (x = 0; x + 4 <= w; x += 4) {
            d[x] = map[s[x]]; d[x + 1] = map[s[x + 1]]; d[x + 2] = map[s[x + 2]]; d[x + 3] = map[s[x + 3]];
         }
         for (; x < w; ++x) d[x] = map[s[x]];
      }
      if (kx > 1) {
         for (x = w - 1; x >= 0; --x) {
            BYTE v = d[x];
            for (j = 0; j < kx; ++j) d[x * kx + j] = v;
         }
      }
      for (j = 1; j < ky; ++j) memcpy(d + j * dpitch, d, (size_t)w * kx);
   }
}

static void Convert24(const BYTE *src, int spitch, BYTE *dst, int dpitch, int w, int h)
{
   int x, y;
   for (y = 0; y < h; ++y) {
      const WORD *s = (const WORD *)(src + y * spitch);
      BYTE *d = dst + (h - 1 - y) * dpitch;
      for (x = 0; x < w; ++x) {
         WORD p = s[x];
         d[0] = r5[p & 31]; d[1] = g6[(p >> 5) & 63]; d[2] = r5[p >> 11];
         d += 3;
      }
   }
}

static void InitBmi(int w, int h, int bits)
{
   memset(&bmi, 0, sizeof(bmi.h));
   bmi.h.biSize = sizeof(BITMAPINFOHEADER);
   bmi.h.biWidth = w;
   bmi.h.biHeight = h;
   bmi.h.biPlanes = 1;
   bmi.h.biBitCount = (WORD)bits;
   bmi.h.biCompression = BI_RGB;
}

static void ColorTable(RGBQUAD *rgb)
{
   int i;
   for (i = 0; i < 256; ++i) {
      DWORD c = ColorRGB(i);
      rgb[i].rgbRed = (BYTE)(c >> 16); rgb[i].rgbGreen = (BYTE)(c >> 8); rgb[i].rgbBlue = (BYTE)c; rgb[i].rgbReserved = 0;
   }
}

static bool PresentWinG(HDC dc, const RECT &client, const BYTE *map, int sw0, int sh0, int kx, int ky)
{
   int sw = sw0 * kx, sh = sh0 * ky;
   if (!wing.usable) return false;
   if (!wing.bitmap || wing.width != sw || wing.height != sh) {
      struct { BITMAPINFOHEADER h; RGBQUAD colors[256]; } info;
      memset(&info, 0, sizeof(info));
      info.h.biSize = sizeof(BITMAPINFOHEADER);
      if (!wing.recommend((BITMAPINFO*)&info)) { WinGFail(); return false; }
      wing.topDown = info.h.biHeight < 0;
      info.h.biWidth = sw;
      info.h.biHeight = wing.topDown ? -sh : sh;
      info.h.biBitCount = 8;
      info.h.biPlanes = 1;
      info.h.biCompression = BI_RGB;
      info.h.biClrUsed = 256;
      ColorTable(info.colors);
      void* bits = NULL;
      HBITMAP bitmap = wing.createBitmap(wing.dc, (BITMAPINFO*)&info, &bits);
      W32sTrace("WinG: %dx%d bitmap %08lX, %s", sw, sh, (DWORD)bitmap, wing.topDown ? "top-down" : "bottom-up");
      if (!bitmap || !bits) { WinGFail(); return false; }
      if (wing.bitmap) { SelectObject(wing.dc, wing.oldBitmap); DeleteObject(wing.bitmap); }
      wing.oldBitmap = SelectObject(wing.dc, bitmap);
      wing.bitmap = bitmap;
      wing.bits = (BYTE*)bits;
      wing.width = sw;
      wing.height = sh;
      wing.serial = paletteSerial - 1;
   }
   if (wing.serial != paletteSerial) {
      RGBQUAD rgb[256];
      ColorTable(rgb);
      wing.setColors(wing.dc, 0, 256, rgb);
      wing.serial = paletteSerial;
   }
   DWORD tb = timeGetTime();
   Convert8(map, SurfBuf, SurfaceX * 2, wing.bits, (sw + 3) & ~3, sw0, sh0, !wing.topDown, kx, ky);
   statConvert += timeGetTime() - tb;
   int dw = client.right - client.left, dh = client.bottom - client.top;
   BOOL done = (dw == sw && dh == sh) ? wing.blit(dc, client.left, client.top, sw, sh, wing.dc, 0, 0)
                                       : wing.stretch(dc, client.left, client.top, dw, dh, wing.dc, 0, 0, sw, sh);
   if (!done) { W32sTrace("WinG: blit failed, using GDI"); WinGFail(); return false; }
   return true;
}

static void PresentFrame()
{
   if (!hMainWindow || !surfMem || !vidReady || IsIconic(hMainWindow)) return;
   RECT client;
   if (!GetClientRect(hMainWindow, &client) || IsRectEmpty(&client)) return;
   int sw = BlitArea.right - BlitArea.left, sh = BlitArea.bottom - BlitArea.top;
   if (sw <= 0 || sh <= 0 || sw > (int)SurfaceX || sh > (int)SurfaceY) return;
   DWORD t0 = timeGetTime(), tc = 0, tb;
   const BYTE *map = NULL;
   if (vidMode == VID_8) {
      tb = timeGetTime();
      map = FramePalette(SurfBuf, SurfaceX * 2, sw, sh);
      tc = timeGetTime() - tb;
   }
   HDC dc = GetDC(hMainWindow);
   if (!dc) return;
   SetStretchBltMode(dc, COLORONCOLOR);
   // Realized before every draw: DIB_PAL_COLORS indices refer to the palette selected into the DC.
   RealizeOurPalette(dc, false);
   int cw = client.right, ch = client.bottom;
   int kx = 1, ky = 1;
   if (vidMode == VID_8 && cw >= sw && ch >= sh && cw % sw == 0 && ch % sh == 0) {
      // Whole-number zoom: replicate the pixels while converting, then copy 1:1 (a GDI stretch is slow).
      kx = cw / sw; ky = ch / sh;
      if (kx > 4 || ky > 4) kx = ky = 1;
   }
   if (vidMode == VID_8 && PresentWinG(dc, client, map, sw, sh, kx, ky)) {
   } else if (vidMode == VID_16) {
      InitBmi(SurfaceX, -sh, 16);
      bmi.h.biCompression = BI_BITFIELDS;
      bmi.c[0] = 0xF800; bmi.c[1] = 0x07E0; bmi.c[2] = 0x001F;
      int lines = StretchDIBits(dc, 0, 0, cw, ch, 0, 0, sw, sh, SurfBuf, (BITMAPINFO*)&bmi, DIB_RGB_COLORS, SRCCOPY);
      if (lines <= 0) {
         // The display driver refused 16-bit DIBs: use 24-bit frames from now on.
         W32sTrace("video: 16-bit DIB refused, using 24-bit frames");
         vidMode = VID_24;
      }
   } else if (vidMode == VID_24) {
      int pitch = (sw * 3 + 3) & ~3;
      BYTE *bits = GetDib(pitch * sh);
      if (bits) {
         tb = timeGetTime(); Convert24(SurfBuf, SurfaceX * 2, bits, pitch, sw, sh); tc = timeGetTime() - tb;
         InitBmi(sw, sh, 24);
         StretchDIBits(dc, 0, 0, cw, ch, 0, 0, sw, sh, bits, (BITMAPINFO*)&bmi, DIB_RGB_COLORS, SRCCOPY);
      }
   } else {
      int pitch = (sw * kx + 3) & ~3, i;
      BYTE *bits = GetDib(pitch * sh * ky);
      if (bits) {
         tb = timeGetTime(); Convert8(map, SurfBuf, SurfaceX * 2, bits, pitch, sw, sh, true, kx, ky); tc += timeGetTime() - tb;
         InitBmi(sw * kx, sh * ky, 8);
         bmi.h.biClrUsed = 256;
         if (palDisplay) {
            WORD *idx = (WORD *)bmi.c;
            for (i = 0; i < 256; ++i) idx[i] = (WORD)(i < PAL_COLORS ? i : 0);
            StretchDIBits(dc, 0, 0, cw, ch, 0, 0, sw * kx, sh * ky, bits, (BITMAPINFO*)&bmi, DIB_PAL_COLORS, SRCCOPY);
         } else {
            ColorTable((RGBQUAD *)bmi.c);
            StretchDIBits(dc, 0, 0, cw, ch, 0, 0, sw * kx, sh * ky, bits, (BITMAPINFO*)&bmi, DIB_RGB_COLORS, SRCCOPY);
         }
      }
   }
   ReleaseDC(hMainWindow, dc);
   statPresent += timeGetTime() - t0; statConvert += tc;
   ++statFrames;
   DWORD now = timeGetTime();
   if (now - statStart >= 5000) {
      W32sTrace("video: %lu frames in %lu ms, %lu ms in present (%lu ms converting) (%lux%lu -> %dx%d, %d-bit%s), %lu palette changes, %lu cube frames, %d colors",
                statFrames, now - statStart, statPresent, statConvert, (DWORD)sw, (DWORD)sh, cw, ch, vidMode, wing.usable ? ", WinG" : "",
                statPalette, statCube, frameCube ? -1 : frameCount);
      statFrames = statPresent = statConvert = statCube = statPalette = 0; statStart = now;
   }
}

static void ReleaseVideo()
{
   free(surfMem); surfMem = NULL; surfMemSize = 0; SurfBuf = NULL;
}

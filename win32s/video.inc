// ---- Video: the emulator draws 16-bit RGB565 frames into SurfBuf; GDI puts them on the screen ----
// Win32s has no DirectDraw. Windows 3.1's GDI only knows 1/4/8/24-bit DIBs, so on Win32s the frame
// is converted to an 8-bit DIB (6x6x6 color cube; through the logical palette on 256-color
// displays) unless [Win32s] Video=24 asks for 24-bit true color. Windows NT and 95 take the 16-bit
// frame as it is (BI_BITFIELDS) on displays with more than 256 colors.
BYTE* SurfBuf;
static BYTE *surfMem;
static DWORD surfMemSize;

enum { VID_8 = 8, VID_16 = 16, VID_24 = 24 };
static int vidMode = VID_8;
static int dispBits;
static bool palDisplay, vidReady, vidDither;
static HPALETTE hPal;
static BYTE lutCube[65536];     // RGB565 -> cube index 0..215
static BYTE lutOut[65536];      // RGB565 -> index in the DIB's color table
static BYTE cubeMap[216];       // cube index -> DIB color table index
static BYTE *dibMem;
static DWORD dibMemSize;
static struct { BITMAPINFOHEADER h; DWORD c[256]; } bmi;
static BYTE r5[32], g6[64];
static DWORD statFrames, statStart, statPresent, statConvert, statLoops;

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
   DWORD colors[256];
   bool colorsSet;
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

// Palette entries of the display after our logical palette was realized (identity mapping for WinG).
static DWORD sysColors[256];
static bool sysColorsValid;
static void RebuildLut()
{
   int i;
   if (!palDisplay || !wing.usable) {
      memcpy(lutOut, lutCube, sizeof(lutOut));
      for (i = 0; i < 216; ++i) cubeMap[i] = (BYTE)i;
      sysColorsValid = false;
      return;
   }
   HDC dc = GetDC(NULL);
   PALETTEENTRY pe[256];
   UINT n = GetSystemPaletteEntries(dc, 0, 256, pe);
   ReleaseDC(NULL, dc);
   if (n != 256) { memcpy(lutOut, lutCube, sizeof(lutOut)); sysColorsValid = false; return; }
   for (i = 0; i < 256; ++i) sysColors[i] = ((DWORD)pe[i].peRed << 16) | ((DWORD)pe[i].peGreen << 8) | pe[i].peBlue;
   for (i = 0; i < 216; ++i) {
      int cr = (i / 36) * 51, cg = ((i / 6) % 6) * 51, cb = (i % 6) * 51, best = 0, bestD = 1 << 30, k;
      for (k = 0; k < 256; ++k) {
         int dr = pe[k].peRed - cr, dg = pe[k].peGreen - cg, db = pe[k].peBlue - cb, d = dr * dr + dg * dg + db * db;
         if (d < bestD) { bestD = d; best = k; }
      }
      cubeMap[i] = (BYTE)best;
   }
   for (i = 0; i < 65536; ++i) lutOut[i] = cubeMap[lutCube[i]];
   sysColorsValid = true;
   wing.colorsSet = false;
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
   struct { WORD ver, num; PALETTEENTRY e[216]; } lp;
   lp.ver = 0x300;
   lp.num = 216;
   for (i = 0; i < 216; ++i) {
      lp.e[i].peRed = (BYTE)((i / 36) * 51);
      lp.e[i].peGreen = (BYTE)(((i / 6) % 6) * 51);
      lp.e[i].peBlue = (BYTE)((i % 6) * 51);
      lp.e[i].peFlags = PC_NOCOLLAPSE;
   }
   if (hPal) DeleteObject(hPal);
   hPal = CreatePalette((LOGPALETTE*)&lp);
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
   if (vidMode == VID_8 && WinGLoad() == false) { }
   RebuildLut();
   W32sTrace("video: display %d bits%s, output %d-bit%s%s", dispBits, palDisplay ? " (palette)" : "", vidMode,
             (vidMode == VID_8 && wing.usable) ? ", WinG" : "", win32s ? ", Win32s" : "");
   statFrames = 0; statPresent = 0; statConvert = 0; statStart = timeGetTime();
}

static void RealizeOurPalette(HDC dc, bool background)
{
   if (!palDisplay || !hPal) return;
   SelectPalette(dc, hPal, background);
   RealizePalette(dc);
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

// 565 -> 8-bit indices, rows written bottom-up unless the target is top-down.
static void Convert8(const BYTE *src, int spitch, BYTE *dst, int dpitch, int w, int h, bool bottomUp, int kx = 1, int ky = 1)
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
            d[x] = cubeMap[((rr * 5 + 127) / 255) * 36 + ((gg * 5 + 127) / 255) * 6 + (bb * 5 + 127) / 255];
         }
      } else {
         for (x = 0; x + 4 <= w; x += 4) {
            d[x] = lutOut[s[x]]; d[x + 1] = lutOut[s[x + 1]]; d[x + 2] = lutOut[s[x + 2]]; d[x + 3] = lutOut[s[x + 3]];
         }
         for (; x < w; ++x) d[x] = lutOut[s[x]];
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

static bool PresentWinG(HDC dc, const RECT &client, int sw0, int sh0, int kx, int ky)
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
      wing.colorsSet = false;
   }
   if (!wing.colorsSet) {
      RGBQUAD rgb[256];
      int i;
      for (i = 0; i < 256; ++i) {
         DWORD c = sysColorsValid ? sysColors[i] :
                   (i < 216 ? ((DWORD)((i / 36) * 51) << 16) | ((DWORD)(((i / 6) % 6) * 51) << 8) | (DWORD)((i % 6) * 51) : 0);
         rgb[i].rgbRed = (BYTE)(c >> 16); rgb[i].rgbGreen = (BYTE)(c >> 8); rgb[i].rgbBlue = (BYTE)c; rgb[i].rgbReserved = 0;
      }
      wing.setColors(wing.dc, 0, 256, rgb);
      wing.colorsSet = true;
   }
   DWORD tb = timeGetTime();
   Convert8(SurfBuf, SurfaceX * 2, wing.bits, (sw + 3) & ~3, sw0, sh0, !wing.topDown, kx, ky);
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
   HDC dc = GetDC(hMainWindow);
   if (!dc) return;
   SetStretchBltMode(dc, COLORONCOLOR);
   RealizeOurPalette(dc, false);
   int cw = client.right, ch = client.bottom;
   int kx = 1, ky = 1;
   if (vidMode == VID_8 && cw >= sw && ch >= sh && cw % sw == 0 && ch % sh == 0) {
      // Whole-number zoom: replicate the pixels while converting, then copy 1:1 (a GDI stretch is slow).
      kx = cw / sw; ky = ch / sh;
      if (kx > 4 || ky > 4) kx = ky = 1;
   }
   if (vidMode == VID_8 && PresentWinG(dc, client, sw, sh, kx, ky)) {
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
         tb = timeGetTime(); Convert8(SurfBuf, SurfaceX * 2, bits, pitch, sw, sh, true, kx, ky); tc = timeGetTime() - tb;
         InitBmi(sw * kx, sh * ky, 8);
         bmi.h.biClrUsed = 256;
         if (palDisplay) {
            WORD *idx = (WORD *)bmi.c;
            for (i = 0; i < 256; ++i) idx[i] = (WORD)(i < 216 ? i : 0);
            StretchDIBits(dc, 0, 0, cw, ch, 0, 0, sw * kx, sh * ky, bits, (BITMAPINFO*)&bmi, DIB_PAL_COLORS, SRCCOPY);
         } else {
            for (i = 0; i < 256; ++i) {
               DWORD c = i < 216 ? ((DWORD)((i / 36) * 51) << 16) | ((DWORD)(((i / 6) % 6) * 51) << 8) | (DWORD)((i % 6) * 51) : 0;
               bmi.c[i] = c;      // RGBQUAD: blue, green, red, reserved
               ((RGBQUAD*)bmi.c)[i].rgbRed = (BYTE)(c >> 16); ((RGBQUAD*)bmi.c)[i].rgbGreen = (BYTE)(c >> 8);
               ((RGBQUAD*)bmi.c)[i].rgbBlue = (BYTE)c; ((RGBQUAD*)bmi.c)[i].rgbReserved = 0;
            }
            StretchDIBits(dc, 0, 0, cw, ch, 0, 0, sw * kx, sh * ky, bits, (BITMAPINFO*)&bmi, DIB_RGB_COLORS, SRCCOPY);
         }
      }
   }
   ReleaseDC(hMainWindow, dc);
   statPresent += timeGetTime() - t0; statConvert += tc;
   ++statFrames;
   DWORD now = timeGetTime();
   if (now - statStart >= 5000) {
      DWORD nz = 0, k, first = 0;
      for (k = 0; k < (DWORD)sw * 2 && k < surfMemSize; k += 2) {}
      for (k = 0; k < surfMemSize / 2; ++k) if (((WORD *)SurfBuf)[k]) { if (!nz) first = ((WORD *)SurfBuf)[k]; ++nz; }
      W32sTrace("video: surface has %lu non-black pixels, first %04lX, lut[first]=%u", nz, first, (unsigned)lutOut[first]);
      W32sTrace("video: %lu frames in %lu ms, %lu ms in present (%lu ms converting) (%lux%lu -> %dx%d, %d-bit%s)", statFrames, now - statStart,
                statPresent, statConvert, (DWORD)sw, (DWORD)sh, cw, ch, vidMode, wing.usable ? ", WinG" : "");
      statFrames = 0; statPresent = 0; statConvert = 0; statStart = now;
   }
}

static void ReleaseVideo()
{
   free(surfMem); surfMem = NULL; surfMemSize = 0; SurfBuf = NULL;
}

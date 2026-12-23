// ---- Sound: waveOut, polled from UpdateVFrame (no callbacks, no threads) ----
// The emulator makes 256-sample chunks. Four of them fill one 2048-byte block; about 100 ms of
// blocks wait in the driver's queue. Finished blocks are found by WHDR_DONE or, because Win32s may
// not copy the flag back into the 32-bit header, by the device position. When the device is busy
// it is opened again every two seconds.
#define WAVE_BLOCKS 16
#define WAVE_BLOCK_MAX 16384
static DWORD waveBlockBytes = 2048;
static HWAVEOUT hWave;
static HGLOBAL hWaveMem;
static BYTE *waveData;
static WAVEHDR waveHdrStore[WAVE_BLOCKS];
static WAVEHDR *waveHdr = waveHdrStore;
static DWORD waveEnd[WAVE_BLOCKS];
static DWORD waveWritten, waveHead, waveQueued, waveTarget, waveRate, waveAlign, waveTry, waveBlocksOut;
static int waveBits = 16;       // 8 when the driver only plays 8-bit samples (Sound Blaster 1.x/2.0)
static bool waveDownmix;        // the emulator makes stereo but the device plays mono

extern BYTE PrevStereoSound;
extern DWORD PrevSoundQuality;

static void CloseWave()
{
   DWORD i;
   if (hWave) {
      waveOutReset(hWave);
      for (i = 0; i < WAVE_BLOCKS; ++i)
         if (waveHdr[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(hWave, &waveHdr[i], sizeof(WAVEHDR));
      waveOutClose(hWave);
      hWave = NULL;
   }
   if (hWaveMem) { GlobalFree(hWaveMem); hWaveMem = NULL; }
   waveData = NULL;
   waveQueued = waveHead = 0;
}

static bool OpenWave()
{
   WAVEFORMATEX wfx;
   CloseWave();
   waveTry = timeGetTime();
   if (!waveOutGetNumDevs()) { W32sTrace("sound: no wave output device"); return false; }
   switch (SoundQuality) {
      case 0: waveRate = 8000; break;
      case 1: waveRate = 11025; break;
      case 2: waveRate = 22050; break;
      case 3: waveRate = 44100; break;
      case 4: waveRate = 16000; break;
      case 5: waveRate = 32000; break;
      case 6: waveRate = 48000; break;
      default: waveRate = 11025;
   }
   memset(&wfx, 0, sizeof(wfx));
   wfx.wFormatTag = WAVE_FORMAT_PCM;
   wfx.nSamplesPerSec = waveRate;
   // 16-bit first, then 8-bit and mono for older cards (WinOS/2's Sound Blaster 1.5 driver is 8-bit mono).
   static const int tries[4][2] = { {0, 16}, {0, 8}, {1, 16}, {1, 8} };
   MMRESULT r = MMSYSERR_ERROR;
   int k;
   for (k = 0; k < 4; ++k) {
      wfx.nChannels = (StereoSound == 1 && !tries[k][0]) ? 2 : 1;
      if (k >= 2 && StereoSound != 1) break;
      wfx.wBitsPerSample = (WORD)tries[k][1];
      wfx.nBlockAlign = (WORD)(wfx.nChannels * wfx.wBitsPerSample / 8);
      wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;
      r = waveOutOpen(&hWave, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL);
      W32sTrace("sound: waveOutOpen %lu Hz %u channel(s) %u-bit: result %u (%u devices)", waveRate, wfx.nChannels, wfx.wBitsPerSample, r, waveOutGetNumDevs());
      if (r != WAVERR_BADFORMAT) break;
   }
   waveBits = wfx.wBitsPerSample;
   waveDownmix = StereoSound == 1 && wfx.nChannels == 1;
   waveAlign = wfx.nBlockAlign;
   if (r != MMSYSERR_NOERROR) { hWave = NULL; return false; }
   hWaveMem = GlobalAlloc(GMEM_FIXED | GMEM_ZEROINIT, WAVE_BLOCKS * WAVE_BLOCK_MAX);
   if (!hWaveMem) { waveOutClose(hWave); hWave = NULL; return false; }
   waveData = (BYTE *)hWaveMem;
   memset(waveHdrStore, 0, sizeof(waveHdrStore));
   waveWritten = waveHead = waveQueued = 0;
   // NT 3.1's Sound Blaster driver stops playing when it is fed 2 KiB blocks (the queue never drains); 8 KiB works.
   waveBlockBytes = GetPrivateProfileInt("Win32s", "SoundBlock", 0, IniFile());
   if (!waveBlockBytes) waveBlockBytes = wfx.nAvgBytesPerSec >= 88200 ? 16384 : 8192;
   if (waveBlockBytes < 512 || waveBlockBytes > WAVE_BLOCK_MAX) waveBlockBytes = 2048;
   waveBlockBytes -= waveBlockBytes % 512;
   waveTarget = (wfx.nAvgBytesPerSec / 10 + waveBlockBytes - 1) / waveBlockBytes;
   if (GetPrivateProfileInt("Win32s", "SoundQueue", 0, IniFile())) waveTarget = GetPrivateProfileInt("Win32s", "SoundQueue", 0, IniFile());
   if (waveTarget < 2) waveTarget = 2;
   if (waveTarget > WAVE_BLOCKS - 2) waveTarget = WAVE_BLOCKS - 2;
   return true;
}

int InitSound()
{
   if (!SoundEnabled) return FALSE;
   PrevSoundQuality = SoundQuality;
   PrevStereoSound = StereoSound;
   switch (SoundQuality) {
      case 0: case 1: SoundBufferSize = 1024 * 2; break;
      case 2: case 4: SoundBufferSize = 1024 * 4; break;
      default: SoundBufferSize = 1024 * 8;
   }
   if (StereoSound == 1) SoundBufferSize *= 2;
   OpenWave();               // a busy or missing device is retried from UpdateVFrame
   FirstSound = 0;
   return TRUE;
}

int ReInitSound()
{
   CloseWave();
   return InitSound();
}

static DWORD WavePlayed()
{
   MMTIME t;
   t.wType = TIME_BYTES;
   if (waveOutGetPosition(hWave, &t, sizeof(t)) != MMSYSERR_NOERROR) return 0;
   switch (t.wType) {
      case TIME_BYTES: return t.u.cb;
      case TIME_SAMPLES: return t.u.sample * waveAlign;
      case TIME_MS: return (DWORD)((double)t.u.ms * waveRate / 1000.0) * waveAlign;
   }
   return 0;
}

static void WaveCollect()
{
   if (!hWave || !waveQueued) return;
   DWORD played = WavePlayed();
   while (waveQueued) {
      WAVEHDR &h = waveHdr[waveHead];
      bool done = (h.dwFlags & WHDR_DONE) != 0 || (LONG)(played - waveEnd[waveHead]) >= 0;
      if (!done) break;
      if (waveOutUnprepareHeader(hWave, &h, sizeof(WAVEHDR)) == WAVERR_STILLPLAYING) break;
      h.dwFlags = 0;
      waveHead = (waveHead + 1) % WAVE_BLOCKS;
      --waveQueued;
   }
}

static bool WaveQueue(DWORD block)
{
   WAVEHDR &h = waveHdr[block];
   memset(&h, 0, sizeof(h));
   h.lpData = (LPSTR)(waveData + block * waveBlockBytes);
   h.dwBufferLength = waveBlockBytes;
   if (waveOutPrepareHeader(hWave, &h, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) return false;
   if (waveOutWrite(hWave, &h, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
      waveOutUnprepareHeader(hWave, &h, sizeof(WAVEHDR));
      return false;
   }
   waveWritten += waveBlockBytes;
   waveEnd[block] = waveWritten;
   ++waveQueued;
   if (++waveBlocksOut < 4 || waveBlocksOut % 200 == 1) W32sTrace("sound: %lu blocks written, %lu queued, %lu bytes played", waveBlocksOut, waveQueued, WavePlayed());
   return true;
}

void ReleaseDirectSound()
{
   CloseWave();
}

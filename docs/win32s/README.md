# ZSNES-N for Windows (Win32s build)

The `windows-x86` package is one Windows client per release (1.37N, 1.38N and 1.39N). It runs on Windows 11 back to Windows 95 RTM, Windows NT 3.1, Windows for Workgroups 3.11 with Win32s 1.25a, and WinOS/2. It is built with Visual C++ 6 and the vc6-win32s-runtime checkout beside this repository (or `VC6W32S_RUNTIME`), and links everything statically, so it needs no DLL beyond what the operating system has.

The package has `zsnes-1.3xN\zsnes13xn.exe` under the names of the earlier Windows packages, and `WIN32S\ZSNES3xW.EXE`, the same programs with 8.3 names for Windows 3.1. The settings files keep their names: `zsnesw.cfg`, `zguicfgw.dat` and, for 1.39N, `ZNET.CFG`.

## Two front ends in one program

`win32s/w32sdisp.cpp` picks the front end once, at start-up:

- **DirectX**: the regular Windows build's `zsnes-1.36/src/win/winlink.cpp`, compiled unchanged. It uses DirectDraw 7, DirectSound 8 and DirectInput 8 and behaves like the regular build. It is used when `dinput8.dll`, `ddraw.dll` and `dsound.dll` have the entry points it imports, a DirectDraw 7 object can be created, and the desktop has 16 or 32 bits per pixel. That covers Windows 98 and later, and Windows 95 and NT 4 with DirectX 8 or later.
- **GDI**: `win32s/w32slink.cpp`. It uses WinG when `WING32.DLL` is installed, otherwise GDI DIBs, plus `waveOut` sound, key messages and the winmm joystick API. It works at every depth from 256 colors and in 320x240. It covers Win32s, NT 3.1, Windows 95 RTM, WinOS/2 and Windows without DirectX 8.

The DirectX DLLs are loaded with `LoadLibrary` and `GetProcAddress` only, so the program also starts where they don't exist. The regular build's DirectX message boxes are written to the trace instead of being shown. When DirectDraw, DirectSound or DirectInput fails, the program closes the DirectX window and continues with the GDI front end, without a dialog. To force the GDI front end, tick **Don't use DirectX** in Misc > About > Misc Options (it applies at the next start), or set `[Win32s] DirectX=0` in the INI file.

## Settings in `<program>.INI`

| Section, key | Meaning |
| --- | --- |
| `[Win32s] Trace=1` | Writes `<program>.LOG`: front end, video path, sound, clock, netplay and stack use. |
| `[Win32s] DirectX=0` | GDI front end even when DirectX is there. `DirectXFailTest=1` simulates a DirectX failure (tests). |
| `[Win32s] WinG=0` | GDI DIBs even when WinG is installed. |
| `[Win32s] Video=8/16/24`, `Dither=1` | GDI output depth, ordered dither for 8-bit output. |
| `[Win32s] SoundBlock`, `SoundQueue` | waveOut block size and count. |
| `[Win32s] ComPort=1..9` | Serial port for modem netplay instead of the GUI choice. |
| `[Environment]` | Variables that `getenv` returns. Windows 3.1 programs cannot be given their own environment, and NT 3.1's C runtime does not see `_putenv` values. |

## ZSNES-N Options (all platforms)

**Misc > About > MISC OPTIONS** opens the ZSNES-N OPTIONS window ([Windows](host/misc-options-window.png), [DOS](dos/misc-options-window-139.png), [Linux](linux/misc-options-window.png)). It holds the About box's former choices (Santa and April Fools, and ROM Xfer from 1.38N), these check boxes and the Joypad1 defaults, saved in `zsnes.cfg` (`zsnesw.cfg` on Windows, `~/.zsnes/zsnesl.cfg` on Linux):

| Check box | Key | Default | Platforms |
| --- | --- | --- | --- |
| Show Internet Netplay | `ShowInternetNetplay` | on | Windows, DOS, Linux |
| Show Modem Netplay | `ShowModemNetplay` | DOS on, Windows and Linux off | Windows, DOS, Linux |
| Show IPX Netplay | `ShowIPXNetplay` | DOS on, Windows and Linux off | Windows, DOS, Linux |
| Don't use DirectX (restart) | `NoDirectX` | off | Windows |
| Don't Autodetect Sound | `NoSoundAutodetect` | off | DOS |
| Joypad1 Default Mode: Navigation, Mouse, Disabled (radio buttons) | `Joypad1Mode` (1, 2, 0) | Navigation | Windows, DOS, Linux |
| Joypad1 Turns Keyboard Off In: Navigation | `Joypad1NavigationNoKeyboard` | off | Windows, DOS, Linux |
| Joypad1 Turns Keyboard Off In: Mouse | `Joypad1MouseNoKeyboard` | on | Windows, DOS, Linux |

The NETPLAY menu lists only the kinds shown, one to three rows ([all three](host/netplay-menu-all-three.png)). With none shown it is ZSNES 1.51's NETPLAY menu: one greyed-out INTERNET row that does nothing when chosen ([ZSNES-N](host/netplay-menu-none.png), [ZSNES 1.51](host/netplay-menu-151.png), [DOS](dos/netplay-menu-none.png), [Linux](linux/netplay-menu-none.png)). The Joypad1 defaults apply when the program starts with Use Joypad1 ticked and when it is ticked; Select and Start still change the mode and keyboard input while it runs ([Joypad 1 controls](../joypad1.md#defaults-in-misc-options)). On DOS, Don't Autodetect Sound stops the Sound Blaster probe that runs when neither the configuration nor BLASTER gives the settings, and the Windows Sound System port and DMA search, both at start-up and when a device is chosen. Without WSSConfig, the WSS codec is expected at 530h on DMA 1. The DETECT button still detects. The underlined letters work as shortcuts: **M** opens the window from About, then **S**, **F**, **R**, **I**, **M**, **X**, **D** (Windows), **A** (DOS), **N**, **O** and **B** for the default mode, and **V** and **U** for the keyboard check boxes.

## IPX and modem netplay

The menus and command line are the DOS port's (`/I?xy`, `/MSxy`, `/MCxy <number>`, `/MDxy`, `/MExy`).

- **Windows**: IPX through Winsock `AF_IPX` (NWLink on NT, IPX/SPX on Windows 95, a NetWare IPX Winsock on Windows 3.1). Without one, the IPX window shows `UNABLE TO INIT IPX!` and `NO WINSOCK IPX (10047)`. Modem and null modem go through the Win32 communications API on COM1 to COM4.
- **Linux**: IPX through kernel `AF_IPX` where the kernel still has it (mainline Linux removed it in 4.18). Otherwise ZSNES-N uses DOSBox's IPX tunnel: it joins an IPXNET server (DOSBox `IPXNET STARTSERVER`) set in `IPXNetServer = host:port` in the configuration or `ZSNES_IPXNET`. Through that server it plays with DOS clients in DOSBox. With neither, the IPX window shows `NO IPX: SET IPXNETSERVER`. ZSNES-N is only a client; one DOSBox or another IPXNET server has to run the server. Modem and null modem use termios on `/dev/ttyS0` to `/dev/ttyS3` for COM1 to COM4. `ZSNES_SERIAL_DEVICE` names another device, such as `/dev/ttyUSB0`, because zsnes.cfg values are upper-cased.

## Tests

Scripts in `win32s/test` and `zsnes-1.37N`. Guests are QEMU (NT 3.1, Windows 95 RTM, WfW 3.11, OS/2 Warp 4.52 with WinOS/2). DOSBox-X is used for DOS, WfW display depths and the joystick. Linux runs in WSL2 (kernel 6.18, no IPX).

| Platform | Front end | Verified |
| --- | --- | --- |
| Windows 11 host | DirectX | Game ([screenshot](host/directx-front-end-game.png)), GUI, sound, TCP netplay with the host client, encrypted All and Data over TCP and UDP, `test-gui-video.ps1` (video modes, Misc Options radio choices restored after restart), `host-netmenu.ps1` (NETPLAY menu for all eight combinations of shown kinds; with none, the same pixels as ZSNES 1.51's menu: [ZSNES-N](host/netplay-menu-none.png), [1.51](host/netplay-menu-151.png)), Encryption window `CA ROOTS: WINDOWS STORE` ([screenshot](host/encryption-ca-roots-windows.png)), 20 right-button drags responsive with no hang (same as the regular build). |
| Windows 11 host | GDI | `DirectX=0`, `NoDirectX = 1` and a simulated DirectX failure each run the game ([fallback](host/directx-failure-fallback-game.png)). `host-joypad.ps1` in 1.37N to 1.39N: Misc Options saves Joypad1 Mouse as the default mode ([window](host/misc-options-joypad-mouse.png)), and after a restart Use Joypad1 starts in mouse mode, Select gives JOYPAD1 DISABLED. ([screenshot](host/joypad-default-mouse-select.png)) then NAVIGATION MODE, Start toggles the keyboard. NETPLAY menu with IPX, IPX without a Winsock IPX ([message](host/ipx-no-protocol-message.png)). |
| Windows NT 3.1 | GDI (24-bit, WINVBE refuses 16-bit DIBs) | Game, sound, keys, fullscreen, GUI. Netplay with the host over TCP and UDP (1.37N to 1.39N). Encrypted All over TCP and Data over UDP with ML-KEM groups, handshakes in 0.4 to 0.5 s. Null modem with Windows 95. |
| Windows 95 RTM | GDI | Game, sound, keys, fullscreen, GUI. Netplay 1.37N TCP, 1.38N UDP, 1.39N TCP and UDP, encrypted All (TCP and UDP) and Data (UDP), handshakes in 1.2 to 1.4 s. Null modem with NT 3.1. |
| WfW 3.11 + Win32s 1.25a | GDI, 8-bit output | Every depth from 256 colors and 320x240, with and without WinG, fullscreen, sound, keys, GUI, joystick detection. Under DOSBox-X: Misc Options from the keyboard, Joypad1 defaults saved ([screenshot](wfw311/misc-options-window.png)), Encryption window `CA ROOTS: CACERT.PEM (FALLBACK)` with a `CACERT.PEM` beside the program, as Win32s has no certificate store ([screenshot](wfw311/encryption-ca-roots-fallback.png)). Netplay 1.37N and 1.38N TCP, 1.38N UDP, 1.39N TCP, and with rollback off 1.39N UDP plus encrypted All (TCP) and Data (UDP). |
| WinOS/2 (OS/2 Warp 4.52) | GDI | Game ([screenshot](winos2/game-fallback-front-end.png)), keys, GUI, 8-bit mono sound when the device is free. Netplay 1.37N and 1.38N over TCP. |
| DOS (DOSBox-X) | | `test-dos-nopts.ps1` in 1.37N to 1.39N (keyboard only, through AUTOTYPE): Misc Options ([screenshot](dos/misc-options-window-139.png)), settings saved, Use Joypad1 starts in the saved Mouse mode ([screenshot](dos/joypad-default-mouse-select.png)). `test-dos-netmenu.ps1`: NETPLAY menu for all eight combinations ([none](dos/netplay-menu-none.png), [all three](dos/netplay-menu-all-three.png)). `test-dos-crypto.py`: curl's TLS 1.3 download from a server whose root is only in `CACERT.PEM`; with `--offline` (no curl) the built-in snapshot, `CACERT.BAK`, then `CACERT.PEM`. IPX and null modem with Linux, below. |
| Linux (WSL2) | SDL | `test-linux-gui.py`: Misc Options ([screenshot](linux/misc-options-window.png)), Internet as the only default kind, IPX after ticking it, saved setting, the 1.51 NETPLAY menu with no kinds ([screenshot](linux/netplay-menu-none.png)), Joypad1 default mode saved and applied in 1.37N to 1.39N, `CA ROOTS` line ([screenshot](linux/encryption-ca-roots.png)). `test-linux-crypto.py` (also with the VC6 probe on Windows, `--offline`): TLS to a peer whose root is only in `CACERT.PEM` (configuration directory or program directory), rejected by the built-in snapshot without the file. IPX with the DOS client through DOSBox-X's IPXNET server: both reach the chat window ([Linux](linux/ipxnet-chat-linux.png), [DOS](linux/ipxnet-chat-dos.png)). Null modem with the DOS client over DOSBox-X's nullmodem port and a pty: both reach the chat window ([Linux](linux/nullmodem-chat-linux.png), [DOS](linux/nullmodem-chat-dos.png)). |

## Random numbers on old Windows

1.39N seeds wolfSSL from BCryptGenRandom, RtlGenRandom or CryptGenRandom, then RDRAND, then timing entropy. Win32s, NT 3.1 and Windows 95 RTM have neither the system generators nor RDRAND. There the seed is timing entropy only: wolfSSL's memory-access timing source, collected once (256 bits, with wolfSSL's health tests) before the first netplay connection. Each seed is then SHA-256 of that pool, a counter and the CPU clock, and the pool is replaced by its own hash after every seed. Collecting the pool takes 13 to 42 s on the emulated machines, so it happens when netplay starts (before connecting), not during the handshake. The DLL probes do not show the Windows 3.1 "Cannot find" box.

## Limitations and gaps

- 1.39N cannot download CACERT.PEM. curl needs a newer compiler than VC6, as in the earlier VC6 package. A `CACERT.PEM` that you put in the program's directory is used instead of the built-in snapshot, and the Encryption window's **CA ROOTS** line shows which one is in use ([1.39N guide](../../zsnes-1.39N/README.md)). The `windows-x86-modern` package keeps the MSVC client with the download and AES-NI. That is its only remaining reason. CI builds that package; the Win32s build needs VC6 and is packaged locally (`win32s\build.ps1 -All`, then `python -B package-release.py windows-x86`).
- IPv6 has not been tested with this build.
- IPX on Windows was only tested without an IPX protocol (the message above). None of the guest images has NWLink or IPX/SPX installed.
- Dial-up modems were not tested; null modem was.
- Live joystick input needs a host game controller for DOSBox-X. Detection and centering were checked.
- On WfW under emulation, UDP netplay with rollback is too slow and the server times the client out. TCP, and UDP with rollback off, work.
- NT 3.1's WINVBE display driver refuses 16-bit DIBs, so output there is 24-bit.
- WinOS/2's sound device can be used by only one session at a time. If the WinOS/2 session restored at boot holds it, answer Ignore and the game runs without sound.

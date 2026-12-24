# ZSNES 1.39N2

- The DOS clients add an **OUTPUT** list to **Config > Sound**, with **SET** and **CONFIG** buttons. Besides Sound Blaster, ZSNES can play through PCI sound cards with the Mpxplay drivers used by SBEMU and VSBHDA: Intel HD Audio, AC97 (Intel ICH, nForce, SiS, VIA, CS5535), SB Live!, Audigy, X-Fi, Ensoniq, CMI, Cirrus Logic, Yamaha, Trident, ALS4000, C-Media Oxygen, ESS Allegro and EMU10K1X. It can also play through the PC speaker, an LPT DAC (Covox or Disney Sound Source), the Gravis Ultrasound and the Windows Sound System.
- **CONFIG** opens settings for the highlighted device: port, IRQ and DMA for Sound Blaster, Gravis Ultrasound and Windows Sound System, the PCI card number and the LPT port. They override `BLASTER` and `ULTRASND`, are saved in `zsnes.cfg`, and **DETECT** finds them on the hardware. Without `BLASTER` or saved settings, ZSNES detects the Sound Blaster at start-up. **Force 8-bit** moved into the Sound Blaster settings.
- Every output accepts all seven sampling rates. When a card cannot play the selected rate, ZSNES resamples to the nearest rate it can. A Sound Blaster 16 plays the 48000 Hz setting at 44100 Hz, its highest rate, instead of running slow.
- The **windows-x86** package is now the Win32s build. It runs on Windows 3.1 and Windows for Workgroups 3.11 with Win32s 1.25a, WinOS/2, Windows NT 3.1, Windows 95 and every later Windows. Where DirectX is installed it uses the original DirectX front end; otherwise it draws with GDI (WinG when installed) at any display depth from 256 colors, plays through waveOut and reads gamepads through the Windows joystick driver. `WIN32S\ZSNES3xW.EXE` are the same programs with 8.3 names, and the settings files keep their names. The MSVC client stays as **windows-x86-modern** for the CACERT.PEM download and AES-NI. See [the Win32s notes](docs/win32s/README.md).
- Windows and Linux add the DOS version's **IPX** and **modem / null modem** netplay. Windows uses the Windows IPX protocol (Winsock) and the COM ports. Linux uses kernel IPX or, without it, a DOSBox IPXNET server (`IPXNetServer = host:port`) to play with DOS clients, and termios serial ports. Both are hidden from the NETPLAY menu on Windows and Linux until you tick them in Misc Options.
- 1.39N encrypted netplay works on Windows NT 3.1, Win32s and Windows 95 over Winsock 1.1. Without a system random number source, ZSNES collects timing entropy once before the first connection.
- **Misc > About > Misc Options** (press **M**) opens the ZSNES-N Options window on DOS, Windows and Linux. It holds the former About choices (Santa, **April Fools** with an underlined F, and ROM Xfer), which netplay kinds the **NETPLAY** menu shows (Internet, Modem, IPX), Don't Use DirectX on Windows and Don't Autodetect Sound on DOS. With no kinds shown, the NETPLAY menu is the ZSNES 1.51 one: a single greyed-out INTERNET entry.
- Misc Options also sets how [Use Joypad1](docs/joypad1.md#defaults-in-misc-options) starts: radio buttons for the default mode (**Navigation**, **Mouse** or **Disabled**) and check boxes for turning GUI keyboard input off in navigation or mouse mode. The defaults keep the 1.39N1 behavior. They are saved in `zsnes.cfg`, `zsnesw.cfg` or `zsnesl.cfg`. Select and Start still change the mode and keyboard input while the program runs.
- 1.39N uses `CACERT.PEM` for the managed CA store whenever the file is there, in the configuration directory or next to the program, and the built-in snapshot only without it. This includes the builds that cannot download it (Windows with VC6 or Win32s, DOS without curl). The Encryption window shows the roots in use on a new **CA ROOTS** line.
- All four packages include 1.37N, 1.38N and 1.39N. The netplay protocol, client identifiers, executable names and About versions are unchanged.

See [Sound output](DOS.md#sound-output) for setup.

## v1.39N1

- Enable **Misc > GUI Opns > Use Joypad1** to control the GUI without a mouse, including on DOS without a mouse driver. **Select** cycles between navigation, mouse and disabled modes. **Start** toggles GUI keyboard input. A message at the bottom shows each change.
- In mouse mode, use the D-pad to move, **A** to click or drag, **B** to right-click, **X** for Escape, **Y** to speed up and **L/R** to scroll.
- Use the underlined letters for Fire Effect, Old Netplay UI, the newer About options, the public directory and encryption settings. Original 1.36 shortcuts keep their assignments.
- All four packages include 1.37N, 1.38N and 1.39N. The netplay protocol, client identifiers, executable names and About versions are unchanged.

See [Joypad 1 controls](docs/joypad1.md) and [GUI shortcuts](docs/shortcuts.md).

## v1.39N

- Use TLS 1.3 for TCP netplay or DTLS 1.3 for UDP netplay, with configurable cipher suites and hybrid key exchange.
- Send the encryption policy before the ROM-load command when creating or loading a public room.
- Use the managed CA bundle on DOS, as a fallback on Windows, or by selection on Windows and Linux. The Windows and Linux clients download CA updates automatically only when **Use CACERT.PEM** is enabled.
- The current Windows, Windows VC6, DOS, and Linux packages also include 1.37N and 1.38N. The VC6 package adds 1.39N with software AES and the embedded or local CA bundle, without CA downloads.

See the [1.39N guide](zsnes-1.39N/README.md) for configuration and build instructions.

## v1.38N

- Use the public ZLinker room selector, TCP and UDP netplay, and the merged ZBattle II directory. ZBattle II listings in the emulator are scoped to ZSNES.
- Browse server and waiting-game details, open `zsnes://` links, and follow cartridge transfers in a separate progress dialog.
- Use the 1.38N client for updated nickname admission, controller selection, and game and save transfers. The packages also include 1.37N as a separate executable.
- Load ZIP and gzip ROMs with bundled zlib 1.4. Choose PNG in the F1 snapshot menu to save a PNG screenshot.

Use separate writable emulator directories for different players on one machine. The Windows release has modern MSVC and VC6 builds. The Linux i386 package uses SDL 1.2.

The source release includes the 1.37N and 1.38N DOS build and test scripts. The [DOS guide](DOS.md) covers TCP and UDP Internet netplay, the 1.38N public lobby and ROM transfer, IPX, and modem play.

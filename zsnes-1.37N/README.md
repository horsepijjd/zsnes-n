# ZSNES 1.37N for Windows

Launch `zsnes137n.exe`. Start `../zlinker-rs/ZLinkerConsole.exe` on the host, choose **137** or **auto**, and connect everyone to the same server port. The first client selects the room's emulator version and sound configuration. Up to five emulators can play over TCP, UDP, or a mixture. UDP clients send and receive on one automatically assigned local port.

Give each player a separate emulator directory. Set `SaveDirectory` in that player's `zsnesw.cfg` to an existing writable directory. The lobby's SRAM owner supplies the starting battery save. SA-1 uses 128 KiB and battery-backed Super FX uses 64 KiB. The receiving client keeps its own battery save on disk.

## Movies, ROMs and display

Use **Misc → Movie Opn → Record** and **Stop**. Movies use the selected movie slot in the save directory. The recorder includes all five controller words and flushes the final frames on stop. Start offline playback with the same ROM and sound setting.

ZIP members and gzip ROMs decompress in memory. Stored and DEFLATE ZIP entries, numbered, alphabetic and Nintendo Super System split cartridges and matching embedded IPS files are supported. The netplay checksum uses the unpacked cartridge bytes after removing copier headers, before mapper changes or IPS patching. Use the same IPS patch on every client. The protocol retains its 16-bit checksum.

In the F1 menu, toggle the image format to **PNG**, then select **Save Snapshot**. PNG screenshots and compressed ROMs use the bundled zlib 1.4.

Under **Config → Video**, scroll past the legacy modes, select a preset, and click **Set**. Modes 33–39 open a **3× through 9× integer** window. Modes 40–43 open a **720p, 1080p, 1440p, or 2160p** window. Mode 44, **Desktop Int Full**, fills the primary display at its current resolution. For example, `zsnes137n.exe -v 34` starts a 4× window.

These modes center the largest whole scale that fits. Odd scales expand the regular 256-pixel image. Even scales expand the high-resolution renderer’s 512 individual dots. DirectDraw copies the finished image one-to-one. A 1080p desktop fits 4× with borders, and 2160p fits 9×. Fixed-multiple windows grow vertically when a game switches to 239-line overscan.

Under **Misc → About**, select **Auto**, **On**, or **Off** in the **Santa** and **April Fools** rows. Each row has its own radio group. **Misc → Save CFG** saves both choices immediately. In Auto mode each seasonal effect also accepts `auto`, `on` or `off` through its own environment variable. The default follows the Windows local calendar. Santa appears with snow on December 25. April 1 changes the window caption. To force snow and Santa for a launch from PowerShell, use the following settings.

```powershell
$env:ZSNES_SANTA = 'on'
$env:ZSNES_APRIL_FOOLS = 'off'
.\zsnes-1.37N\zsnes137n.exe
```

## Build and test

Run from the repository root in an x86 MSVC developer shell with a Windows SDK and NASM or Yasm. Initialize the pinned dependency with `git submodule update --init third_party/zlib`. The build statically links the C runtime and zlib 1.4. Pass an assembler path through `-Assembler`.

On an interactive Windows desktop, run `.\zsnes-1.37N\test-windows.ps1` to test both N releases, or pass `-Release 137` for 1.37N only. The suite builds the Rust server offline and needs Python 3. Use `-Client137` and `-Client138` to select freshly built or VC6 executables. It runs the pixel and GUI checks in sequence and exercises TCP and UDP state restore, headered 8 MiB ZIP cartridges, coprocessor SRAM, and five-controller movie playback.

```powershell
.\zsnes-1.37N\build.ps1 -Assembler yasm
.\zsnes-1.37N\test-native.ps1
.\zsnes-1.37N\test-window.ps1
.\zsnes-1.37N\test-window.ps1 -Overscan
.\zsnes-1.37N\test-window.ps1 -Modes 3,5 -Interpolation
.\zsnes-1.37N\test-window.ps1 -Modes 5 -Filter SuperEagle -Overscan
.\zsnes-1.37N\test-window.ps1 -Integer
.\zsnes-1.37N\test-window.ps1 -Integer -Overscan
.\zsnes-1.37N\test-gui-video.ps1
cargo test --manifest-path ../zlinker-rs/Cargo.toml --locked --offline
..\zlinker-rs\test-gui.ps1 -Version 137
$client = '.\zsnes-1.37N\zsnes137n.exe'
.\zsnes-1.36N\test-netplay.ps1 -ClientExe $client -Version 137 -Transport UDP
.\zsnes-1.36N\test-three-player.ps1 -ClientExe $client -Players 5 -Transport UDP -Macro -RecordMovie -ZipRom -CheckVideo -ImpairUdp
```

The window test reads a column of displayed pixels at the original size, at 431×319 and at 733×557. Its ROM draws alternating red and blue scanlines over a green backdrop. The test checks the first and last colors and counts the visible stripes in both 224-line and 239-line modes. Use `-Filter 2xSaI`, `-Filter SuperEagle` or `-Filter Super2xSaI` with mode 5 to check the doubled filters.

The integer test uses a Mode 5 ROM with different colors on adjacent high-resolution dots. It compares the visible horizontal and vertical center lines against the regular and high-resolution reference modes, including palette values, pixel widths and borders. The GUI test opens Video Config, checks every pixel in the bottom two rows, and checks each seasonal radio group before and after saving and restarting.

The multiplayer test generates its own ROM, reads the SNES controller registers and checks consecutive vblanks against each player's input script. Use `-Cartridge SA1` or `-Cartridge SuperFX` to verify the full cartridge save region. Use `-Transport Mixed`, `-Latency 8`, `-SramSource P2` or `-DisableRollback` to exercise other lobby settings. Native tests require Python 3.

## Linux and DOS builds

Initialize the zlib submodule as above. From the repository root, run `sh zsnes-1.37N/build-linux.sh` on Linux or `wsl.exe --exec sh zsnes-1.37N/build-linux.sh` from PowerShell. The build needs GCC with 32-bit libc, SDL 1.2 and X11 development files for i386, GNU Make, and Yasm or NASM. It links zlib 1.4 statically, writes `zsnes-1.37N/zsnes137n-linux`, and runs the command-line help as a startup check.

The Linux **Config → Video** menu includes 3× through 9× integer windows, 720p through 2160p integer presets, and desktop integer fullscreen. The software presets start at mode 4 in the standard SDL build. Select them by name in the menu or pass the mode number with `-v`. Fixed-scale windows adjust for 239-line overscan. Even scales use the doubled SNES raster for high-resolution modes. The integer presets use unfiltered pixels.

Run `sh test-linux.sh --gui --emulator-only` to test prebuilt clients on a Linux desktop, WSLg or Xvfb. The [Linux GUI test guide](LINUX-GUI.md) lists the optional netplay checks and screenshot settings.

See the [DOS guide](../DOS.md) for 1.37N and 1.38N DOS builds, DPMI options, netplay setup, and DOSBox-X tests. The DOS and SDL builds support PNG snapshots from the F1 menu.

## Security and compatibility

The SA-1 DMA and character-conversion paths bound each cartridge access. SPC700 TCLR1 uses the absolute address space. WRAM port accesses and restored SPC addresses are constrained to their emulated ranges. The historical report covers multiple defects. The two original upstream revision diffs were unavailable for comparison. [Debian report #792420](https://bugs.debian.org/cgi-bin/bugreport.cgi?bug=792420)

This is a 32-bit x86 Windows executable using the legacy DirectX interfaces. The release targets the Windows 5.01 PE subsystem. Runtime testing used the Windows host available for this checkout. Compatibility across historical Windows and DirectX versions remains unverified.

## 8 MiB cartridges and the VC6 build

ZSNES 1.36N through 1.38N share the 8 MiB ExLoROM, ExHiROM, and SA-1 cartridge code. The loader mirrors shorter extended images from their populated tail. The 1.37N and 1.38N tests also load headered images inside ZIP archives.

SA-1 keeps BW-RAM and character conversion scratch outside the ROM image. Save states retain the original BW-RAM offset format, and the loader checks restored windows against their backing store. The Windows suite exercises 4, 6, and 8 MiB SA-1 images and checks the upper ROM banks after BW-RAM writes and character conversion.

Run `.\zsnes-1.37N\build.ps1 -VC6 -Assembler yasm` from PowerShell to produce `zsnes137n-vc6.exe` alongside the regular executable. The build uses VC98 from `C:\MSVC600`, the DirectX headers and import libraries from Windows SDK 7.1A, and a static C runtime. ZIP and gzip decompression are built into the executable. It targets the Windows 4.0 GUI subsystem. DirectX and Windows system DLLs are still required.

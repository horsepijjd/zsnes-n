# ZSNES-N for DOS

ZSNES 1.37N through 1.39N support TCP and UDP netplay through ZLinker, as well as IPX, dial-up modem and null modem. DOS Internet netplay works with the Windows and SDL clients. Version 1.38N adds the public lobby, ROM transfer and `zsnes://` links passed on the command line. Version 1.39N adds encrypted netplay and the managed CA bundle. [1.39N guide](zsnes-1.39N/README.md)

| DOS executable | DPMI host |
| --- | --- |
| `zs137dos.exe`, `zs138dos.exe`, `zs139dos.exe` | Use an existing host or put `CWSDPMI.EXE` beside the program |
| `zs137cw.exe`, `zs138cw.exe`, `zs139cw.exe` | Includes the CWSDPMI stub |
| `zs137pm.exe`, `zs138pm.exe`, `zs139pm.exe` | Includes the PMODE/DJ stub |

Set `memsize=64` in DOSBox-X for the 1.39N PMODE/DJ build. The 1.39N CWSDPMI variant and plain executable with CWSDPMI were verified with 16 MiB of guest RAM.

## Using the GUI without a mouse

Open **Misc > GUI Opns**, press **U** to enable **Use Joypad1**, then press **Select** (Right Shift by default) for mouse mode. **Start** (Enter) toggles keyboard shortcuts and text input. See [Joypad 1 controls and messages](docs/joypad1.md) and [GUI keyboard shortcuts](docs/shortcuts.md).

## Build and package

Install Windows-hosted DJGPP, GNU Make for Windows, and NASM or Yasm. Run `git submodule update --init third_party/zlib` to initialize the pinned zlib 1.4 sources. Use paths to the extracted [Watt-32 source distribution](https://www.watt-32.net/) and to `src/obj` from the [original ZSNES 1.36 source archive](https://sourceforge.net/projects/zsnes/files/zsnes/ZSNES%201.36/). The build uses the original `dosbuff.o`, `ipx.o` and `zipx.o` because the ZSNES source snapshot contains those routines as objects. The script builds `libwatt.a` with DJGPP on first use. You can also point `-Watt32` at a tree with that library already built.

For the two self-contained DPMI variants, extract `CWSDSTUB.EXE` from `csdpmi7b.zip` and `PMODSTUB.EXE` from `pmode13b.zip`. The script builds a variant when its stub is available. [DJGPP package mirror](https://ftp.no.gpg4win.org/pub/djgpp/current/v2misc/)

Run from the ZSNES-N checkout. Substitute your tool and input paths.

```powershell
$inputs = @{
    Djgpp = 'C:\djgpp'
    Make = 'make'
    Assembler = 'nasm'
    Watt32 = 'C:\dos-tools\watt32'
    LegacyObjects = 'C:\dos-tools\zsnes-1.36\src\obj'
    CwsdStub = 'C:\dos-tools\cwsdpmi\bin\CWSDSTUB.EXE'
    PmodStub = 'C:\dos-tools\pmodedj\BIN\PMODSTUB.EXE'
}
.\zsnes-1.37N\build-dos.ps1 @inputs -Release 137 -OutputPath build\dos\zs137dos.exe
.\zsnes-1.37N\build-dos.ps1 @inputs -Release 138 -OutputPath build\dos\zs138dos.exe
.\zsnes-1.37N\build-dos.ps1 @inputs -Release 139 -OutputPath build\dos\zs139dos.exe
python -B package-release.py dos-x86
```

For 1.39N, initialize `third_party/wolfssl` and `third_party/curl` and install CMake and Python 3. The packager writes the nine executables, documentation, dependency revisions and SHA-256 file to `build/dos-packages/`. The ZSNES-N source archive includes the DOS port and test scripts. The executable ZIP is for local testing until redistribution terms for the linked Watt-32 and legacy IPX inputs are confirmed.

## Connect

Load your network adapter's DOS packet driver before using **Netplay → Internet**. Select **WATTCP.CFG** to use the file's network settings, **DHCP** to get an address automatically, or **STATIC** to enter an address, netmask, gateway and DNS server. On first launch, the client uses `WATTCP.CFG` if available and DHCP otherwise. **APPLY** restarts the network and writes the selected settings to `zsnes.cfg`. **SAVE WATTCP.CFG** saves the network settings to the file, preserving the packet-driver options.

For example, with an NE2000-compatible adapter at I/O base 300h and IRQ 3, a packet driver at interrupt 60h, and a configuration file in `C:\ZSNES`, use these commands.

```dos
NE2000 0x60 3 0x300
set WATTCP.CFG=C:\ZSNES
zs138cw
```

Use the **IPX** and **Modem** menus for those transports. Command-line options include `/ICCN2` for IPX, `/MSCN2` to wait for a modem call, `/MCCN2` to dial, and `/MDCN2` or `/MECN2` for controller 1 or 2 over null modem. With `L` in the fourth position, as in `/ICLN2 nick C:\ROMS\GAME.SFC`, that side loads the named ROM for both players.

## Test with DOSBox-X

Use a MinGW build of DOSBox-X with slirp networking and supply `NE2000.COM` for the Internet cases. Place `CWSDPMI.EXE` beside the plain builds. Build the Windows clients and build both servers with `cargo build --release --locked` in the sibling `zlinker-rs` checkout. To use builds in other directories, pass `-Client137`, `-Client138`, `-ServerExe` or `-PublicServerExe`.

Pass `-Release 139` and, if needed, `-Client139` to exercise the 1.39N builds, including ZIP-ROM room creation and mixed TCP/UDP play between two DOS guests.

```powershell
$dosbox = 'C:\dos-tools\dosbox-x\dosbox-x.exe'
$driver = 'C:\dos-tools\NE2000.COM'
.\zsnes-1.37N\test-dos.ps1 -Dir build\dos -DosBoxExe $dosbox -PacketDriver $driver
.\zsnes-1.37N\test-dos-legacy.ps1 -Mode IPX -ClientExe build\dos\zs138cw.exe -DosBoxExe $dosbox
```

The suite tests TCP, UDP, five players, cartridge and save transfers, movie playback, public rooms, IPX, and both modem modes. Run `test-dos-netui.ps1` with `-Exe`, `-DosBoxExe` and `-PacketDriver` on an interactive desktop to verify DHCP, static configuration and `WATTCP.CFG` through the menu. That test moves the mouse. For a mixed Windows, DOS and WSL game, build the SDL test client with `sh zsnes-1.37N/build-linux-test.sh 138 /path/to/zsnes138n-test` and pass `-LinuxPads`, `-LinuxClientExe` and `-LinuxServerExe` to `zsnes-1.36N/test-three-player.ps1`.

# ZSNES 1.38N

Run `zsnes138n.exe`, open **Netplay → Internet**, enter your nickname, server address and port, then click **Connect to Server**. Long hostnames and IPv6 addresses scroll horizontally in the address field. A fresh profile uses 44,100 Hz stereo sound. Your saved audio settings take precedence. Fire uses its own effect when Santa is enabled.

See the [DOS guide](../DOS.md) for the DOS build, Internet and legacy transports, and DOSBox-X tests.

## Public lobby

The public lobby appears inside the ZSNES GUI when the server identifies itself with `HELLO`. The title shows the connected address and port. The chat, game list, and selected game's details each have a ZSNES scrollbar. Select a row to read the full name, settings, and controller assignments below it. Click **Join**, double-click the row, or press Enter with the list focused. Enter in the chat entry sends your message. Tab switches between the entry and the list. **Misc → GUI Options → OLD NETPLAY UI** switches to chat-only mode immediately. Joining a room assigns a free controller and shows the room's controller and save controls. After leaving a loaded game, use the five lobby checkboxes to choose controllers for solo play. Use **Game → Load** to select a cartridge.

Type `/CREATE room name` or load a ROM from the public lobby to create a room. Type `/S` to start a ROM-assigned room, including a one-player game. Each client checks its local ROM before the server releases the save and checksum barriers. Use `/L` to leave. A duplicate nickname at login prompts for `/NICK newname`. An existing player who changes to an occupied nickname is disconnected. The separate zlinker-rs checkout documents the server commands and configuration in `PUBLIC.md`.

The public server measures a round trip and converts it to frames. For example, 100 ms is six frames at 60 Hz. Updated 1.38N clients exchange input every vblank when everyone in the room supports it. Rooms with older clients keep the legacy input cadence. Direct hosts estimate delay during the native handshake. You can still set a delay manually. See the [1.37N guide](../zsnes-1.37N/README.md) for save directories, movies, integer video modes and holiday settings.

## Command line and web links

```powershell
.\zsnes-1.38N\zsnes138n.exe /TCCN2 ALICE "C:\Games\SNES" play.example.org
.\zsnes-1.38N\zsnes138n.exe "zsnes://[::1]:7845/game/7"
.\zsnes-1.38N\zsnes138n.exe "zsnes://play.example.org:7845/game/7/udp"
```

Use `/UCCN2` for an ordinary UDP connection or `/TSCN2 ALICE "C:\Games\SNES"` to host directly. To open links from a browser, run `register-links.ps1` once under the Windows account that will launch the emulator. It registers the exact executable path. Running a link as a direct executable argument works without registration.

## Build and verify

In an x86 MSVC developer shell, run `.\zsnes-1.38N\build.ps1 -Assembler yasm`. Build DOS with `.\zsnes-1.37N\build-dos.ps1 -Release 138` and DJGPP. Build Linux with `sh zsnes-1.37N/build-linux.sh 138` and a 32-bit SDL 1.2 development environment.

The Linux SDL build uses the public lobby, ZBattle II lists and details, direct TCP and UDP handoff, latency estimate, ROM transfer, and progress controls. Linux accepts `zsnes://` links as arguments, for example `./zsnes-1.38N/zsnes138n-linux 'zsnes://play.example.org:7845/game/7/udp'`. The integer video presets are available under **Config → Video**. The [Linux GUI test guide](../zsnes-1.37N/LINUX-GUI.md) covers prebuilt clients, WSLg, and screenshot capture.

The Windows build produces `zsnes138n.exe`. The Linux build produces `zsnes138n-linux`, an i386 executable that needs the 32-bit SDL 1.2 runtime. The DOS build produces `zs138dos.exe` and requires DPMI to run.

Run `.\zsnes-1.37N\test-windows.ps1 -Release 138` from an x86 MSVC developer shell on an interactive Windows desktop with Python 3. The suite covers private TCP and UDP games, the public selector, IPv6 UDP links, both ZBattle II lists, direct ROM transfers and Esc returns, and five-player mixed transport with distinct input delays. Pass `-ScreenshotDir screenshots/zlinker` to capture the selector, directory, direct netplay and console checks.

```powershell
python ../zlinker-rs/test-public.py
python ../zlinker-rs/test-selector.py --screenshots screenshots/zlinker/selector
python ../zlinker-rs/test-directory.py
python ../ZBattle-II/test-windows.py --screenshots screenshots/zlinker/directory-and-p2p
.\zsnes-1.37N\test-gui-video.ps1 -ClientExe .\zsnes-1.38N\zsnes138n.exe -Check138Sound
.\zsnes-1.36N\test-three-player.ps1 -PublicRooms -IndividualDelay -Players 5 -Transport Mixed -ImpairUdp -Cartridge SA1 -SramSource P2 -Macro -ZipRom -RecordMovie -CheckVideo -ClientExe .\zsnes-1.38N\zsnes138n.exe -ServerExe ..\zlinker-rs\zlinker-rs.exe
```

## 8 MiB cartridges and the VC6 build

The Windows client supports ExLoROM, ExHiROM, and SA-1 cartridges up to 8 MiB, including headered images inside ZIP archives. The Windows suite checks mirrored extended ROM banks and verifies that SA-1 BW-RAM and character conversion preserve the upper cartridge banks. [Shared cartridge support and tests](../zsnes-1.37N/README.md#8-mib-cartridges-and-the-vc6-build)

Run `.\zsnes-1.38N\build.ps1 -VC6 -Assembler yasm` from PowerShell to produce `zsnes138n-vc6.exe` alongside the regular executable. The build uses VC98 from `C:\MSVC600`, the DirectX headers and import libraries from Windows SDK 7.1A, and a static C runtime. ZIP and gzip decompression are built into the executable. It targets the Windows 4.0 GUI subsystem. DirectX and Windows system DLLs are still required.

With `require_rom=true` in the server configuration, joining a room with an assigned ROM checks for the local file first. To join with a missing ROM, the room creator must enable `/ROM ON`, the server must allow transfers, and you must select **Misc > About > ROM XFER > On**. Received cartridges stay in memory. The check also applies to passworded joins and directory links.

A separate **ROM Transfer** dialog shows progress while sending or receiving a ROM. Select a server in the ZBattle II browser to display its address, user count and waiting-game count. Select a waiting game to show that server summary and scroll through the details of the game.

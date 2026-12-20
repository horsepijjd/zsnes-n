# ZSNES 1.39N1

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

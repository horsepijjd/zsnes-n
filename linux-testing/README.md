# ZSNES-N Linux testing

On x86-64 Ubuntu 24.04 or its WSL distribution, install the tools once.

```sh
sudo dpkg --add-architecture i386
sudo apt-get update
sudo apt-get install build-essential gcc-multilib nasm libsdl1.2-dev:i386 \
    zlib1g-dev:i386 libx11-dev:i386 file python3 curl cargo \
    xdotool x11-apps imagemagick xvfb xauth
```

From the `linux-testing` directory, run the tester.

```sh
./test.sh
```

The standalone bundle includes the ZSNES-N, zlinker-rs and ZBattle II sources. Inside a regular ZSNES-N checkout, the script looks for the server checkouts beside it. The runner builds missing executables on the first run and reuses them after that. `--no-build` requires prebuilt executables. `--emulator-only` runs the offline emulator GUI checks. `--headless` forces Xvfb.

With WSLg or an X11 desktop, the tester opens the actual emulator windows on the current display. The suite needs focus while it presses keys and clicks menus. It takes screenshots of the emulator windows and saves them in `linux-testing/screenshots`. The GUI tests use temporary profiles and loopback servers. The detailed GUI test guide is in `zsnes-1.37N/LINUX-GUI.md` in the ZSNES-N checkout.

Use `ZSNES137_CLIENT`, `ZSNES138_CLIENT` and `ZLINKER_SERVER` to point to existing builds. Use `ZLINKER_RS_DIR` and `ZBATTLE_II_DIR` for checkouts elsewhere. Use `ZSNES_SCREENSHOTS` to change the screenshot directory.

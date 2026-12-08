# ZSNES-N Linux testing

On x86-64 Ubuntu 24.04 or its WSL distribution, install the tools once.

```sh
sudo dpkg --add-architecture i386
sudo apt-get update
sudo apt-get install build-essential gcc-multilib nasm libsdl1.2-dev:i386 \
    libx11-dev:i386 file python3 \
    xdotool x11-apps imagemagick xvfb xauth
```

Install Rust and Cargo 1.85 or newer to build the two Rust servers. In a Git checkout, run `git submodule update --init third_party/zlib` from the repository root before building the clients. From the `linux-testing` directory, run the tester.

```sh
./test.sh
```

The standalone bundle includes the ZSNES-N, zlinker-rs and ZBattle II sources. Inside a regular ZSNES-N checkout, the script looks for the server checkouts beside it. The runner builds missing executables and the small SDL input helper once, then reuses them on later runs. `--no-build` requires prebuilt binaries, including the input helper. `--emulator-only` runs the offline emulator GUI checks. `--headless` forces Xvfb.

With WSLg or an X11 desktop, the tester opens real emulator windows on the current display. It starts from temporary profiles with the first-run reminder acknowledged. It sends mouse and keyboard events directly to the SDL event loop, independent of desktop focus, and saves screenshots under `linux-testing/screenshots`. The detailed GUI test guide is in `zsnes-1.37N/LINUX-GUI.md` in the ZSNES-N checkout.

Use `ZSNES137_CLIENT`, `ZSNES138_CLIENT`, `ZLINKER_SERVER` and `ZBATTLE_II_SERVER` to point to existing builds. Use `ZLINKER_RS_DIR` and `ZBATTLE_II_DIR` for checkouts elsewhere. Use `ZSNES_SCREENSHOTS` to change the screenshot directory.

## Prebuilt testing bundle

From the directory containing `ZSNES-N-Linux-Testing.tar.gz` and its extracted `linux-testing` folder, run the packaging script on x86-64 Ubuntu or WSL with the build dependencies above.

```sh
sh linux-testing/package-prebuilt.sh ZSNES-N-Linux-Testing.tar.gz
```

This creates `ZSNES-N-Linux-Testing-Prebuilt.tar.gz` with fresh 32-bit SDL builds of ZSNES-N 1.37 and 1.38, the SDL input helper, and 64-bit builds of ZLinker and the Rust ZBattle II directory.

On the test machine, install the Ubuntu 24.04 runtime dependencies.

```sh
sudo dpkg --add-architecture i386
sudo apt-get update
sudo apt-get install libsdl1.2debian:i386 zlib1g:i386 libx11-6:i386 \
    python3 xdotool x11-apps imagemagick xvfb xauth
```

Extract the prebuilt archive into a fresh directory and run `./test.sh --no-build` from `linux-testing`.

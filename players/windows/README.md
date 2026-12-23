# DisplaySK player: Windows 11 and 10 (x86_64)

The Qt application every desktop, phone and tablet shares ([`players/qt`](../qt/README.md)). A folder with
`displaysk-player.exe`, Qt and the other DLLs it needs: no installer. Keep the files together.

## Download

`displaysk-player-windows-x86_64.zip` in the [releases](https://github.com/OpenFairWind/DisplaySK/releases). Unpack it anywhere.

## Build

* On macOS or Linux, with Docker: `./build.sh` makes `build/dist/`. It is cross-compiled with MinGW-w64 and Fedora's Qt.
* On Windows, with [MSYS2](https://www.msys2.org/) (UCRT64 shell):
  ```sh
  pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-qt6-base git
  cmake -S ../qt -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPLAYER_BOARD=windows -DPLAYER_DEFAULT_TURN_WINDOW=1
  cmake --build build
  sh dist.sh build/displaysk-player.exe build/dist "$MINGW_PREFIX"    # the .exe with its DLLs
  ```

## Run

* Double-click it, or run `displaysk-player.exe --server 192.168.1.10:3000 --id nav`.
* Settings live in `%APPDATA%\DisplaySK\player.conf` (see `player.conf.example`). The token, the server chosen on the Settings screen and a display id set there (or by Rename in the editor) are kept in `%APPDATA%\DisplaySK\<id>\nvs.json`: a saved id is used instead of `--id` until **Firmware's** on Settings → Display id.
* To start it with Windows, put a shortcut in `shell:startup`, with `--fullscreen yes` for a dedicated screen.
* The console window shows the log, in the same format as the board's serial log.
* Windows manages Wi-Fi, so the Settings screen shows the address only.
* When Windows Firewall first asks, allow the player on private networks. mDNS needs UDP port 5353.
* Not supported: `dual = independent`. For two monitors, run two copies with `--output 0 --id a` and `--output 1 --id b`.
* Tested under Wine, and headless on a Windows runner in CI (see `players/README.md`); not yet by hand on a Windows PC.

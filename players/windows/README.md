# DisplaySK player: Windows 10/11 (x86_64)

`displaysk-player.exe` is a single file with no installer and no dependencies.

## Download

`displaysk-player-windows-x86_64.zip` in the [releases](https://github.com/OpenFairWind/DisplaySK/releases).

## Build

* On macOS or Linux, with Docker: `./build.sh` makes `build/displaysk-player.exe`. It is cross-compiled with MinGW-w64, with SDL2 linked in.
* On Windows, with [MSYS2](https://www.msys2.org/) (UCRT64 shell):
  ```sh
  pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja git
  cmake -S ../common -B build -G Ninja -DPLAYER_BOARD=windows -DPLAYER_BUNDLE_SDL=ON -DPLAYER_DEFAULT_TURN_WINDOW=1
  cmake --build build
  ```

## Run

* Double-click it, or run `displaysk-player.exe --server 192.168.1.10:3000 --id nav`.
* Settings live in `%APPDATA%\DisplaySK\player.conf` (see `player.conf.example`). The token, the server chosen on the Settings screen and a display id set there (or by Rename in the editor) are kept in `%APPDATA%\DisplaySK\<id>\nvs.json`: a saved id is used instead of `--id` until **Firmware's** on Settings → Display id.
* To start it with Windows, put a shortcut in `shell:startup`, with `--fullscreen yes` for a dedicated screen.
* The console window shows the log, in the same format as the board's serial log.
* Windows manages Wi-Fi, so the Settings screen shows the address only.
* When Windows Firewall first asks, allow the player on private networks. mDNS needs UDP port 5353.
* Not supported: `dual = independent`. For two monitors, run two copies with `--output 0 --id a` and `--output 1 --id b`.
* Tested under Wine only (see `players/README.md`), not yet on a real Windows machine.

# DisplaySK player: macOS (Intel)

Ready-built: `displaysk-player-macos-intel.zip` in the [releases](https://github.com/OpenFairWind/DisplaySK/releases). Or build it:

```sh
brew install cmake ninja      # with the Xcode command line tools, and Qt 6.8 (below)
./build.sh                    # -> build/displaysk-player and build/DisplaySK Player.app
./build/displaysk-player --server 192.168.1.10:3000 --id saloon
```

* This is the Qt application every desktop, phone and tablet shares ([`players/qt`](../qt/README.md)). The build needs Qt 6 for macOS: `~/Qt/6.8.3/macos` from the Qt installer or `aqt install-qt mac desktop 6.8.3 clang_64 -O ~/Qt`, or another kit named in `QT_ROOT_DIR`.
* The app has Qt inside and runs on macOS 12 or later. It has an ad-hoc signature only, so on another Mac you need to remove the quarantine flag first: `xattr -dr com.apple.quarantine "DisplaySK Player.app"`.
* On the first run, macOS asks for access to the local network (Signal K, mDNS): allow it.
* Settings live in `~/Library/Application Support/DisplaySK/player.conf`. The token, the server chosen on the Settings screen and a display id set there (or by Rename in the editor) are kept per display id in the same folder: a saved id is used instead of `--id` until **Firmware's** on Settings → Display id.
* To start it at login, add the app in System Settings → General → Login Items. To have it restarted if it stops, use the LaunchAgent instead: `cp ../common/org.openfairwind.displaysk.player.plist ~/Library/LaunchAgents/ && launchctl load ~/Library/LaunchAgents/org.openfairwind.displaysk.player.plist` (edit the path in it first).
* `turn-window = yes` (the default) opens a portrait window for a portrait layout. F11 toggles full screen, ⌘Q quits.
* macOS manages Wi-Fi, so the Settings screen shows the address only.
* Built and run under Rosetta on an Apple-silicon Mac (2026-12-23); not yet on an Intel Mac.

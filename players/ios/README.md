# DisplaySK player: iPhone and iPad (iOS, iPadOS)

One app for both, iOS or iPadOS 16 or later. It is the Qt application every desktop, phone and tablet shares
([`players/qt`](../qt/README.md), which also says what differs on a phone).

**iPhone**

<p>
<img src="../../docs/players/player-iphone-sail.png" width="150" alt="The Sail page on an iPhone">
<img src="../../docs/players/player-iphone-wind.png" width="150" alt="The Wind page on an iPhone">
<img src="../../docs/players/player-iphone-boat.png" width="150" alt="The Boat page on an iPhone">
<img src="../../docs/players/player-iphone-settings.png" width="150" alt="Settings on an iPhone">
</p>
<p>
<img src="../../docs/players/player-iphone-instruments.png" width="330" alt="The drawn widgets on an iPhone">
<img src="../../docs/players/player-iphone-autopilot.png" width="330" alt="The autopilot controls on an iPhone">
</p>

**iPad**

<p>
<img src="../../docs/players/player-ipad-sail.png" width="165" alt="The Sail page on an iPad">
<img src="../../docs/players/player-ipad-wind.png" width="165" alt="The Wind page on an iPad">
<img src="../../docs/players/player-ipad-boat.png" width="165" alt="The Boat page on an iPad">
<img src="../../docs/players/player-ipad-settings.png" width="165" alt="Settings on an iPad">
</p>
<p>
<img src="../../docs/players/player-ipad-instruments.png" width="330" alt="The drawn widgets on an iPad">
<img src="../../docs/players/player-ipad-autopilot.png" width="330" alt="The autopilot controls on an iPad">
</p>

*iPhone 16 Pro and iPad Pro 11" simulators, test data.*

## Install

Apple lets an app onto a device only when it is signed for it, and this one is not in the App Store. So either:

* **build it with your Apple ID** (a free one works, for 7 days at a time): `DEVELOPMENT_TEAM=<team id> ./build.sh device`,
  then install `build/device/DisplaySK.app` with Xcode → Window → Devices and Simulators; or
* sign `displaysk-player-ios.ipa` yourself. It is in the releases that have it (after 0.5.1), **unsigned**: it does
  not install as it is.

On the first start, allow access to the local network: without it the app finds no server.

## Use

* Tap the page title for Settings. The server is found by mDNS, or set it in Settings → Server.
* On an iPad the picture starts a little below the top edge, clear of the system's window controls.

## Build

Needs a Mac with Xcode, CMake, and Qt 6.8 for iOS and for macOS (`~/Qt/6.8.3/ios`, `~/Qt/6.8.3/macos`):

```sh
./build.sh simulator     # -> build/simulator/DisplaySK.app
./build.sh device        # -> build/device/DisplaySK.app and DisplaySK.ipa
```

Qt 6.8 has Intel libraries only for the simulator. On a Mac with Apple silicon that needs an iOS 18
simulator: iOS 26 simulators refuse the app. Real devices are not affected.

Tested in simulators only (iPhone 16 Pro and iPad Pro 11", iOS 18.4; 2026-12-23): start, own display id, layout and live
values, Settings by a scripted key. On 2026-12-26 also the pages above, by scripted keys, with the simulators turned to landscape before the start. The device build compiles. Not yet: a real iPhone or iPad, a finger on the screen, rotation
while it runs, background and return, mDNS, TLS, and iOS 26 or later.

# DisplaySK player: iPhone and iPad (iOS, iPadOS)

One app for both, iOS or iPadOS 16 or later. It is the Qt application every desktop, phone and tablet shares
([`players/qt`](../qt/README.md), which also says what differs on a phone).

<p>
<img src="../../docs/players/player-ios.png" width="180" alt="The Sail page on an iPhone">
<img src="../../docs/players/player-ipados.png" width="270" alt="The Sail page on an iPad">
</p>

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
values, Settings by a scripted key. The device build compiles. Not yet: a real iPhone or iPad, a finger on the screen, rotation,
background and return, mDNS, TLS, and iOS 26 or later.

# DisplaySK player: Android

A DisplaySK display on a phone or tablet, Android 9 or later, 64-bit ARM. It is the Qt application every
desktop, phone and tablet shares ([`players/qt`](../qt/README.md), which also says what differs on a phone).

**Phone**

<p>
<img src="../../docs/players/player-android-sail.png" width="150" alt="The Sail page on an Android phone">
<img src="../../docs/players/player-android-wind.png" width="150" alt="The Wind page on an Android phone">
<img src="../../docs/players/player-android-boat.png" width="150" alt="The Boat page on an Android phone">
<img src="../../docs/players/player-android-settings.png" width="150" alt="Settings on an Android phone">
</p>
<p>
<img src="../../docs/players/player-android-instruments.png" width="330" alt="The drawn widgets on an Android phone">
<img src="../../docs/players/player-android-autopilot.png" width="330" alt="The autopilot controls on an Android phone">
</p>

**Tablet**

<p>
<img src="../../docs/players/player-tablet-sail.png" width="165" alt="The Sail page on an Android tablet">
<img src="../../docs/players/player-tablet-wind.png" width="165" alt="The Wind page on an Android tablet">
<img src="../../docs/players/player-tablet-boat.png" width="165" alt="The Boat page on an Android tablet">
<img src="../../docs/players/player-tablet-settings.png" width="165" alt="Settings on an Android tablet">
</p>
<p>
<img src="../../docs/players/player-tablet-instruments.png" width="330" alt="The drawn widgets on an Android tablet">
<img src="../../docs/players/player-tablet-autopilot.png" width="330" alt="The autopilot controls on an Android tablet">
</p>

*Pixel 9a and Pixel Tablet emulators, test data.*

## Install

`displaysk-player-android-arm64.apk` in the releases that have it (after 0.5.1). It is not in Google Play: open the
file on the device and allow the installation, or `adb install displaysk-player-android-arm64.apk`.

Android updates an app only from an APK signed with the same key. When it refuses ("App not
installed"), remove the old one first. That also removes its display id and Signal K token.

## Use

* Tap the page title for Settings. Back closes Settings; on a page it leaves the app.
* The server is found by mDNS, or set it in Settings → Server.

## Build

Needs CMake, Ninja, JDK 17, the Android SDK (platform 35, build tools), NDK 26.1.10909125, and Qt 6.8 for Android and
for the computer:

```sh
sdkmanager 'platforms;android-35' 'build-tools;35.0.0' 'ndk;26.1.10909125'
aqt install-qt all_os android 6.8.3 android_arm64_v8a -O ~/Qt      # and the desktop kit
aqt install-qt all_os android 6.8.3 android_armv7 -O ~/Qt && chmod +x ~/Qt/6.8.3/android_armv7/bin/*   # only for armeabi-v7a
./build.sh                       # -> build/displaysk-player-arm64-v8a.apk
./build.sh x86_64 --debug        # for an emulator on an Intel computer, takes test arguments
```

`ANDROID_KEYSTORE`, `ANDROID_KEYSTORE_ALIAS` and `ANDROID_KEYSTORE_PASSWORD` sign it with your key; without
them it gets the computer's debug key. CI uses the repository secrets `ANDROID_KEYSTORE_BASE64`,
`ANDROID_KEYSTORE_ALIAS` and `ANDROID_KEYSTORE_PASSWORD`; without them, each release has a key of its own.

Tested on an emulator only (Android 15, arm64; 2026-12-23): layout and live values, taps, swipes, Settings, Back, rotation,
background and return. On 2026-12-26 a phone and a tablet emulator showed the pages above, changed by scripted keys. Not yet on a real device, nor mDNS or TLS on Android.

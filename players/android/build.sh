#!/bin/sh
# DisplaySK player for Android 9 or later (phones, tablets), the Qt application (players/qt).
#   ./build.sh [arm64-v8a|armeabi-v7a|x86_64] [--debug]   -> build/displaysk-player-<abi>[-debug].apk
# Needs CMake, Ninja, JDK 17 (JAVA_HOME), the Android SDK (ANDROID_SDK_ROOT) with platform 35,
# build-tools and NDK 26.1.10909125, and Qt 6.8 for Android and for this computer
# (~/Qt/6.8.3/android_arm64_v8a and ~/Qt/6.8.3/macos or gcc_64; or QT_ROOT_DIR and QT_HOST_PATH).
# Signed with your key when ANDROID_KEYSTORE, ANDROID_KEYSTORE_ALIAS and ANDROID_KEYSTORE_PASSWORD
# are set, else with this computer's Android debug key. Android updates an installed app only from
# an APK signed with the same key. --debug: an app that takes test arguments (players/qt/README.md).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../qt/build-qt.sh"
ABI=arm64-v8a; TYPE=Release; SUFFIX=""
for a in "$@"; do
  case "$a" in --debug) TYPE=Debug; SUFFIX=-debug ;; *) ABI=$a ;; esac
done
case "$ABI" in
  arm64-v8a) KIT=android_arm64_v8a ;; armeabi-v7a) KIT=android_armv7 ;; x86_64) KIT=android_x86_64 ;;
  *) echo "ABI: arm64-v8a, armeabi-v7a or x86_64"; exit 2 ;;
esac
QT=$(find_qt $KIT)
if [ -z "$QT_HOST_PATH" ]; then
  for h in linux_gcc_arm64 gcc_64 macos; do
    [ -d "$QT/../$h" ] && QT_HOST_PATH=$(cd "$QT/../$h" && pwd)
  done
fi
[ -n "$QT_HOST_PATH" ] || { echo "set QT_HOST_PATH: Qt for this computer, the same version as $QT"; exit 1; }
SDK=${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Library/Android/sdk}}
NDK=${ANDROID_NDK_ROOT:-$SDK/ndk/26.1.10909125}
[ -d "$NDK" ] || { echo "no NDK at $NDK: sdkmanager 'ndk;26.1.10909125'"; exit 1; }
JDK17=/opt/homebrew/opt/openjdk@17/libexec/openjdk.jdk/Contents/Home
if [ -z "$JAVA_HOME" ] && [ -d "$JDK17" ]; then JAVA_HOME=$JDK17; fi
if [ -n "$JAVA_HOME" ]; then export JAVA_HOME; PATH=$JAVA_HOME/bin:$PATH; fi
B=$HERE/build/$ABI$SUFFIX
APK=$HERE/build/displaysk-player-$ABI$SUFFIX.apk
build_qt "$QT/bin/qt-cmake" "$B" -G Ninja -DCMAKE_BUILD_TYPE=$TYPE -DQT_HOST_PATH="$QT_HOST_PATH" \
  -DANDROID_SDK_ROOT="$SDK" -DANDROID_NDK_ROOT="$NDK" \
  -DPLAYER_BOARD=android -DPLAYER_DEFAULT_FULLSCREEN=1 -DPLAYER_DEFAULT_TURN_WINDOW=1
cmake --build "$B" --parallel --target apk
RAW=$(find "$B" -name '*.apk' -path '*/build/outputs/*' | head -1)
[ -n "$RAW" ] || { echo "no APK in $B"; exit 1; }
BT=$SDK/build-tools/$(ls "$SDK/build-tools" | sort -V | tail -1)
if [ -n "$ANDROID_KEYSTORE" ]; then
  KEY=$ANDROID_KEYSTORE; KA=$ANDROID_KEYSTORE_ALIAS; KS_PASS=$ANDROID_KEYSTORE_PASSWORD; WHO="your key"
else
  KEY=$HOME/.android/debug.keystore; KA=androiddebugkey; KS_PASS=android; WHO="the debug key"
  if [ ! -f "$KEY" ]; then
    mkdir -p "$HOME/.android"
    keytool -genkeypair -keystore "$KEY" -alias $KA -storepass $KS_PASS -keypass $KS_PASS -keyalg RSA -keysize 2048 \
      -validity 10000 -dname "CN=Android Debug,O=Android,C=US"
  fi
fi
export KS_PASS
"$BT/zipalign" -f -p 4 "$RAW" "$APK"
"$BT/apksigner" sign --ks "$KEY" --ks-key-alias "$KA" --ks-pass env:KS_PASS "$APK"
rm -f "$APK.idsig"
"$BT/apksigner" verify "$APK"
echo "built: $APK (signed with $WHO)"

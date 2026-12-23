#!/bin/sh
# DisplaySK player for iPhone and iPad, one app for both (iOS and iPadOS 16 or later), the Qt
# application (players/qt). On a Mac with Xcode, CMake and Qt 6.8 for iOS (~/Qt/6.8.3/ios, with
# ~/Qt/6.8.3/macos; or QT_ROOT_DIR and QT_HOST_PATH).
#   ./build.sh simulator   -> build/simulator/DisplaySK.app (runs in the iOS Simulator)
#   ./build.sh device      -> build/device/DisplaySK.app and DisplaySK.ipa. With DEVELOPMENT_TEAM=<team id>
#                             signed for your own devices; without it unsigned (sign it before installing)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../qt/build-qt.sh"
WHAT=${1:-simulator}
QT=$(find_qt ios)
HOST=${QT_HOST_PATH:-$(dirname "$QT")/macos}
SIGN="CODE_SIGNING_ALLOWED=NO"; SIGNED=unsigned
case "$WHAT" in
  simulator) SDK=iphonesimulator; ARCH=x86_64; DEST="generic/platform=iOS Simulator" ;;   # Qt 6.8 has no arm64 simulator libraries
  device) SDK=iphoneos; ARCH=arm64; DEST="generic/platform=iOS"
    if [ -n "$DEVELOPMENT_TEAM" ]; then
      SIGN="DEVELOPMENT_TEAM=$DEVELOPMENT_TEAM CODE_SIGN_STYLE=Automatic -allowProvisioningUpdates"; SIGNED=signed
    fi ;;
  *) echo "usage: $0 simulator|device"; exit 2 ;;
esac
OUT=$HERE/build/$WHAT
build_qt "$QT/bin/qt-cmake" "$OUT/qt" -G Xcode -DQT_HOST_PATH="$HOST" -DCMAKE_OSX_SYSROOT=$SDK -DCMAKE_OSX_ARCHITECTURES=$ARCH \
  -DPLAYER_BOARD=ios -DPLAYER_DEFAULT_FULLSCREEN=1 -DPLAYER_DEFAULT_TURN_WINDOW=1
xcodebuild -quiet -project "$OUT/qt/displaysk_player_qt.xcodeproj" -scheme displaysk-player -configuration Release \
  -sdk $SDK -derivedDataPath "$OUT/derived" -destination "$DEST" ARCHS=$ARCH ONLY_ACTIVE_ARCH=NO $SIGN build
APP=$OUT/qt/Release-$SDK/DisplaySK.app
rm -rf "$OUT/DisplaySK.app"
cp -R "$APP" "$OUT/DisplaySK.app"
echo "built: $OUT/DisplaySK.app"
if [ "$WHAT" = device ]; then
  T=$(mktemp -d)
  mkdir "$T/Payload"
  cp -R "$OUT/DisplaySK.app" "$T/Payload/"
  rm -f "$OUT/DisplaySK.ipa"
  (cd "$T" && zip -qry "$OUT/DisplaySK.ipa" Payload)
  rm -rf "$T"
  echo "built: $OUT/DisplaySK.ipa ($SIGNED)"
fi

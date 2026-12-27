#!/bin/sh
# The Android player as it is installed (a release APK takes no test arguments): it finds the
# Signal K server by mDNS and shows the layout. The announcement comes from a small program
# running inside the emulator, so that it stays there: refused on a real device.
#   mdns-android.sh <apk> <out dir> <port on this computer of a server with the plugin>
# ADB= names another adb, ANDROID_SERIAL the emulator. The app is installed again, without its data.
set -u
APK=$1; OUT=$2; PORT=$3
HERE=$(cd "$(dirname "$0")" && pwd)
ID=org.openfairwind.displaysk.player
ADB=${ADB:-adb}
NDK=${ANDROID_NDK_ROOT:-${ANDROID_SDK_ROOT:-$HOME/Library/Android/sdk}/ndk/26.1.10909125}
mkdir -p "$OUT"
[ "$($ADB shell getprop ro.boot.qemu | tr -d '\r')" = 1 ] || { echo "not an emulator: real displays on its network would find this server"; exit 2; }
case "$($ADB shell getprop ro.product.cpu.abi)" in arm64*) T=aarch64-linux-android28 ;; x86_64*) T=x86_64-linux-android28 ;; *) echo "which CPU?"; exit 2 ;; esac
"$(ls "$NDK"/toolchains/llvm/prebuilt/*/bin/clang | head -1)" --target=$T -D_GNU_SOURCE -Wall "$HERE/mdns-responder.c" -o "$OUT/mdns-responder" || exit 1
$ADB push "$OUT/mdns-responder" /data/local/tmp/ > /dev/null
$ADB shell chmod 755 /data/local/tmp/mdns-responder
$ADB shell /data/local/tmp/mdns-responder _signalk-ws 10.0.2.2 "$PORT" < /dev/null > "$OUT/responder.log" 2>&1 &
trap '$ADB shell pkill -f mdns-responder; $ADB shell rm -f /data/local/tmp/mdns-responder; $ADB shell am force-stop $ID' EXIT
$ADB uninstall $ID > /dev/null 2>&1
$ADB install -r "$APK" || exit 1
$ADB logcat -c
$ADB shell am start -W -n $ID/$ID.PlayerActivity
log() { $ADB logcat -d -s displaysk:V libc:F DEBUG:F AndroidRuntime:E 2>/dev/null; }
i=0
until log | grep -q 'new layout: '; do
  i=$((i + 1))
  [ $i -lt 40 ] || { echo "FAIL: no layout"; cat "$OUT/responder.log"; log; exit 1; }
  sleep 1
done
sleep 4
$ADB exec-out screencap -p > "$OUT/screen.png"
log > "$OUT/player.log"
grep 'by mDNS\|new layout' "$OUT/player.log"
grep -q "by mDNS: 10.0.2.2:$PORT" "$OUT/player.log" || { echo "FAIL: another server"; exit 1; }
echo "mDNS test passed"

#!/bin/sh
# smoke-ios.sh in a new iPhone and a new iPad simulator, deleted afterwards: the simulators
# already on the Mac are not used (CI, on GitHub's Macs and on our own).
#   smoke-ios-temp.sh <DisplaySK.app> <out dir>      -> <out dir>/iPhone, <out dir>/iPad
# Needs an iOS 18 runtime: Qt 6.8 has x86_64 simulator libraries only, which iOS 26 no longer runs.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
APP=$1; OUT=$2
SIM=""
cleanup() {
  [ -n "$SIM" ] || return 0
  xcrun simctl shutdown "$SIM" >/dev/null 2>&1 || true
  xcrun simctl delete "$SIM" || true
  SIM=""
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
for KIND in iPhone iPad; do
  PICK=$(xcrun simctl list runtimes available -j | python3 -c '
import json, sys
rs = [r for r in json.load(sys.stdin)["runtimes"] if r["identifier"].split(".")[-1].startswith("iOS-18-")]
if not rs: sys.exit("no iOS 18 simulator runtime")
r = max(rs, key=lambda r: [int(n) for n in r["version"].split(".")])
print(next(d["identifier"] for d in r["supportedDeviceTypes"] if d["productFamily"] == sys.argv[1]), r["identifier"])' $KIND)
  SIM=$(xcrun simctl create "DisplaySK CI $KIND" ${PICK% *} ${PICK#* })
  echo "$KIND: $PICK $SIM"
  xcrun simctl boot "$SIM"
  xcrun simctl bootstatus "$SIM"
  sh "$HERE/smoke-ios.sh" "$APP" "$SIM" "$OUT/$KIND"
  cleanup
done

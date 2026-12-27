#!/bin/sh
# A fixed address instead of DHCP, set by keyboard on the Settings screen of the emulated board (see run.sh):
#   address.sh <player.py> <out dir> <host:port of demo/run.sh>
# DHCP first, then 10.0.2.50 typed in (a wrong gateway is refused), used at once and after a
# restart, and back to DHCP. Each time the display must connect to the server again.
set -u
BIN=$1; OUT=$2; SERVER=$3
mkdir -p "$OUT"
LOG="$OUT/player.log"
fail() { echo "FAIL: $1"; tail -60 "$LOG"; exit 1; }
# keys (hid_boot.h): 258 F2, 18 Down, 17 Up, 19 Right, 9 Tab, 10 Enter, 8 Backspace, 27 Esc
open_address() { echo 'key 258'; echo 'wait 1000'; echo 'key 18'; echo 'key 19'; echo 'key 17'; echo "snap $OUT/$1.ppm"; echo 'key 10'; echo 'wait 500'; }
clear_field() { for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do echo 'key 8'; done; }
{
  echo 'wait 7000'
  open_address home
  echo "snap $OUT/dhcp.ppm"
  echo 'key 19'; echo 'key 10'; echo 'wait 300'                 # Static: starts from the router's values
  clear_field; echo 'text 10.0.2.50'
  echo 'key 10'; echo 'key 10'                                  # on to the mask, the gateway
  clear_field; echo 'text 192.168.7.1'
  echo 'key 10'; echo 'key 10'; echo 'wait 300'                 # DNS, save: refused, back in the gateway
  echo "snap $OUT/refused.ppm"
  clear_field; echo 'text 10.0.2.2'
  echo 'key 10'; echo 'key 10'; echo 'wait 6000'
  echo "snap $OUT/fixed.ppm"
  echo 'key 27'
  echo restart; echo 'wait 7000'
  open_address home2
  echo "snap $OUT/saved.ppm"
  echo 'key 17'; echo 'key 19'; echo "snap $OUT/tomode.ppm"
  echo 'key 10'; echo 'wait 300'; echo "snap $OUT/dhcp2.ppm"
  echo 'key 17'; echo "snap $OUT/tosave.ppm"; echo 'key 10'; echo 'wait 6000'
  echo quit
} > "$OUT/script"
"$BIN" --server "$SERVER" --id address --data-dir "$OUT/data" --test-stdin yes < "$OUT/script" > "$LOG" 2>&1 || fail "exit status $?"
# the addresses and connections, in order
grep -oE 'net: ethernet: (fixed address [0-9.]+, mask [0-9.]+, gateway [0-9.]+, DNS [0-9.]+|address from DHCP)|net: ethernet IP [0-9.]+|sk: connected$' "$LOG" > "$OUT/got"
cat > "$OUT/want" <<END
net: ethernet IP 10.0.2.15
sk: connected
net: ethernet: fixed address 10.0.2.50, mask 255.255.255.0, gateway 10.0.2.2, DNS 10.0.2.3
net: ethernet IP 10.0.2.50
sk: connected
net: ethernet: fixed address 10.0.2.50, mask 255.255.255.0, gateway 10.0.2.2, DNS 10.0.2.3
net: ethernet IP 10.0.2.50
sk: connected
net: ethernet: address from DHCP
net: ethernet IP 10.0.2.15
sk: connected
END
diff "$OUT/want" "$OUT/got" || fail "not the addresses and connections expected"
echo "address OK"

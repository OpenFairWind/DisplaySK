#!/bin/sh
# Protects the SD card of a Raspberry Pi whose power is simply cut (Raspberry Pi OS bookworm or later).
#   sudo sh protect-sd.sh on       the card becomes read-only; the system works on a copy in memory. Restarts the Pi
#   sudo displaysk-protect-sd off  the card can be written again, for updates. Restarts the Pi
#   sudo displaysk-protect-sd save now, not within 30 s: keep what the display's Settings changed
#   displaysk-protect-sd status
# While it is on, a timer looks every 30 s for changes in KEEP (display settings, Signal K token, Wi-Fi)
# and writes only those to the card, which is writable just for that moment. Anything else changed on the
# Pi is gone at the next start. Uses overlayroot, as raspi-config's "Overlay File System" does.
KEEP="/var/lib/displaysk /var/lib/displaysk-* /etc/displaysk /etc/systemd/system/displaysk-player.service.d
 /etc/netplan /etc/NetworkManager/system-connections"
RO=/media/root-ro
BOOT=/boot/firmware
SELF=/usr/local/sbin/displaysk-protect-sd
UNITS=/etc/systemd/system
TIMERS="apt-daily.timer apt-daily-upgrade.timer man-db.timer"   # they would fill the memory

die() { echo "protect-sd: $*" >&2; exit 1; }
active() { [ "$(findmnt -no FSTYPE / | tail -1)" = overlay ] && findmnt "$RO" >/dev/null; }
remount() { mount --options-source disable -o "remount,$1" "$2"; }   # as told, whatever fstab says
root() { [ "$(id -u)" = 0 ] || die "run with sudo"; }
closed() {   # card read-only again
  sync
  # the overlay remembers the files just replaced, and the kernel refuses until they are forgotten
  for i in 1 2 3 4 5 6 7 8 9 10; do echo 2 > /proc/sys/vm/drop_caches; remount ro "$RO" 2>/dev/null && return 0; sleep 1; done
  die "the card is still writable: restart the Pi"
}
# contents, owner and mode; not times: the player rewrites its file at every start
copy() { rsync -rlpgoRc --delete "$@" "$RO/"; }

save() {
  root; active || die "the card is not protected: nothing to do"
  exec 9>/run/displaysk-protect-sd.lock; flock 9
  set --; for d in $KEEP; do [ -d "$d" ] && set -- "$@" "$d"; done
  [ $# -gt 0 ] || return 0
  c=$(copy -ni "$@"); [ -n "$c" ] || return 0
  remount rw "$RO" || die "cannot open the card for writing"
  trap closed EXIT; trap 'exit 1' INT TERM
  copy --delay-updates "$@"; r=$?
  # no clock on a Pi: the next start without a network begins at this time
  touch "$RO/var/lib/systemd/timesync/clock" 2>/dev/null
  trap - EXIT; closed
  [ $r = 0 ] || die "not everything was saved (rsync $r)"
  n=$(echo "$c" | awk '{print $2}' | tr '\n' ' ')
  if [ -t 1 ]; then echo "saved on the card: $n"; else echo "<5>saved on the card: $n"; fi   # <5>: notice, in the journal
}

on() {
  root; active && { echo "already protected"; exit 0; }
  [ "$(findmnt -no FSTYPE /)" = ext4 ] && [ -f "$BOOT/cmdline.txt" ] || die "needs Raspberry Pi OS (bookworm or later) on an ext4 card"
  [ "$(awk '/MemTotal/ {print $2}' /proc/meminfo)" -gt 400000 ] || die "needs 512 MB of memory"
  command -v rsync >/dev/null && dpkg -s overlayroot 2>/dev/null | grep -q '^Status: .* installed' ||
    { apt-get update && apt-get install -y --no-install-recommends overlayroot rsync; } || die "overlayroot is not installed: nothing was changed"
  # never restart into a start-up image that cannot do it
  for i in "/boot/initrd.img-$(uname -r)" "$BOOT"/initramfs*; do
    [ -f "$i" ] || continue
    l=$(lsinitramfs "$i") || die "cannot read $i"
    case $i in $BOOT/*) case $l in *"modules/$(uname -r)/"*) ;; *) continue ;; esac ;; esac
    case $l in *scripts/init-bottom/overlayroot*) ;; *) die "$i has no overlayroot: nothing was changed" ;; esac
    case $l in *fs/overlayfs/overlay.ko*) ok=1 ;; *) die "$i has no overlay module: nothing was changed" ;; esac
  done
  [ "$ok" = 1 ] || die "no start-up image for this kernel: nothing was changed"

  [ "$(readlink -f "$0")" = "$SELF" ] || install -m 755 "$0" "$SELF"
  # swap in compressed memory only: a swap file would be copied to memory
  if [ -d /etc/rpi ]; then mkdir -p /etc/rpi/swap.conf.d; printf '[Main]\nMechanism=zram\n' > /etc/rpi/swap.conf.d/90-displaysk-sd.conf
  elif [ -f /etc/dphys-swapfile ]; then systemctl disable --now dphys-swapfile; fi
  systemctl mask $TIMERS
  cat > $UNITS/displaysk-protect-sd.service <<X
[Unit]
Description=Keep DisplaySK settings on the read-only SD card
ConditionPathIsMountPoint=$RO

[Service]
Type=oneshot
ExecStart=$SELF save
LogLevelMax=notice
X
  cat > $UNITS/displaysk-protect-sd.timer <<X
[Unit]
Description=Look for changed DisplaySK settings

[Timer]
OnBootSec=30
OnUnitInactiveSec=30
AccuracySec=5

[Install]
WantedBy=timers.target
X
  systemctl daemon-reload; systemctl enable displaysk-protect-sd.timer
  [ -f /etc/fstab.before-protect-sd ] || cp -p /etc/fstab /etc/fstab.before-protect-sd
  cp -p "$BOOT/cmdline.txt" "$BOOT/cmdline.before-protect-sd.txt"
  awk -v b="$BOOT" '!/^#/ && $2 == b && $4 !~ /(^|,)ro(,|$)/ {$4 = $4 ",ro"} {print}' /etc/fstab > /etc/fstab.new && [ -s /etc/fstab.new ] && mv /etc/fstab.new /etc/fstab || die "cannot change /etc/fstab"
  sed -i '1s/^/overlayroot=tmpfs /' "$BOOT/cmdline.txt"
  sync
  echo "The card will be read-only after the restart. Restarting in 5 s ..."; sleep 5; systemctl reboot
}

off() {
  root; R=
  if active; then save; R=$RO; remount rw "$BOOT" && remount rw "$RO" || die "cannot open the card for writing"; fi
  sed -i 's/overlayroot=tmpfs *//' "$BOOT/cmdline.txt"
  awk -v b="$BOOT" '!/^#/ && $2 == b {sub(/,ro$/, "", $4); sub(/,ro,/, ",", $4)} {print}' "$R/etc/fstab" > "$R/etc/fstab.new" && [ -s "$R/etc/fstab.new" ] && mv "$R/etc/fstab.new" "$R/etc/fstab"
  rm -f "$R/etc/rpi/swap.conf.d/90-displaysk-sd.conf"
  for t in $TIMERS; do [ "$(readlink "$R$UNITS/$t")" = /dev/null ] && rm -f "$R$UNITS/$t"; done
  rm -f "$R$UNITS/timers.target.wants/displaysk-protect-sd.timer"
  sync
  echo "The card will be writable after the restart: shut down before cutting the power. Restarting in 5 s ..."; sleep 5; systemctl reboot
}

status() {
  if active; then echo "protected: the card is read-only, changes stay in memory"; else echo "NOT protected: shut down before cutting the power"; fi
  findmnt -no OPTIONS "$RO" 2>/dev/null | sed 's/,.*//; s/^/card (system): /'
  findmnt -no OPTIONS "$BOOT" | sed 's/,.*//; s/^/card (boot):   /'
  active && df -h / | awk 'NR == 2 {print "changes in memory: " $3 " of " $2}'
  [ "$(cat /sys/block/zram0/backing_dev 2>/dev/null || echo none)" = none ] || echo "swap still writes to a file"
  return 0
}

case $1 in on|off|save|status) "$1" ;; *) sed -n '2,6p' "$0"; exit 2 ;; esac

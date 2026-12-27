#!/bin/bash
# protect-sd.sh on a pretend protected Raspberry Pi: an ext4 image, read-only, under an overlay, as overlayroot
# mounts it. "save" and "off", then "update", then "cut": the card as a power cut would leave it, copied again and
# again while "save" and "update" write to it (what the card had not been given yet is lost; a card that loses or
# reorders what it was given is not covered). Not covered: "on" with a real start-up image, and the restart.
#   players/common/test/protect-sd.sh      needs Docker (a privileged container; nothing outside it is touched)
if [ "$1" != --inside ]; then
  C=$(cd "$(dirname "$0")/.." && pwd)
  docker build -q --platform linux/arm64 -t displaysk-build:arm64 -f "$C/docker/Dockerfile.linux" "$C/docker" >/dev/null || exit 1
  for part in save update cut; do
    docker run --rm --privileged --platform linux/arm64 -v "$C:/p:ro" displaysk-build:arm64 bash /p/test/protect-sd.sh --inside $part || r=1
  done
  [ -z "$r" ] && echo "protect-sd tests passed"
  exit ${r:-0}
fi
ck() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; : > /failed; fi; }

# the pretend Pi: /m, its card below at /m/media/root-ro
set -e; apt-get install -y rsync >/dev/null 2>&1 || { apt-get update >/dev/null; apt-get install -y rsync >/dev/null; }
if [ "$2" = cut ]; then mkdir /ram; mount -t tmpfs -o size=2500m r /ram; truncate -s 96M /ram/img; ln -s /ram/img /img; else truncate -s 400M /img; fi
mkfs.ext4 -q /img; mkdir -p /low /rw /m; mount -t tmpfs t /rw; mkdir /rw/u /rw/w; mount -o loop /img /low
mkdir -p /low/{usr,etc,var,proc,sys,dev,run,tmp,media/root-ro,boot/firmware}; ln -s usr/bin /low/bin; ln -s usr/lib /low/lib; ln -s usr/sbin /low/sbin
mkdir -p /low/usr/bin /low/usr/lib /low/usr/sbin
for b in tr sh bash rsync findmnt mount awk cat sync sleep flock id tail grep sed touch df readlink rm mv ls ln mkdir; do p=$(readlink -f $(command -v $b)); cp $p /low/usr/bin/$b; ldd $p 2>/dev/null | grep -o '/[^ ]*' | while read l; do mkdir -p /low/$(dirname $l); cp -L $l /low/$l; done; done
mkdir -p /low/etc/displaysk /low/var/lib/displaysk/mast /low/var/lib/systemd/timesync /low/etc/netplan /low/etc/systemd/system/displaysk-player.service.d
echo '{"a":1}' > /low/var/lib/displaysk/mast/nvs.json; chmod 600 /low/var/lib/displaysk/mast/nvs.json; chown 123:45 /low/var/lib/displaysk/mast/nvs.json
echo wifi > /low/etc/netplan/90-NM-a.yaml; echo d > /low/etc/systemd/system/displaysk-player.service.d/demo.conf
printf 'PARTUUID=1  /boot/firmware  vfat    defaults,ro          0       2\nPARTUUID=2  /  ext4  defaults,noatime  0 1\n' > /low/etc/fstab
echo "overlayroot=tmpfs console=tty1 root=x" > /low/boot/firmware/cmdline.txt; mkdir -p /low/etc/rpi/swap.conf.d; touch /low/etc/rpi/swap.conf.d/90-displaysk-sd.conf; ln -s /dev/null /low/etc/systemd/system/man-db.timer
cp /p/protect-sd.sh /low/usr/bin/; mkdir -p /low/usr/local/sbin; install -m 755 /p/protect-sd.sh /low/usr/local/sbin/displaysk-protect-sd; mount -o remount,ro /low
mount -t overlay o -o lowerdir=/low,upperdir=/rw/u,workdir=/rw/w /m; mount --move /low /m/media/root-ro; mount -t proc p /m/proc; mount -t sysfs s /m/sys; mount -t tmpfs r /m/run; mount --bind /dev /m/dev
mkdir -p /b && mount -t tmpfs b /b && cp -a /m/boot/firmware/. /b/ && mount --move /b /m/boot/firmware && mount -o remount,ro /m/boot/firmware

if [ "$2" = save ]; then
set +e
R=/m/media/root-ro; run() { chroot /m sh /usr/bin/protect-sd.sh "$@"; }
w() { awk '$3=="'$(basename $(findmnt -no SOURCE $R))'"{print $10}' /proc/diskstats; }
ro="findmnt -no OPTIONS $R | grep -q '^ro'"; opt() { grep ' /m/media/root-ro ' /proc/self/mountinfo; }
run status
a=$(w); o=$(run save); ck "nothing changed: nothing written" "[ -z '$o' ] && [ '$a' = '$(w)' ]"
echo '{"a":2}' > /m/var/lib/displaysk/mast/nvs.json
rm /m/etc/systemd/system/displaysk-player.service.d/demo.conf; echo new > /m/etc/netplan/90-NM-b.yaml; rm /m/etc/netplan/90-NM-a.yaml; echo junk > /m/etc/junk
ck "card untouched before" "grep -q 1 $R/var/lib/displaysk/mast/nvs.json"
s=$(date +%s%N); run save; echo "     took $(( ($(date +%s%N)-s)/1000000 )) ms"
ck "changed file saved, same size and mode/owner" "grep -q 2 $R/var/lib/displaysk/mast/nvs.json && [ \$(stat -c %a:%u:%g $R/var/lib/displaysk/mast/nvs.json) = 600:123:45 ]"
ck "removed files removed, new Wi-Fi kept" "[ ! -e $R/etc/systemd/system/displaysk-player.service.d/demo.conf ] && [ ! -e $R/etc/netplan/90-NM-a.yaml ] && [ -f $R/etc/netplan/90-NM-b.yaml ]"
ck "anything else is not" "[ ! -e $R/etc/junk ]"
ck "read-only again" "! touch $R/x 2>/dev/null && opt | grep -q ' ro'"
ck "display still sees its files" "grep -q 2 /m/var/lib/displaysk/mast/nvs.json"
o=$(run save); ck "second save does nothing" "[ -z '$o' ]"
echo '{"a":2}' > /m/tmp/z; cat /m/tmp/z > /m/var/lib/displaysk/mast/nvs.json; o=$(run save); ck "rewritten with the same content: nothing written" "[ -z '$o' ]"
printf '#!/bin/sh\necho REBOOT\n' > /m/usr/bin/systemctl; chmod +x /m/usr/bin/systemctl; run off | tail -1
ck "off: cmdline, fstab, swap, timers" "[ \"\$(cat /m/boot/firmware/cmdline.txt)\" = 'console=tty1 root=x' ] && ! grep -q ',ro' $R/etc/fstab && [ \$(wc -l < $R/etc/fstab) = 2 ] && [ ! -e $R/etc/rpi/swap.conf.d/90-displaysk-sd.conf ] && [ ! -L $R/etc/systemd/system/man-db.timer ]"
umount /m/boot/firmware; mount -o remount,ro $R; ck "file system clean" "e2fsck -fn \$(findmnt -no SOURCE $R) >/dev/null 2>&1"
elif [ "$2" = update ]; then
R=/m/media/root-ro; { cat /p/protect-sd.sh; echo '# newer'; } > /m/tmp/p.sh
for b in install cmp mktemp cp chmod; do cp $(command -v $b) /m/usr/bin/$b; ldd $(command -v $b) | grep -o '/[^ ]*' | while read l; do mkdir -p /m/$(dirname $l); cp -L $l /m/$l; done; done
mk() { mkdir -p $(dirname $1); printf '#!/bin/sh\n# %s\necho "DisplaySK player (x)"; exit 2\n' $2 > $1; chmod 755 $1; }
chroot /m mount --options-source disable -o remount,rw /media/root-ro; mk $R/usr/local/bin/displaysk-player zero; chroot /m mount --options-source disable -o remount,ro /media/root-ro; echo 2 > /proc/sys/vm/drop_caches; set +e
cat > /m/usr/bin/systemctl <<'X'
#!/bin/sh
case "$1" in show) if grep -q bad /usr/local/bin/displaysk-player; then date +%s%N; else echo 42; fi ;; esac
X
chmod +x /m/usr/bin/systemctl; printf '#!/bin/sh\n' > /m/usr/bin/sleep; B=usr/local/bin/displaysk-player; ro="grep ' /m/media/root-ro ' /proc/self/mountinfo | grep -q ' ro[ ,].*- ext4 .* ro'"
# the installed script, read from the card as after a restart: it must not replace itself there while it runs
mk /m/h/one one; chroot /m sh /usr/local/sbin/displaysk-protect-sd update /h/one; ck "update by the installed script" "grep -q one $R/$B && grep -q one /m/$B && grep -q zero $R/$B.old"; ck "card closed" "$ro && ! touch $R/x 2>/dev/null"
mk /m/h/raspberry-pi/build/displaysk-player two; echo '{"a":9}' > /m/var/lib/displaysk/mast/nvs.json
chroot /m sh /tmp/p.sh update /h/raspberry-pi; ck "update from a folder: card and live" "grep -q two $R/$B && grep -q two /m/$B && grep -q one $R/$B.old"
ck "settings saved with it" "grep -q 9 $R/var/lib/displaysk/mast/nvs.json"; ck "card closed" "$ro && ! touch $R/x 2>/dev/null"
ck "units and script on the card" "grep -q '^# newer' $R/usr/local/sbin/displaysk-protect-sd && [ -x $R/usr/local/sbin/displaysk-protect-sd ] && [ -L $R/etc/systemd/system/multi-user.target.wants/displaysk-protect-sd-end.service ] && [ -L $R/etc/systemd/system/timers.target.wants/displaysk-protect-sd.timer ]"
mk /m/h/bad bad; chroot /m sh /usr/local/sbin/displaysk-protect-sd update /h/bad; ck "a player that keeps stopping: old one back, card untouched" "grep -q two $R/$B && grep -q two /m/$B"
echo garbage > /m/h/g; chmod +x /m/h/g; chroot /m sh /usr/local/sbin/displaysk-protect-sd update /h/g; ck "not a player: refused" "grep -q two $R/$B && grep -q two /m/$B"
chroot /m sh /usr/local/sbin/displaysk-protect-sd update back; ck "back" "grep -q one $R/$B && grep -q one /m/$B && grep -q two $R/$B.old"; ck "card closed" "$ro"
ck "file system clean" "e2fsck -fn /img >/dev/null 2>&1"
else
R=/m/media/root-ro; B=usr/local/bin/displaysk-player; N=var/lib/displaysk/mast/nvs.json
for b in install cmp mktemp cp chmod; do cp $(command -v $b) /m/usr/bin/$b; ldd $(command -v $b) | grep -o '/[^ ]*' | while read l; do mkdir -p /m/$(dirname $l); cp -L $l /m/$l; done; done
# players of a real one's size, settings that say how long they are
mk() { mkdir -p $(dirname $1); { printf '#!/bin/sh\necho "DisplaySK player (x)"; exit 2\n'; head -c 1500000 /dev/urandom; } > $1; chmod 755 $1; }
nvs() { p=$(head -c $((3000 + $1 * 37)) /dev/zero | tr '\0' x); printf '{"n":%s,"x":"%s"}\n' $1 $p; }
mk /m/h/a; mk /m/h/b; sum() { sha256sum < $1 | cut -c1-16; }; A=$(sum /m/h/a); Z=$(sum /m/h/b)
chroot /m mount --options-source disable -o remount,rw /media/root-ro; mkdir -p $R/usr/local/bin; cp /m/h/a $R/$B; cp /m/h/a $R/$B.old; nvs 0 > $R/$N; sync; chroot /m mount --options-source disable -o remount,ro /media/root-ro; echo 2 > /proc/sys/vm/drop_caches; set +e
printf '#!/bin/sh\n[ "$1" = show ] && echo 42\n' > /m/usr/bin/systemctl; chmod +x /m/usr/bin/systemctl; printf '#!/bin/sh\n' > /m/usr/bin/sleep; mkdir /look
cuts=0; torn=0; open=0; saves=" 0 "; new=0; old=0
pull() {   # the command, with copies of the card while it runs
  chroot /m sh /usr/local/sbin/displaysk-protect-sd "$@" > /out.txt 2>&1 & p=$!; k=0
  while kill -0 $p 2>/dev/null; do
    if [ $k -lt 25 ] && grep -q ' /m/media/root-ro ext4 rw' /proc/mounts; then
      # a copy counts only when the card has not changed since it began: otherwise it mixes two moments
      cp --sparse=always /ram/img /ram/c$k; if cmp -s /ram/img /ram/c$k; then k=$((k + 1)); else rm /ram/c$k; torn=$((torn + 1)); fi
    else command sleep 0.002; fi
  done
  wait $p || { echo "FAIL $*: $(cat /out.txt)"; : > /failed; }
  for c in /ram/c*; do
    [ -f $c ] || continue; cuts=$((cuts + 1))
    if ! mount -o loop $c /look 2>/dev/null; then echo "FAIL cut $cuts ($*): the card does not mount"; : > /failed; rm $c; continue; fi
    for f in $B $B.old; do case $(sum /look/$f) in $A) old=$((old + 1)) ;; $Z) new=$((new + 1)) ;; *) echo "FAIL cut $cuts ($*): $f is neither player"; : > /failed ;; esac; [ -x /look/$f ] || { echo "FAIL cut $cuts: $f cannot be started"; : > /failed; }; done
    n=$(sed 's/{"n":\([0-9]*\),.*/\1/' /look/$N | tr -d '\0' | head -c 9); case " $was $now " in *" $n "*) nvs $n | cmp -s - /look/$N ;; *) false ;; esac || { echo "FAIL cut $cuts ($*): settings: $(stat -c %s /look/$N) bytes, $(tr -d "\0" < /look/$N | head -c 40)"; : > /failed; }
    [ "$n" = $now ] && open=$((open + 1))
    cmp -s /look/usr/local/sbin/displaysk-protect-sd /p/protect-sd.sh || { echo "FAIL cut $cuts ($*): the script"; : > /failed; }
    umount /look; e2fsck -fn $c >/fsck.txt 2>&1 || { echo "FAIL cut $cuts ($*): file system"; tail -5 /fsck.txt; : > /failed; }
    rm $c
  done
}
now=0
for i in $(seq 1 ${ROUNDS:-12}); do
  was=$now; now=$i; nvs $i > /m/$N; pull save
  was=$now; if [ $((i % 2)) = 1 ]; then pull update /h/b; else pull update /h/a; fi
done
echo "     $cuts cuts ($torn copies not used); players on the card: $old times the one, $new times the other; settings already the new ones: $open"
ck "a power cut at any moment: a whole player, whole settings, a clean card" "[ ! -e /failed ] && [ $cuts -gt 15 ] && [ $old -gt 0 ] && [ $new -gt 0 ]"
fi
[ ! -e /failed ]

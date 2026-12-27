# A Raspberry Pi Lite player, from an empty card to the boat

This guide makes an SD card that turns a Raspberry Pi into a DisplaySK display and nothing else: it starts by
itself, has no desktop, can be switched off at the breaker, and can be copied for the next display. Allow about
an hour, most of it waiting.

| | |
|---|---|
| For | Raspberry Pi Zero 2 W and Pi 3 (`raspberry-pi-lite` player). Pi 4 and 5: the same steps with the [`raspberry-pi`](../players/raspberry-pi/README.md) player |
| You need | the Pi, a screen, a **good** SD card (16 GB or more, a known brand, "high endurance" if you can), a computer with a card reader |
| Power | 5 V, 2.5 A (Pi 5: 5 A) with a short, thick cable. On a boat: a 12 V to 5 V converter made for a Raspberry Pi, not a phone charger |

Steps 1 to 5 make a working display. Step 6 protects the card: always the last one. [What was tried](#what-was-tried)
says how much of this ran on a real Pi.

## 1. Write the card

With [Raspberry Pi Imager](https://www.raspberrypi.com/software/):

1. **Device**: your Pi. **OS**: *Raspberry Pi OS (other)* → **Raspberry Pi OS Lite (64-bit)**.
2. **Customise** before writing:
   * **Hostname**: also the display's id if you set no other, so use 1 to 15 of `a-z 0-9 _`, such as `helm`.
   * **User and password**: a password of your own, never `raspberry`.
   * **Wi-Fi** and its **country**. You can also choose the network later on the display's Settings screen.
   * **SSH**: on, with your public key if you have one.
3. Write the card, put it in the Pi, connect the screen and the power. The first start takes a few minutes.

## 2. Bring the system up to date

From your computer, with your user and host name:

```sh
ssh pi@helm.local
```

Then, on the Pi:

```sh
sudo apt update && sudo apt full-upgrade -y
sudo apt install -y libdrm2 rsync
sudo reboot
```

Look at the power supply now, while it is easy to change:

```sh
vcgencmd get_throttled
```

`throttled=0x0` is the only good answer. Anything else means the voltage drops: change the supply or the cable
before you go on. A weak supply damages cards, whatever the software does.

## 3. Install the player

`protect-sd.sh`, the scaled small screens and the Wi-Fi list found at a cold start came with **0.6.0**: use that release
or a later one. Until it is out, build the player from this repository
([how](../players/raspberry-pi-lite/README.md#install)).

Download `displaysk-player-raspberry-pi-lite-arm64.tar.gz` from the
[releases](https://github.com/OpenFairWind/DisplaySK/releases) and copy it to the Pi:

```sh
scp displaysk-player-raspberry-pi-lite-arm64.tar.gz pi@helm.local:
```

On the Pi:

```sh
tar xzf displaysk-player-raspberry-pi-lite-arm64.tar.gz
cd displaysk-player-raspberry-pi-lite-arm64/raspberry-pi-lite
sudo ./install.sh
```

This installs the player, its service (started at every boot), its own user `displaysk` without a login, and the
permission to join Wi-Fi networks from the Settings screen.

## 4. Set the screen

Edit `/etc/displaysk/player.conf`. Most screens need nothing.

| Screen | Setting |
|---|---|
| HDMI, 1280×720 or larger | `size = 1280x720` (already there) |
| 800×480 touchscreen (DSI or HDMI) | `size = 1280x768`: the same shape, scaled to the screen |
| Touch lands in the wrong place | `touch-swap-xy`, `touch-invert-x`, `touch-invert-y` |
| A fixed server | `server = 192.168.1.10:3000`, or `wss://…:3443` with SSL. Without it: the Settings screen, or mDNS |

Two lines on the Pi make the start look clean. In `/boot/firmware/config.txt`, at the end:

```
disable_splash=1
```

In `/boot/firmware/cmdline.txt`, added to the end of its **one** line (never start a second one):

```
quiet loglevel=3 logo.nologo vt.global_cursor_default=0 consoleblank=0
```

If the HDMI screen may be switched on after the Pi, add `video=HDMI-A-1:1280x720@60D` there too: the output is
then on without waiting for the screen.

Services a display does not need (each line is optional):

```sh
sudo systemctl disable NetworkManager-wait-online.service   # nothing here waits for the network
sudo systemctl disable bluetooth.service                    # keep it for a Bluetooth keyboard
sudo touch /etc/cloud/cloud-init.disabled                   # its work was done at the first start
```

Keep `NetworkManager`, `systemd-timesyncd` (the time) and `avahi-daemon` (the name `helm.local`).

## 5. Start it and connect it to Signal K

```sh
sudo reboot
```

The display should come up by itself in less than a minute. Then, on the screen:

1. Tap the page title, hold an empty spot for 3 seconds, or press F2: **Settings** opens.
2. Choose the **Wi-Fi** network if you did not do it in step 1.
3. **Server**: *Automatic* finds it by mDNS; otherwise type its address.
4. With security on, approve the display in the Signal K admin, *Security → Access Requests*, with **Read/Write**.
5. In the editor, give the display its layout.

Check the start and the log:

```sh
systemctl is-active displaysk-player
journalctl -u displaysk-player -b
```

Restart once more. It must come back with its page and live values, untouched, before you protect the card.

## 6. Protect the card

From the unpacked folder of step 3:

```sh
sudo sh ../common/protect-sd.sh on
```

The Pi restarts with a read-only card. Display settings, the Signal K token and Wi-Fi networks are still saved;
everything else changed on the Pi is gone at the next start. How it works and what it keeps:
[Switching off by cutting the power](../players/raspberry-pi-lite/README.md#switching-off-by-cutting-the-power).

Try it at home, not at sea:

1. `sudo displaysk-protect-sd status` says `protected`, with both partitions `ro`.
2. Change something on the Settings screen and wait half a minute.
3. Pull the plug. Wait 10 seconds and put it back.
4. The display comes back by itself, with the change.

## 7. Copy it for more displays

A card holds its secrets: the Wi-Fi password, the Signal K token and the Pi's SSH keys. Keep an image of it as you
keep a password, and never publish one. For a **clean image**, which takes these out, do this **after step 4 and
before step 5**, on a card that was never protected:

```sh
sudo systemctl stop displaysk-player
sudo rm -rf /var/lib/displaysk/*          # the display's settings and token
sudo rm -f /etc/ssh/ssh_host_*            # made again at the next start
sudo truncate -s 0 /etc/machine-id        # the same
sudo poweroff
```

A Wi-Fi network set in step 1 stays in the image. `nmcli connection show` lists it, and
`sudo nmcli connection delete NAME` removes it; do that last, with the Pi on Ethernet or with a keyboard.

Put the card in your computer and read it into a file. On a Mac, `diskutil list` shows which disk it is (here
`disk4`: **check it**, a wrong number reads another disk):

```sh
diskutil unmountDisk /dev/disk4
sudo dd if=/dev/rdisk4 of=displaysk-lite.img bs=4m
```

On Linux: `lsblk`, then `sudo dd if=/dev/sdX of=displaysk-lite.img bs=4M status=progress`.

Write `displaysk-lite.img` with Raspberry Pi Imager (*Use custom*). The new card must be at least as large as the
first one. Then, for **each** copy:

1. Start it, and give it its own name: `sudo raspi-config nonint do_hostname galley`, then restart. Two displays with
   one id fight over the same page.
2. Steps 5 and 6. The order matters: a copy protected before its first start makes new SSH keys at every start.

## Looking after it

| | |
|---|---|
| New player | unpack the release on the Pi, `sudo displaysk-protect-sd update FOLDER` (its `raspberry-pi-lite` folder). It is tried on the screen first. `… update back` returns to the one before |
| System updates | `sudo displaysk-protect-sd off` (restarts), `sudo apt update && sudo apt full-upgrade`, then `sudo displaysk-protect-sd on` |
| Change the password | the same: `off`, `passwd`, `on`. With the card protected, a new password is gone at the next start |
| A setting in `/etc/displaysk/player.conf` | edit it, `sudo systemctl restart displaysk-player`; it is saved with the settings |

## When something is wrong

| Symptom | Look at |
|---|---|
| Black screen | `journalctl -u displaysk-player -b`. `no display yet: retrying` : no screen seen on HDMI (`video=…D` above), or another program holds it |
| A picture with black borders, or cut off | `size` in `player.conf` (step 4) |
| No Wi-Fi list in Settings | `nmcli device`: is there a `wifi` device? `network = networkmanager` in `player.conf`? |
| "NO SIGNAL K" | the server's address in Settings; a server in Docker Desktop is not found by mDNS |
| A change is gone after a restart | the card is protected and the change is not one it keeps: `off`, change it, `on` |
| It does not start any more | put the card in a computer and delete `overlayroot=tmpfs ` from `cmdline.txt` |
| It restarts or freezes at random | `vcgencmd get_throttled`: not `0x0`? The supply |

## What was tried

On a Raspberry Pi 3 B+ with an 800×480 DSI touchscreen (2026-12-27, player 0.6.0): the service started at boot with no
desktop, Settings and touch, the Wi-Fi network found at a cold start, the card protected, the player updated on the
protected card, and the plug pulled: it came back with its settings and a clean file system. That Pi runs the
full Raspberry Pi OS (trixie, 64-bit) set to start without its desktop, and the `raspberry-pi` player with SDL.

**Not tried yet**: this guide from start to end on an empty card, the Raspberry Pi OS **Lite** image itself, the
`raspberry-pi-lite` player on a real Pi, the start-up options of step 4, the copies of step 7, a Zero 2 W, and a long run
with the DRM output (28 seconds so far).

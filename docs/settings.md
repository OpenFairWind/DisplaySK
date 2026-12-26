# The Settings screen

Every display has the same Settings screen: the boards, and the players on computers, phones and tablets
(`firmware/main/settings_ui.c`). It sets what the display needs before the editor can reach it: the network,
the Signal K server and the display id. Pages and widgets are set in the editor.

**To open it**, tap the page title at the top (or bottom) of a page, or the red warning that replaces it. With
`indicator=off` there is no title: hold an empty spot of the page for 3 seconds. On a keyboard, press **F2**. It closes
with **Close**, with Esc or F2, or by itself after 2 minutes without a touch or a key.

The figures come from the firmware's own code in the host simulator (`host-test/sim/figures.sh`), except those of
the phones and tablets.

```mermaid
flowchart LR
  PAGE["A page"] -- "tap the title or the warning,<br/>F2, or a 3 s hold" --> HOME["Settings<br/>status, networks"]
  HOME -- "a network" --> JOIN["Join<br/>password"]
  HOME -- "Other network" --> OTHER["Name + password"]
  HOME -- "Server" --> SRV["Signal K server<br/>address, or Automatic"]
  HOME -- "Display id" --> ID["Display id<br/>new id, or Firmware's"]
  HOME -- "Landscape / Portrait" --> HOME
  HOME -- "Trust new certificate<br/>Request Signal K access again" --> SK[("Signal K")]
  JOIN & OTHER & SRV & ID -- "Save / Connect / Back" --> HOME
  HOME -- "Close, or 2 minutes" --> PAGE
```

## Status and Wi-Fi

| Networks found | Password | Joined |
|---|---|---|
| <img src="settings/settings.png" width="230" alt="Settings: status and the list of Wi-Fi networks"> | <img src="settings/settings_join.png" width="230" alt="Joining a network: the password and the on-screen keyboard"> | <img src="settings/settings_joined.png" width="230" alt="Joined: address, signal and Forget"> |

* Under the title: the firmware version and the board (or the player's system).
* Then the network, Ethernet, and Signal K: connected or not, access, the server and how it was found, the display id.
* **Scan** lists the networks again. Open networks join at once; **Other network** is for a hidden one.
* The network is kept on the display. **Forget** removes it and goes back to the one in the firmware, if any.
* On Windows, macOS, Android, iOS and iPadOS the system manages the network: Settings shows the address and no list.

## Signal K server and display id

| Server | Display id |
|---|---|
| <img src="settings/settings_server.png" width="230" alt="The Signal K server typed by hand, with a bad port refused"> | <img src="settings/settings_display_id.png" width="230" alt="The display id typed on the screen"> |

* **Server**: `192.168.1.20`, `192.168.1.20:3000`, or `wss://192.168.1.20:3443` when SSL is on. The display reconnects
  at once. **Automatic** goes back to finding the server by mDNS. A wrong address is refused with the reason, as in the figure.
* **Display id**: `a-z`, `0-9` and `_`, up to 15 characters. **Firmware's** goes back to the built-in id
  ([renaming a display](../README.md#renaming-a-display)).

## Signal K access and certificate

| Waiting for approval | Access denied | Certificate changed | Settings then |
|---|---|---|---|
| <img src="settings/access_pending.png" width="180" alt="The warning APPROVE THIS DISPLAY IN SIGNAL K ADMIN over a page"> | <img src="settings/settings_denied.png" width="180" alt="Access denied, with Request Signal K access again"> | <img src="settings/cert_banner.png" width="180" alt="The warning SERVER CERTIFICATE CHANGED over a page"> | <img src="settings/settings_cert.png" width="180" alt="Both fingerprints and Trust new certificate"> |

* With security on, approve the display in the Signal K admin, **Security → Access Requests**, with **Read/Write**.
* **Request Signal K access again** appears when access was denied or is read-only.
* **Trust new certificate** appears when the server shows another certificate than the one remembered. Press it only if you
  know why it changed ([tls.md](tls.md)).

## Landscape

<p>
<img src="settings/settings_land.png" width="400" alt="Settings in landscape">
<img src="settings/settings_land_id.png" width="400" alt="Display id in landscape">
</p>
<p>
<img src="settings/settings_land_other.png" width="400" alt="Other network in landscape">
<img src="settings/settings_turned.png" width="400" alt="Settings turned to landscape on a portrait display">
</p>

**Landscape / Portrait** turns the Settings screen only. The pages keep their layout's orientation.

## With a keyboard only

| A framed button | A slider being moved | The timer's buttons |
|---|---|---|
| <img src="settings/keys_focus.png" width="180" alt="The focus frame on the NAV button"> | <img src="settings/keys_slide.png" width="180" alt="The green frame on a slider"> | <img src="settings/keys_timer.png" width="320" alt="The focus frame on the timer's PAUSE button"> |

| Key | On a page | In Settings |
|---|---|---|
| F2 | opens Settings | closes Settings |
| Arrows | change page; move the frame when there is one | move the frame, or the cursor in a text field |
| Page Up / Page Down | change page | – |
| Enter, Space | frame the first active widget, then press the framed one | press the framed button |
| Tab, Shift+Tab | next, previous widget | next, previous button |
| Esc | leaves the frame; puts a slider back | back, then closes |

On a framed slider, Enter starts moving it (the frame turns green), the arrows move it by 5 %, and Enter sends the value.

## On a phone or a tablet

| iPhone | iPad | Android phone | Android tablet |
|---|---|---|---|
| <img src="players/player-iphone-settings.png" width="150" alt="Settings on an iPhone"> | <img src="players/player-ipad-settings.png" width="210" alt="Settings on an iPad"> | <img src="players/player-android-settings.png" width="150" alt="Settings on an Android phone"> | <img src="players/player-tablet-settings.png" width="200" alt="Settings on an Android tablet"> |

*Simulators and emulators. "Player setting" beside the server and the id: these runs were given both by the test.
On a real phone the id is made up at the first start, and the server is found by mDNS or typed here.*

For the Raspberry Pi's Wi-Fi list (NetworkManager), see [players.md](players.md#wi-fi-on-the-settings-screen).

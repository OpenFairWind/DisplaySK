# DisplaySK Remote (Signal K web app)

Remote control for the displays served by the **DisplaySK Editor** plugin (`displaysk-editor`). It is made for a phone in the cockpit.

<p>
  <img src="../docs/screenshots/remote-displays.png" width="200" alt="Displays and their pages">
  <img src="../docs/screenshots/remote-scene-applied.png" width="200" alt="A scene applied">
  <img src="../docs/screenshots/remote-edit-scene.png" width="200" alt="Creating a scene">
  <img src="../docs/screenshots/remote-night.png" width="200" alt="Night palette">
</p>

*Displays and their pages, the Anchoring scene applied, creating a scene, and the night palette.*

* **Displays**: every display, whether it's online, portrait or landscape, all its pages and the page it shows now. Tap a page, or use ◀ ▶, to change it.
* **Scenes**: named sets of display/page choices, for example Anchoring, Navigation, Sailing, Starting, Windward or Running. One tap switches every display in the scene.
  * A scene is highlighted while all its displays still show its pages. It gets a dashed outline once someone changes one of them by hand.
* **Edit scenes**: tap **Edit scenes** to make changes.
  * **New scene** starts from the pages the displays show now. Pick a name (or tap a suggestion) and an icon, then choose the page for each display, or "don't change" to leave it alone.
  * Tap an existing scene to rename it, change it or delete it. Use ◀ ▶ to reorder the scenes.
* **🌙 button**: switches the night palette on all displays. The remote itself turns red at night too.

## Install

```sh
cd ~/.signalk
npm install /path/to/signalk-remote
sudo systemctl restart signalk
```

Then open **Webapps → DisplaySK Remote** (`http://<server>:3000/displaysk-remote/`). The DisplaySK Editor plugin must be installed and enabled.

## Permissions

The remote uses only standard Signal K data and PUT requests, so it doesn't need administrator rights:

* Viewing needs read access.
* Changing pages, applying scenes and editing scenes needs a user (or device token) with **write** access. Without it, the remote shows a link to the Signal K login.
* It also works over `https://`, when SSL is on in the server.

Other tools can do the same things. KIP, Node-RED and WilhelmSK can all use these paths:

| Path | |
|---|---|
| `displays.list` | Every display: `{id, name, online, orientation, page, pageId, pages:[{id,title}], night}` |
| `displays.scenes` | Scenes: `[{id, name, icon, pages:{displayId: pageId}}]`. PUT the whole list to change them. |
| `displays.scene` | PUT a scene id or name to apply it |
| `displays.activeScene` | The last scene applied: `{id, name, time, applied, skipped}` |
| `displays.<id>.page` | PUT a page id, an index, `next` or `prev` |

Example: `curl -X PUT -H 'Content-Type: application/json' -d '{"value":"anchoring"}' http://SK:3000/signalk/v1/api/vessels/self/displays/scene`

Scenes refer to pages by their **page id**. If you rename or delete a page in the layout editor, the scene shows that page as missing. Pick the page again.

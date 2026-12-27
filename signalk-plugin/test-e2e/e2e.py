import json, sys, time, urllib.request
from playwright.sync_api import sync_playwright
from sk_env import BASE, SECURITY, TLS, login, urlopen

def state():
    return json.load(urlopen(BASE + '/plugins/displaysk-editor/api/state'))

def bbox(loc):
    # bounding_box() does not wait and gives None while the preview is redrawn (after each
    # change, and on live values): wait for the element and retry until it is measured
    for _ in range(50):
        loc.wait_for(state='visible')
        b = loc.bounding_box()
        if b:
            return b
        time.sleep(0.1)
    raise AssertionError('no bounding box for ' + str(loc))

errors = []
with sync_playwright() as p:
    b = p.chromium.launch(executable_path=__import__('os').environ.get('CHROME') or None, args=['--no-sandbox'])
    pg = b.new_page(viewport={'width': 1500, 'height': 900}, ignore_https_errors=TLS)
    login(pg, 'admin')
    pg.on('pageerror', lambda e: errors.append(str(e)))
    pg.on('console', lambda m: errors.append(m.text) if m.type == 'error' else None)
    pg.goto(BASE + '/displaysk-editor/')
    pg.wait_for_selector('.w')
    time.sleep(2.5)                       # live values arrive
    pg.screenshot(path='01_sail.png')

    # select the TWA widget on the canvas
    pg.click('.w[data-id="twa"]')
    assert pg.locator('.inspector h2').inner_text() == 'twa'
    pg.screenshot(path='02_select.png')

    # wind page (free layout): drag the dial, resize it
    pg.click('#sidebar .list >> nth=1 >> li >> nth=1')
    pg.wait_for_selector('.w[data-id="awa"]')
    box = bbox(pg.locator('.w[data-id="awa"]'))
    pg.mouse.move(box['x'] + 60, box['y'] + 60); pg.mouse.down()
    pg.mouse.move(box['x'] + 80, box['y'] + 100, steps=8); pg.mouse.up()
    S = pg.evaluate('window.__editor.cfg.layouts[0].doc.pages[1].widgets[0].attrs')
    print('dial after drag', S['x'], S['y'])
    assert (S['x'], S['y']) != ('60', '70')
    hl = pg.locator('.w[data-id="awa"] .handle'); hl.wait_for(state='visible')
    handle = bbox(hl)
    pg.mouse.move(handle['x'] + 5, handle['y'] + 5); pg.mouse.down()
    pg.mouse.move(handle['x'] - 40, handle['y'] - 40, steps=6); pg.mouse.up()
    S = pg.evaluate('window.__editor.cfg.layouts[0].doc.pages[1].widgets[0].attrs')
    print('dial after resize', S['w'], S['h'])
    pg.screenshot(path='03_wind_drag.png')

    # undo twice restores position and size
    pg.click('#undo'); pg.click('#undo')
    S = pg.evaluate('window.__editor.cfg.layouts[0].doc.pages[1].widgets[0].attrs')
    assert (S['x'], S['y'], S['w'], S['h']) == ('60', '70', '600', '600'), S
    pg.click('#redo')

    # add a page, switch it to grid, add widgets
    pg.click('text=+ Page')
    pg.select_option('.inspector select >> nth=0', 'grid')
    pg.fill('.inspector input[type=number] >> nth=0', '2')
    pg.fill('.inspector input[type=number] >> nth=1', '3')
    for t in ['button', 'button', 'led', 'slider']:
        pg.click(f'#palette button[title="Add a {t}"]')
    # configure the first button as a toggle switch
    pg.click('.w[data-id="button"]')
    pg.fill('.inspector input >> nth=1', 'LIGHTS')           # text
    pg.select_option('.inspector select >> nth=-2', 'put') if False else None
    action = pg.locator('.inspector select', has=pg.locator('option[value=put]'))
    action.select_option('put')
    pg.fill('.inspector input[list=sk-paths] >> nth=-1', 'electrical.switches.deck.state')
    pg.check('.inspector label:has-text("send the opposite") input')
    pg.screenshot(path='04_grid_page.png')
    src = pg.evaluate('MDL.print(window.__editor.cfg.layouts[0].doc)')
    print([l for l in src.splitlines() if 'LIGHTS' in l])
    assert 'put=electrical.switches.deck.state' in src and 'toggle' in src

    # reorder in grid by dragging button2 onto button
    # bounding_box() does not wait, and the canvas is redrawn after each change: wait first
    w2, w1 = pg.locator('.w[data-id="button2"]'), pg.locator('.w[data-id="button"]')
    w2.wait_for(state='visible'); w1.wait_for(state='visible')
    a = bbox(w2); bb = bbox(w1)
    pg.mouse.move(a['x'] + 30, a['y'] + 30); pg.mouse.down()
    pg.mouse.move(bb['x'] + 30, bb['y'] + 30, steps=10); pg.mouse.up()
    order = pg.evaluate('window.__editor.cfg.layouts[0].doc.pages[2].widgets.map(w=>w.id)')
    print('order after drag', order)
    assert order[0] == 'button2'

    # an invalid value shows an error banner, fixing it clears it
    pg.click('.w[data-id="slider"]')
    mn = pg.locator('.inspector .field:has(label[title=max]) input')
    mn.fill('-5')
    assert pg.locator('#compile-error').is_visible()
    mn.fill('100')
    assert not pg.locator('#compile-error').is_visible()

    # save -> server -> displays get the new layout
    pg.click('#save')
    time.sleep(3)
    st = state()
    pages = [p['id'] for p in st['displays'][0]['pages']]
    print('server pages', pages)
    assert len(pages) == 5

    # displays tab: detected display "cockpit" -> add, assign a new layout
    pg.click('button[data-view=displays]')
    pg.wait_for_selector('table.grid')
    time.sleep(1)
    pg.screenshot(path='05_displays_before.png')
    pg.click('tr.detected:has(td b:text-is("cockpit")) button:has-text("Add")')
    pg.click('button[data-view=layouts]')
    pg.click('text=+ New')
    pg.fill('#new-layout-name', 'Cockpit')
    pg.select_option('#sidebar .row select', 'landscape')
    pg.click('#sidebar button:has-text("Create")')
    time.sleep(0.5)
    L = pg.evaluate('MDL.compile(window.__editor.cfg.layouts.find(l=>l.id==="cockpit").doc).layout')
    assert (L['w'], L['h'], L['orientation']) == (1280, 720, 'landscape'), (L['w'], L['h'])
    pg.screenshot(path='08_landscape_layout.png')
    pg.click('button[data-view=displays]')
    row = pg.locator("tr:has(td b:text-is(\"cockpit\"))")
    row.locator('select').first.select_option('cockpit')
    row.locator('select').nth(1).select_option('flip')      # mounted upside down
    pg.click('#save'); time.sleep(3)
    st = state()
    disp = {d['id']: d for d in st['displays']}
    print({k: (v['layout'], v['online'], v['configured']) for k, v in disp.items()})
    assert disp['cockpit']['layout'] == 'cockpit' and disp['cockpit']['configured']
    assert disp['cockpit']['orientation'] == 'landscape' and disp['cockpit']['flip'] and disp['cockpit']['rot'] == 180
    assert disp['mast']['orientation'] == 'portrait' and disp['mast']['rot'] == 90
    time.sleep(1)
    log = open('cockpit.log').read().strip().splitlines()
    last_cfg = [l for l in log if '.config' in l][-1]
    print('cockpit receives:', last_cfg)
    assert '1280x720 rot 180' in last_cfg
    # live page control
    pg.locator('tr:has(td b:text-is("mast")) button[title="Next page"]').click()
    time.sleep(1)
    pg.click('#tabs button[data-view=displays]')
    time.sleep(1)
    pg.screenshot(path='06_displays_after.png')
    assert state()['displays'][0]['page'] == 1

    # rename an online display: it follows, its settings move with it, no ghost under the old id
    pg.once('dialog', lambda d: d.accept('bridge'))
    pg.locator('tr:has(td b:text-is("cockpit")) button:has-text("Rename")').click()
    for _ in range(20):
        disp = {d['id']: d for d in state()['displays']}
        if disp.get('bridge', {}).get('online') and 'cockpit' not in disp:
            break
        time.sleep(0.5)
    print('after rename:', {k: (v['layout'], v['online'], v['configured']) for k, v in disp.items()})
    assert 'cockpit' not in disp and disp['bridge']['configured'] and disp['bridge']['layout'] == 'cockpit' and disp['bridge']['rot'] == 180
    log = open('cockpit.log').read()
    assert 'renamed cockpit -> bridge' in log and 'bridge displays.bridge.config config: 1280x720 rot 180' in log, log[-800:]
    node = json.load(urlopen(BASE + '/signalk/v1/api/vessels/self/displays/cockpit/rename'))
    assert node['value'] is None, node    # cleared once it announced itself as bridge
    pg.wait_for_selector('tr:has(td b:text-is("bridge")) .dot.on')
    assert pg.evaluate('window.__editor.cfg.displays.map(d => d.id)') == ['mast', 'bridge'], 'editor reloaded the renamed config'

    # splash screen: the built-in logo, then a BMP from a file, then a JPEG (converted to PNG here)
    pg.click('button[data-view=displays]')
    pg.wait_for_selector('#splash-card')
    assert 'Built-in DisplaySK logo' in pg.inner_text('#splash-what')
    assert pg.evaluate("document.querySelector('#splash-preview-img').naturalWidth") == 512
    import struct, os
    w, h = 200, 100
    row = (24 * w + 31) // 32 * 4
    px = b''.join((bytes([0x30, 0x84, 0x0a]) * w).ljust(row, b'\0') for _ in range(h))   # BGR: #0a8430
    bmp = b'BM' + struct.pack('<IHHI', 54 + len(px), 0, 0, 54) + struct.pack('<IiiHHIIiiII', 40, w, h, 1, 24, 0, len(px), 2835, 2835, 0, 0) + px
    open('splash_test.bmp', 'wb').write(bmp)
    pg.set_input_files('#splash-file', 'splash_test.bmp')
    pg.wait_for_function("document.querySelector('#splash-what').textContent.includes('BMP 200×100')")
    sp = state()['splash']
    print('splash after upload:', sp)
    assert sp['custom'] and sp['fmt'] == 'bmp' and sp['size'] == len(bmp) and sp['name'] == 'splash_test.bmp'
    got = urlopen(BASE + '/plugins/displaysk-editor/splash/' + sp['hash']).read()
    assert got == bmp, 'the displays download the bytes that were uploaded'
    cfg = json.load(urlopen(BASE + '/signalk/v1/api/vessels/self/displays/mast/config'))['value']
    assert cfg['splash'] == {'ms': 15000, 'bg': '#ffffff', 'hash': sp['hash'], 'fmt': 'bmp', 'size': len(bmp)}, cfg['splash']
    for _ in range(20):
        if f"splash {sp['hash']}: HTTP 200, {len(bmp)} bytes" in open('mast.log').read(): break
        time.sleep(0.5)
    assert f"splash {sp['hash']}: HTTP 200, {len(bmp)} bytes" in open('mast.log').read(), 'the fake display downloaded it'
    # a format the displays cannot decode: the editor converts it to PNG
    from PIL import Image
    Image.new('RGB', (2400, 1200), (10, 132, 255)).save('splash_test.jpg', quality=90)
    pg.set_input_files('#splash-file', 'splash_test.jpg')
    pg.wait_for_function("document.querySelector('#splash-what').textContent.includes('PNG 1920×960')")
    sp = state()['splash']
    assert sp['fmt'] == 'png' and (sp['w'], sp['h']) == (1920, 960) and sp['name'] == 'splash_test.png', sp
    # an image that is not one: refused, the last one stays
    open('splash_test.txt', 'w').write('not an image')
    pg.set_input_files('#splash-file', 'splash_test.txt')
    pg.wait_for_selector('.toast:has-text("Splash image not used")')
    assert state()['splash']['hash'] == sp['hash']
    # the BMP again, a 3 s timeout and a dark background: applied with Save
    pg.set_input_files('#splash-file', 'splash_test.bmp')
    pg.wait_for_function("document.querySelector('#splash-what').textContent.includes('BMP 200×100')")
    pg.fill('#splash-ms', '3000')
    pg.fill('#splash-bg', '#102030')
    pg.click('#save'); time.sleep(3)
    assert state()['config']['splash'] == {'timeoutMs': 3000, 'bg': '#102030'}, state()['config']['splash']
    cfg = json.load(urlopen(BASE + '/signalk/v1/api/vessels/self/displays/mast/config'))['value']
    assert cfg['splash']['ms'] == 3000 and cfg['splash']['bg'] == '#102030' and cfg['splash']['fmt'] == 'bmp'
    pg.click('button[data-view=displays]')
    pg.wait_for_selector('#splash-card')
    time.sleep(0.5)
    pg.locator('#splash-card').screenshot(path='10_splash.png')
    # back to the built-in logo
    pg.click('#splash-default')
    pg.wait_for_function("document.querySelector('#splash-what').textContent.includes('Built-in')")
    assert not state()['splash']['custom']
    cfg = json.load(urlopen(BASE + '/signalk/v1/api/vessels/self/displays/mast/config'))['value']
    assert cfg['splash']['hash'] == '' and cfg['splash']['ms'] == 3000
    for f in ('splash_test.bmp', 'splash_test.jpg', 'splash_test.txt'): os.remove(f)

    # switch the default layout to landscape: free pages are scaled; undo restores
    pg.click('button[data-view=layouts]')
    pg.click('#sidebar .list >> nth=0 >> li >> nth=0')
    pg.click('text=Screen, swipe & colors')
    pg.select_option('.inspector select >> nth=0', 'landscape')
    time.sleep(0.5)
    L = pg.evaluate('window.__editor.compiled.layout')
    assert (L['w'], L['h']) == (1280, 720)
    dial = pg.evaluate('window.__editor.cfg.layouts[0].doc.pages[1].widgets[0].attrs')
    print('dial in landscape', dial['x'], dial['y'], dial['w'], dial['h'])
    assert int(dial['w']) == int(dial['h']) and int(dial['x']) + int(dial['w']) <= 1280 and int(dial['y']) + int(dial['h']) <= 720
    pg.click('#sidebar .list >> nth=1 >> li >> nth=1')
    time.sleep(0.5)
    pg.screenshot(path='09_switched_landscape.png')
    pg.click('#undo')
    assert pg.evaluate('window.__editor.compiled.layout.w') == 720

    # source view round trip (on the default layout)
    pg.click('button[data-view=layouts]')
    pg.click('#sidebar .list >> nth=0 >> li >> nth=0')
    pg.click('button[data-view=source]')
    txt = pg.input_value('#source')
    assert txt.startswith('display') or txt.startswith('page')
    pg.fill('#source', txt.replace('label=BSP', 'label=SPEED'))
    pg.click('#source-apply')
    pg.click('button[data-view=layouts]')
    pg.click('#sidebar .list >> nth=0 >> li >> nth=0')
    pg.click('#sidebar .list >> nth=1 >> li >> nth=0')
    time.sleep(0.5)
    assert 'SPEED' in pg.locator('.w[data-id="bsp"]').inner_text()
    pg.check('#preview-night')
    pg.click('#sidebar .list >> nth=1 >> li >> nth=3')
    time.sleep(0.5)
    pg.screenshot(path='07_night_boat.png')
    pg.uncheck('#preview-night')
    time.sleep(2.6)                         # the source-apply toast goes away

    # Generate from Signal K: a new layout from the server's paths (sample NMEA data)
    pg.click('#generate-open')
    pg.wait_for_selector('#generate-go')
    groups = pg.locator('#generate .groups label').all_inner_texts()
    print('generate groups', groups)
    assert any(g.startswith(' Navigation') or 'Navigation' in g for g in groups)
    pg.fill('#generate-name', 'Instruments')
    pg.select_option('#generate-per', '6')
    summary = pg.inner_text('#generate-summary')
    print('generate summary', summary)
    assert 'page' in summary and 'widget' in summary
    pg.screenshot(path='10_generate_dialog.png')
    pg.click('#generate-go')
    pg.wait_for_selector('#generate', state='hidden')
    gl = pg.evaluate('window.__editor.cfg.layouts.find(l => l.id === "instruments")')
    assert gl, 'generated layout created'
    L = pg.evaluate('MDL.compile(window.__editor.cfg.layouts.find(l => l.id === "instruments").doc).layout')
    print('generated pages', [(p['id'], len(p['widgets'])) for p in L['pages']])
    assert L['pages'][0]['id'] == 'nav' and L['pages'][0]['title'] == 'Navigation'
    assert any(w.get('path') == 'navigation.speedOverGround' and w['unit'] == 'kn' for w in L['pages'][0]['widgets'])
    assert all(len(p['widgets']) <= 7 for p in L['pages'])   # 6, or 7: a single one left over joins the page before
    pg.wait_for_selector('.w[data-id="sog"]')
    time.sleep(4.2)                         # live values; the toast goes away
    pg.screenshot(path='11_generated_layout.png')
    # add pages to the same layout: ids stay unique, undo takes them away
    n = len(L['pages'])
    pg.click('#generate-open')
    pg.select_option('#generate-target', 'add')
    assert pg.is_disabled('#generate-orientation')
    assert pg.input_value('#generate-per') == '6', 'the dialog keeps the last choices'
    pg.click('#generate-go')
    L2 = pg.evaluate('MDL.compile(window.__editor.cfg.layouts.find(l => l.id === "instruments").doc).layout')
    assert len(L2['pages']) == 2 * n and L2['pages'][n]['id'] == 'nav2', [p['id'] for p in L2['pages']]
    pg.click('#undo')
    assert len(pg.evaluate('window.__editor.cfg.layouts.find(l => l.id === "instruments").doc.pages')) == n
    # save: the server stores it, and a display that is given it receives it
    pg.click('button[data-view=displays]')
    pg.locator('tr:has(td b:text-is("mast")) select').first.select_option('instruments')
    pg.click('#save'); time.sleep(3)
    disp = {d['id']: d for d in state()['displays']}
    assert disp['mast']['layout'] == 'instruments' and disp['mast']['pages'][0]['id'] == 'nav', disp['mast']

    # Import from KIP / SKip. The server serves applicationData only with security on (these tests run
    # with it off), so security on and a KIP configuration saved there are answered here, shaped as
    # signalk-server 2.38.0 returns them: loginStatus, and GET applicationData/<scope>/<app>/11 =
    # { <name>: { app, dashboards, theme } } ({} when the app saved nothing).
    import os
    KIP = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'examples', 'kip-config.json')))
    def appdata(route):
        body = {'default': KIP} if '/global/kip/11' in route.request.url else {}
        route.fulfill(status=200, content_type='application/json', body=json.dumps(body))
    pg.route('**/skServer/loginStatus', lambda route: route.fulfill(status=200, content_type='application/json',
             body=json.dumps({'status': 'loggedIn', 'readOnlyAccess': False, 'authenticationRequired': True, 'userLevel': 'admin', 'username': 'admin', 'securityWasEnabled': True})))
    pg.route('**/signalk/v1/applicationData/**', appdata)
    pg.click('button[data-view=layouts]')
    pg.click('#import-open')
    pg.wait_for_selector('#import-go')
    opts = pg.locator('#import-source option').all_inner_texts()
    print('import sources', opts)
    assert opts[0] == 'KIP, global: default' and len(opts) == 2, opts
    assert pg.inner_text('#import-info') == 'KIP configuration, version 12: 4 dashboards'
    dash = pg.locator('#import-dashboards label').all_inner_texts()
    assert [' '.join(d.split()) for d in dash] == ['Sailing (5)', 'Boat (7)', 'Chart (2)', 'Instruments (7)'], dash
    pg.fill('#import-name', 'From KIP')
    summary = pg.inner_text('#import-summary')
    print('import summary', summary)
    assert summary == '4 pages, 22 widgets; 1 widget left out', summary
    pg.click('#import-details summary')
    det = pg.locator('#import-details li').all_inner_texts()
    print('import details', det)
    assert any('chart plotter has no DisplaySK widget' in d for d in det) and 'Boat: Air: unit "fahrenheit" shown as C' in det
    pg.wait_for_selector('.toast', state='detached')   # the toast of the earlier save
    pg.screenshot(path='12_import_dialog.png')
    pg.click('#import-go')
    pg.wait_for_selector('#import', state='hidden')
    L = pg.evaluate('MDL.compile(window.__editor.cfg.layouts.find(l => l.id === "fromkip").doc).layout')
    print('imported pages', [(p['id'], len(p['widgets'])) for p in L['pages']])
    assert (L['w'], L['h']) == (1280, 720) and [p['id'] for p in L['pages']] == ['sailing', 'boat', 'chart', 'instruments']
    sog = next(w for w in L['pages'][0]['widgets'] if w['id'] == 'sog')
    assert (sog['x'], sog['y'], sog['w'], sog['h'], sog['unit']) == (4, 44, 312, 219, 'kn'), sog
    pg.wait_for_selector('.w[data-id="sog"]')
    time.sleep(5.2)                         # live values; the toast goes away
    pg.screenshot(path='13_imported_layout.png')
    # a downloaded file, added to the same layout as a grid; only the Boat dashboard
    pg.click('#import-open')
    pg.select_option('#import-source', 'file')
    assert pg.is_visible('#import-file')
    pg.set_input_files('#import-file', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'examples', 'kip-config.json'))
    pg.wait_for_selector('#import-dashboards input')
    pg.select_option('#import-target', 'add')
    assert pg.is_disabled('#import-orientation')
    assert pg.input_value('#import-placement') == 'free', 'the dialog keeps the last choices'
    pg.select_option('#import-placement', 'grid')
    for d in ('Sailing', 'Chart', 'Instruments'):
        pg.uncheck(f'#import-dashboards input[data-dashboard="{d}"]')
    assert pg.inner_text('#import-summary') == '1 page, 9 widgets', pg.inner_text('#import-summary')
    pg.click('#import-go')
    L2 = pg.evaluate('window.__editor.cfg.layouts.find(l => l.id === "fromkip").doc.pages')
    assert [(p['id'], p['layout']) for p in L2] == [(i, {'mode': 'free'}) for i in ('sailing', 'boat', 'chart', 'instruments')] + [('boat2', {'mode': 'grid', 'size': '3x3'})], [(p['id'], p['layout']) for p in L2]
    pg.click('#undo')
    assert len(pg.evaluate('window.__editor.cfg.layouts.find(l => l.id === "fromkip").doc.pages')) == 4
    # not a KIP file: refused with the reason, nothing to import
    pg.click('#import-open')
    pg.select_option('#import-source', 'file')
    pg.set_input_files('#import-file', files=[{'name': 'other.json', 'mimeType': 'application/json', 'buffer': b'{"pages": []}'}])
    pg.wait_for_function('document.getElementById("import-info").textContent.startsWith("Cannot read it")')
    assert pg.is_disabled('#import-go')
    pg.click('#import .dialog button:text-is("Cancel")')
    # the real server
    pg.unroute('**/skServer/loginStatus'); pg.unroute('**/signalk/v1/applicationData/**')
    if SECURITY:                            # it keeps applicationData: one configuration in each scope
        for scope, name in (('global', 'default'), ('user', 'mine')):
            urlopen(urllib.request.Request(BASE + f'/signalk/v1/applicationData/{scope}/kip/11', json.dumps({name: KIP}).encode(), {'Content-Type': 'application/json'}, method='POST'))
        pg.click('#import-open')
        pg.wait_for_selector('#import-go')
        opts = pg.locator('#import-source option').all_inner_texts()
        print('import sources from the server', opts)
        assert opts[:2] == ['KIP, global: default', 'KIP, user: mine'] and len(opts) == 3, opts
        assert pg.inner_text('#import-info') == 'KIP configuration, version 12: 4 dashboards'
    else:                                   # no configurations listed, applicationData never asked
        asked = []
        pg.on('request', lambda r: asked.append(r.url) if 'applicationData' in r.url else None)
        pg.click('#import-open')
        pg.wait_for_selector('#import-file')
        assert pg.locator('#import-source option').all_inner_texts() == ['a file (KipConfig.json, SkipConfig.json)…']
        assert 'No KIP or SKip configuration is saved on this server' in pg.inner_text('#import .dialog p.muted >> nth=0')
        assert asked == [], asked
    pg.click('#import .dialog button:text-is("Cancel")')
    pg.click('#save'); time.sleep(2)
    assert any(l['id'] == 'fromkip' for l in state()['config']['layouts']), 'imported layout saved'

    # the drawn widgets: the example pasted as MDL into a new layout, demo values first
    ex = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'examples', 'instruments.mdl')).read()
    pg.evaluate('window.__editor.cfg.layouts.find(l => l.id === "fromkip").name = "New instruments"')
    pg.click('button[data-view=source]')
    pg.fill('#source', ex)
    pg.click('#source-apply')
    pg.click('button[data-view=layouts]')
    assert pg.evaluate('window.__editor.compileError') is None
    def show(i, wid):
        pg.click(f'#sidebar .list >> nth=1 >> li >> nth={i}')
        pg.wait_for_selector(f'.w[data-id="{wid}"]')
    # live values for the paths the sample data does not have: the attitude and a notification are objects
    pg.evaluate("""() => new Promise(done => {
      const ws = new WebSocket(location.origin.replace('http', 'ws') + '/signalk/v1/stream?subscribe=none')
      const d = Math.PI / 180
      const send = () => ws.send(JSON.stringify({ context: 'vessels.self', updates: [{ source: { label: 'e2e' }, timestamp: new Date().toISOString(), values: Object.entries({
        'navigation.attitude': { roll: -12 * d, pitch: 3 * d, yaw: 0 },
        'electrical.batteries.house.capacity.stateOfCharge': 0.64, 'electrical.batteries.house.voltage': 12.9, 'electrical.batteries.house.current': 8.2,
        'electrical.chargers.main.mode': 'eco', 'tanks.fuel.0.currentLevel': 0.1,
        'notifications.environment.inside.bilge': { state: 'alarm', message: 'Water <b>in</b> the bilge', method: ['visual', 'sound'] }
      }).map(([path, value]) => ({ path, value })) }] }))
      ws.onopen = () => { send(); window.__feed = setInterval(send, 1000); window.__feedWs = ws; setTimeout(done, 500) }
    })""")
    svg = lambda wid: pg.locator(f'.w[data-id="{wid}"] svg').first.inner_html()
    show(0, 'wind1')
    time.sleep(6)
    assert 'AWS kn' in svg('wind1') and 'NaN' not in svg('wind1')
    pg.screenshot(path='14_instruments_wind.png')
    show(1, 'pos'); time.sleep(1.5)
    import re                               # the position of the sample data
    assert re.search(r"\d\d°\d\d\.\d{3}'N", svg('pos')) and re.search(r"\d{3}°\d\d\.\d{3}'E", svg('pos')), svg('pos')
    show(2, 'heel1'); time.sleep(1)
    assert '12°P' in svg('heel1') and '12°P' in svg('att')
    show(3, 'house'); time.sleep(1)
    assert '64%' in svg('house') and '12.9 V' in svg('house') and '8.2 A' in svg('house')
    fill = lambda wid: pg.evaluate(f'getComputedStyle(document.querySelector(\'.w[data-id="{wid}"]\')).backgroundColor')
    assert fill('fuel') == 'rgb(255, 59, 48)' and fill('water') != fill('fuel'), 'a tank in its alarm zone fills the box'
    pg.screenshot(path='15_instruments_power.png')
    show(4, 'bilge'); time.sleep(1)
    assert 'ALARM' in svg('bilge') and '&lt;b&gt;in&lt;/b&gt;' in svg('bilge') and pg.locator('.w[data-id="bilge"] b').count() == 0, 'text from Signal K is escaped'
    show(5, 'ap')                           # the server's autopilot, in standby
    pg.wait_for_function("document.querySelector('.w[data-id=\"ap\"]').textContent.includes('HEADING')")
    assert all(t in svg('ap') for t in ['STANDBY', 'TACK PORT', '+10', 'Route']) and 'TARGET' not in svg('ap')
    pg.click('.w[data-id="ap"]')
    labels = pg.locator('#inspector .field label').all_inner_texts()
    pg.screenshot(path='16_autopilot.png')
    assert 'tacks' in labels and 'Action' not in labels and 'path' not in labels, labels
    # every new type from the palette, on a free page: compiles, draws, no NaN
    pg.click('text=+ Page')
    pg.select_option('.inspector select >> nth=0', 'free')
    new = pg.evaluate('MDL.NEW_TYPES.flatMap(g => g.types)')
    for t in new:
        pg.click(f'#palette button[title="Add a {t}"]')
        assert pg.evaluate('window.__editor.compileError') is None, t
        assert 'NaN' not in pg.locator('.w.sel svg').first.inner_html(), t
    assert pg.evaluate("window.__editor.cfg.layouts.find(l => l.id === window.__editor.layoutId).doc.plans.length") == 1, 'a boat widget brings a drawing'
    # the inspector: options of a select; zones offered from the server's metadata
    pg.click('#sidebar .list >> nth=1 >> li >> nth=3')
    pg.click('.w[data-id="mode"]')
    labels = pg.locator('#inspector .field label').all_inner_texts()
    assert 'options' in labels and 'Toggle' not in labels, labels
    pg.evaluate("""() => { const e = window.__editor; e.pathInfo = e.pathInfo.filter(i => i.path !== 'electrical.batteries.house.voltage')
      e.pathInfo.push({ path: 'electrical.batteries.house.voltage', units: 'V', kind: 'number', zones: [{ upper: 11.5, state: 'alarm' }, { lower: 14.6, state: 'warn' }] }) }""")
    pg.click('.w[data-id="volts"]')
    pg.click('#zones-sk')
    assert pg.evaluate("""window.__editor.compiled.layout.pages.flatMap(p => p.widgets).find(w => w.id === 'volts').zones""") == [[None, 11.5, 'alarm'], [14.6, None, 'warn']]
    pg.click('#undo')
    pg.evaluate('clearInterval(window.__feed); window.__feedWs.close()')
    # a display with older firmware (cockpit, renamed bridge above): the editor says what it will not show
    pg.click('button[data-view=displays]')
    row = pg.locator('tr:has(td b:text-is("bridge"))')
    if row.locator('button:text-is("Add")').count(): row.locator('button:text-is("Add")').click()
    lid = pg.evaluate('window.__editor.layoutId')
    pg.locator('tr:has(td b:text-is("bridge")) select').first.select_option(lid)
    assert 'firmware 0.4.4 does not show: position, clock' in pg.locator('tr:has(td b:text-is("bridge"))').inner_text()
    pg.click('#save'); time.sleep(2.5)
    assert next(d for d in state()['displays'] if d['id'] == 'bridge')['pages'][0]['id'] == 'wind'

    # the buttons of the autopilot, as a display sends them, to the pretend pilot of the server
    # (test-e2e/fake-pilot, registered with the autopilot API)
    import urllib.error
    self_url = BASE + '/signalk/v1/api/vessels/self/'
    def press(event, value=None):
        body = json.dumps({'value': {k: v for k, v in dict(page='pilot', id='ap', event=event, value=value).items() if v is not None}}).encode()
        r = urllib.request.Request(self_url + 'displays/bridge/event', body, {'Content-Type': 'application/json'}, method='PUT')
        try: a = json.load(urlopen(r))
        except urllib.error.HTTPError as e: a = json.load(e)
        for _ in range(50):                 # the answer may come later: ask for it
            if a.get('state') != 'PENDING': break
            time.sleep(0.1)
            href = a['href']
            a = json.load(urlopen(self_url.split('/signalk/')[0] + href))
        return a['statusCode']
    def value(path): return json.load(urlopen(self_url + path.replace('.', '/')))['value']
    AP = 'steering.autopilot.'
    assert value(AP + 'state') == 'standby'
    assert press('adjust', 10) == 400, 'no corrections in standby'
    assert press('mode', 0) == 200 and value(AP + 'state') == 'auto' and value(AP + 'engaged') is True
    t0 = value(AP + 'target')
    assert press('adjust', -10) == 200 and abs(t0 - value(AP + 'target') - 0.174533) < 1e-4
    assert press('tack', 1) == 400
    note = value('displays.bridge.command')['cmds'][0]
    assert note == {'id': 'ap', 'prop': 'text', 'value': 'Tack works in wind mode only'}, note
    assert press('mode', 1) == 200 and value(AP + 'state') == 'wind' and press('tack', 1) == 200
    assert press('mode', 7) == 400 and press('adjust', 90) == 400 and value(AP + 'state') == 'wind'
    assert press('standby') == 200 and value(AP + 'state') == 'standby'
    b.close()

print('JS errors:', errors)
assert not [e for e in errors if 'favicon' not in e]
print('E2E PASSED')

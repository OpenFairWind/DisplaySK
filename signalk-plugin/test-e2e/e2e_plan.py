# The editor of the boat's drawings, the previews of the switch panel widgets and the demo boat,
# against the demo (start it afresh first, in a CONF of its own):
#   SK=... CONF=/tmp/democonf SK_PORT=3400 demo/run.sh &
#   SK_PORT=3400 CHROME=/path/to/chrome python3 e2e_plan.py
import json, os, time, urllib.error, urllib.request
from playwright.sync_api import sync_playwright

BASE = 'http://localhost:' + os.environ.get('SK_PORT', '3400')
SELF = BASE + '/signalk/v1/api/vessels/self/'
get = lambda url: json.load(urllib.request.urlopen(url))
value = lambda p: get(SELF + p.replace('.', '/'))['value']

def put(path, v):
    r = urllib.request.Request(SELF + path.replace('.', '/'), json.dumps({'value': v}).encode(), {'Content-Type': 'application/json'}, method='PUT')
    try: a = json.load(urllib.request.urlopen(r))
    except urllib.error.HTTPError as e: a = json.load(e)
    return a.get('statusCode')

def event(page, id, ev, v):          # as a display sends it
    return put('displays.mast.event', {'page': page, 'id': id, 'event': ev, 'value': v})

def until(what, f):
    for _ in range(60):
        if f(): return
        time.sleep(0.1)
    raise AssertionError(what)

# the demo boat answers what the widgets send, through the plugin
sw = 'electrical.switches.'
assert event('lights', 'l_nav', 'change', 1) in (200, 202)
until('navigation lights', lambda: value(sw + 'navigation.state') is True)
event('lights', 'd_fore', 'change', 0.7)
until('dimmer', lambda: value(sw + 'forecabin.dimmingLevel') == 0.7 and value(sw + 'forecabin.state') is True)
event('lights', 'd_fore', 'switch', 0)
until('dimmer button', lambda: value(sw + 'forecabin.state') is False)
event('lights', 'l_tint', 'change', 1)
until('red light', lambda: value(sw + 'saloon.color') == 'red')
event('power', 'inv', 'change', 2)
until('charge only', lambda: value('electrical.inverters.main.mode') == 'charge')
event('power', 'inv', 'change', 0)
event('power', 'limit', 'change', 5)
until('shore limit', lambda: value('electrical.ac.shore.currentLimit') == 5 and value('electrical.ac.shore.phase.single.current') <= 5)
event('lights', 'l_off', 'click', None)
until('all off', lambda: not any(value(sw + k + '.state') for k in ['saloon', 'galley', 'cockpit', 'head']))
event('lights', 'd_sal', 'switch', 1)

errors = []
with sync_playwright() as p:
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-sandbox'])
    pg = b.new_page(viewport={'width': 1500, 'height': 900})
    pg.on('pageerror', lambda e: errors.append(str(e)))
    pg.on('console', lambda m: errors.append(m.text) if m.type == 'error' else None)
    pg.goto(BASE + '/displaysk-editor/')
    pg.wait_for_selector('.w[data-id="side1"] polygon')
    svg = lambda i: pg.locator(f'.w[data-id="{i}"] svg').first.inner_html()
    until('live values', lambda: 'Since start' in svg('fuel') and '/ 79 l' in svg('fuel'))
    names = ['Overview', 'Lights', 'Power', 'Hydraulics']
    for i, n in enumerate(names):
        pg.click(f'#sidebar .list >> nth=1 >> li >> nth={i}')
        time.sleep(0.5)
        for w in pg.locator('.w svg').all(): assert 'NaN' not in w.inner_html() and 'undefined' not in w.inner_html(), n
        pg.screenshot(path=f'2{i}_demo_{n.lower()}.png')
    pg.click('#sidebar .list >> nth=1 >> li >> nth=1')
    # a light seen in the drawing
    lit = lambda: pg.locator('.w[data-id="top2"] polygon[fill="#ffe9a8"]').count()
    n0 = lit()
    put(sw + 'head.state', True)
    until('the head lights up in the drawing', lambda: lit() == n0 + 1)
    put(sw + 'head.state', False)
    # inspector: a switch sends to its own path
    pg.click('.w[data-id="l_deck"]')
    labels = pg.locator('#inspector .field label').all_inner_texts()
    assert 'Events' not in labels and 'Toggle' not in labels and 'swatch' in labels, labels
    pg.click('.w[data-id="tabs2"]', position={'x': 5, 'y': 5})
    assert 'Action' not in pg.locator('#inspector .field label').all_inner_texts()

    # ---- the drawings
    ed = 'window.__editor.cfg.layouts.find(l => l.id === window.__editor.layoutId).doc'
    plans = lambda: pg.evaluate(ed + '.plans')
    before = plans()
    pg.click('#plan-new-top')
    pg.wait_for_selector('#plan-canvas .plan-shape')
    assert pg.input_value('#plan-id') == 'top2', pg.input_value('#plan-id')
    pg.select_option('#plan-add', 'blank:other')
    assert pg.locator('#plan-canvas .plan-shape').count() == 0
    box = pg.locator('#plan-canvas').bounding_box()
    vb = [float(x) for x in pg.get_attribute('#plan-canvas', 'viewBox').split()]
    k = box['width'] / vb[2]
    at = lambda x, y: (box['x'] + (x - vb[0]) * k, box['y'] + (y - vb[1]) * k)
    points = lambda: pg.locator('#plan-canvas .plan-pt').count()
    # an area: three clicks and a double click
    pg.click('[data-tool=poly]')
    for q in [(100, 100), (500, 100), (500, 300)]: pg.mouse.click(*at(*q)); time.sleep(0.35)
    pg.mouse.dblclick(*at(100, 300))
    assert points() == 4 and pg.locator('#plan-canvas .plan-shape').count() == 1
    shape = lambda i=-1: pg.evaluate('(i) => { const c = document.querySelectorAll("#plan-canvas .plan-shape > *"); return c[i < 0 ? c.length + i : i].getAttribute("points") }', i)
    assert shape().startswith('100,100 500,100 500,300 100,300'), shape()
    # move a corner, add one, make it round, take it away
    pg.mouse.move(*at(500, 300)); pg.mouse.down(); pg.mouse.move(*at(560, 330), steps=5); pg.mouse.up()
    assert '560,330' in shape(), shape()
    pg.mouse.move(*at(300, 100)); pg.mouse.down(); pg.mouse.move(*at(300, 60), steps=5); pg.mouse.up()
    assert points() == 5 and '300,60' in shape(), shape()
    pg.mouse.dblclick(*at(300, 60))
    assert pg.locator('.plan-pt.smooth').count() == 1 and len(shape().split()) > 10, shape()
    pg.uncheck('#plan-smooth')
    assert pg.locator('.plan-pt.smooth').count() == 0
    pg.keyboard.press('Delete')
    assert points() == 4
    # move it all; undo and redo
    here = shape()
    pg.mouse.move(*at(200, 200)); pg.mouse.down(); pg.mouse.move(*at(240, 200), steps=5); pg.mouse.up()
    assert shape().startswith('140,100'), shape()
    pg.keyboard.press('Control+z'); assert shape() == here
    pg.keyboard.press('Control+y'); assert shape().startswith('140,100')
    # box, circle, line, words
    def drag(tool, a, z):
        pg.click(f'[data-tool={tool}]'); pg.mouse.move(*at(*a)); pg.mouse.down(); pg.mouse.move(*at(*z), steps=4); pg.mouse.up()
    drag('rect', (700, 50), (800, 150)); drag('circle', (750, 300), (780, 300))
    pg.click('[data-tool=line]'); pg.mouse.click(*at(50, 350)); time.sleep(0.35); pg.mouse.click(*at(600, 380)); pg.keyboard.press('Enter')
    pg.click('[data-tool=text]'); pg.mouse.click(*at(300, 200)); pg.fill('#plan-text', 'SALOON')
    # the light: a path, its color; lit in the preview while the path is on
    pg.click('.plan-shapes li:last-child')          # the first one drawn is at the back
    pg.fill('#plan-state', sw + 'saloon.state'); pg.keyboard.press('Tab')
    pg.select_option('[data-k=oncolor]', 'stbd')
    first = lambda: pg.evaluate('document.querySelector("#plan-canvas .plan-shape > *").getAttribute("fill")')
    put(sw + 'saloon.state', False); time.sleep(1.5)
    pg.check('#plan-lit'); assert first() == '#30d158', first()
    pg.uncheck('#plan-lit')
    pg.screenshot(path='24_plan_editor_new.png')
    # an id already used is refused; a drawing in use is not deleted
    pg.fill('#plan-id', 'side'); pg.keyboard.press('Tab'); assert pg.input_value('#plan-id') == 'other'
    pg.fill('#plan-id', 'dinghy'); pg.keyboard.press('Tab')
    pg.select_option('#plan-pick', '0'); pg.click('#plan-delete')
    assert pg.locator('#plan-pick option').count() == 4
    pg.fill('#plan-id', 'profile'); pg.keyboard.press('Tab')
    pg.click('.plan-shapes li >> nth=-4')            # the hull
    pg.screenshot(path='25_plan_editor.png')
    pg.click('#plan-done')
    P = plans()
    assert [x['id'] for x in P] == ['profile', 'top', 'top2', 'dinghy'], P
    assert [s['kind'] for s in P[3]['shapes']] == ['poly', 'rect', 'circle', 'line', 'text'] and P[3]['shapes'][4]['text'] == 'SALOON'
    assert P[3]['shapes'][0]['attrs'] == {'fill': 'panel', 'stroke': 'fg', 'width': '4', 'points': '140,100 540,100 600,330 140,300', 'state': sw + 'saloon.state', 'oncolor': 'stbd'}, P[3]['shapes'][0]
    assert P[3]['shapes'][1]['attrs']['size'] == '100,100' and P[3]['shapes'][2]['attrs']['r'] == '30,30'
    assert pg.evaluate(ed + ".pages[0].widgets.find(w => w.id === 'side1').attrs.plan") == 'profile', 'the widgets follow the new id'
    assert pg.evaluate('window.__editor.compileError') is None
    # one step of undo for all of it; Cancel changes nothing
    pg.click('#undo'); assert plans() == before
    pg.click('#redo'); assert len(plans()) == 4
    pg.click('#plan-list li >> nth=3')
    pg.wait_for_selector('#plan-canvas .plan-shape')
    pg.on('dialog', lambda d: d.accept())
    pg.locator('#plan-canvas [data-i="1"]').click(force=True); pg.keyboard.press('Delete')
    pg.click('#plan-cancel'); assert plans() == P
    # shown by a widget, saved, and sent to the display: only the drawings that are shown
    pg.click('#sidebar .list >> nth=1 >> li >> nth=1')
    pg.click('.w[data-id="top2"]')
    pg.locator('#inspector select', has=pg.locator('option[value=dinghy]')).select_option('dinghy')
    pg.wait_for_selector('.w[data-id="top2"] text:has-text("SALOON")')
    pg.click('#save')
    def sent():
        try: return [x['id'] for x in value('displays.mast.config')['plans']]
        except (KeyError, urllib.error.HTTPError): return []
    until('the display gets the drawing', lambda: sorted(sent()) == ['dinghy', 'profile', 'top'])

    # ---- a drawing traced from a picture: a sheet with the demo boat from above and from the side
    n = len(plans())
    pg.click('#plan-new-import')
    pg.wait_for_selector('#imp-drop')
    assert pg.is_disabled('#imp-create')
    pg.set_input_files('#imp-file', {'name': 'plan.pdf.png', 'mimeType': 'image/png', 'buffer': b'%PDF-1.4 not a picture'})
    pg.wait_for_selector('.toast:has-text("not a picture")')
    sheet = pg.evaluate('''() => {
      const c = MDL.compilePlans({ plans: ['side', 'top'].map(v => Plans.make(v, Plans.BOATS.x362)) })
      const draw = (p, x, y, only) => `<g transform="translate(${x} ${y})" fill="none" stroke="#000" stroke-width="4">` + p.shapes.filter(only).map(s => {
        const f = MDL.planFlatten(s.pts, s.s || '0'.repeat(s.pts.length / 2), s.k === 'poly')
        return `<${s.k === 'poly' ? 'polygon' : 'polyline'} points="${f.join(' ')}"/>` }).join('') + '</g>'
      return `<svg xmlns="http://www.w3.org/2000/svg" width="2600" height="2100"><rect width="2600" height="2100" fill="#fff"/>` +
        draw(c.side, 60, 40, s => s.k !== 'text' && !s.state) + draw(c.top, 1330, 700, s => s.sw > 2) + '<text x="1700" y="1300" font-size="40" font-family="sans-serif">A YACHT</text></svg>'
    }''')
    pg.set_input_files('#imp-file', {'name': 'sheet.svg', 'mimeType': 'image/svg+xml', 'buffer': sheet.encode()})
    pg.wait_for_selector('.imp-traced')
    views = pg.locator('#imp-views button').all_inner_texts()
    assert sorted(v.split()[-1] for v in views) == ['side', 'top'], views
    pg.click('#imp-views button:has-text("top")')
    assert pg.input_value('#imp-view') == 'top'
    pg.fill('#imp-length', '10.73')
    until('the size in metres', lambda: '11.5 ×' in pg.inner_text('#imp-status'))
    traced = lambda: pg.locator('.imp-traced').count()
    n0 = traced(); assert n0 > 6, n0
    pg.uncheck('#imp-areas'); assert traced() == 1
    pg.check('#imp-lines'); assert traced() > 1
    pg.uncheck('#imp-lines'); pg.check('#imp-areas'); assert traced() == n0
    # turned and mirrored back again
    for _ in range(4): pg.click('#imp-turn')
    pg.click('#imp-mirror'); pg.click('#imp-mirror')
    assert '11.5 ×' in pg.inner_text('#imp-status')
    pg.screenshot(path='26_plan_import.png')
    # a drag chooses another part, a click one of the drawings that were found
    b2 = pg.locator('#imp-sheet svg').bounding_box()
    pg.mouse.move(b2['x'] + 5, b2['y'] + 5); pg.mouse.down(); pg.mouse.move(b2['x'] + 100, b2['y'] + 60, steps=4); pg.mouse.up()
    pg.locator('.imp-found').first.wait_for(); assert pg.locator('.imp-found').count() == 2
    pg.click('#imp-views button:has-text("top")')
    pg.click('#imp-create'); pg.wait_for_selector('#plan-canvas image')
    assert pg.locator('#plan-canvas .plan-shape').count() == n0
    assert pg.input_value('#plan-id') == 'top3', pg.input_value('#plan-id')
    pg.screenshot(path='27_plan_imported.png')
    # the picture belongs to this drawing only; the sheet is still there for the other view
    pg.select_option('#plan-pick', '0'); assert pg.locator('#plan-canvas image').count() == 0
    pg.click('#plan-import-open'); pg.wait_for_selector('.imp-traced')
    pg.click('#imp-views button:has-text("side")'); pg.uncheck('#imp-behind'); pg.click('#imp-create')
    pg.wait_for_selector('#plan-import', state='hidden')
    assert pg.input_value('#plan-id') == 'side', pg.input_value('#plan-id')
    pg.click('#plan-undo'); assert pg.locator('#plan-pick option').count() == n + 1
    # Esc closes the import only; a picture from the clipboard
    pg.click('#plan-import-open'); pg.wait_for_selector('.imp-traced'); pg.keyboard.press('Escape')
    pg.wait_for_selector('#plan-import', state='hidden'); assert pg.is_visible('#plan-canvas')
    pg.click('#plan-import-open')
    pg.evaluate('''async () => {
      const c = document.createElement('canvas'); c.width = 600; c.height = 300
      const g = c.getContext('2d'); g.fillStyle = '#fff'; g.fillRect(0, 0, 600, 300); g.lineWidth = 4; g.strokeRect(50, 50, 500, 200)
      const d = new DataTransfer(); d.items.add(new File([await new Promise(r => c.toBlob(r))], 'image.png', { type: 'image/png' }))
      window.dispatchEvent(new ClipboardEvent('paste', { clipboardData: d, bubbles: true, cancelable: true }))
    }''')
    until('the pasted picture', lambda: traced() == 1)
    pg.click('#imp-create'); pg.wait_for_selector('#plan-import', state='hidden')
    assert pg.locator('#plan-canvas .plan-shape').count() == 1
    pg.click('#plan-done')
    assert len(plans()) == n + 2 and pg.evaluate('window.__editor.compileError') is None
    pg.click('#plan-list li >> nth=0'); pg.click('#plan-import-open'); pg.click('#imp-cancel'); pg.click('#plan-cancel')
    assert len(plans()) == n + 2

    # a new layout from the demo
    pg.click('text=+ New'); pg.select_option('#new-layout-from', 'x362'); pg.fill('#new-layout-name', 'Second boat'); pg.click('text=Create')
    until('the example', lambda: len(plans()) == 2 and pg.evaluate(ed + '.pages.length') == 4)
    b.close()

print('JS errors:', errors)
assert not [e for e in errors if 'favicon' not in e]
print('PLAN E2E PASSED')

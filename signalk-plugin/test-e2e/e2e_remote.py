# DisplaySK Remote web app against a real Signal K server with three simulated displays
# (mast, cockpit, helm: see reset.sh + `node fake_display.js helm`).
import json, os, time
from playwright.sync_api import sync_playwright
from sk_env import BASE, TLS, login, urlopen

def sk(path):
    return json.load(urlopen(BASE + '/signalk/v1/api/vessels/self/' + path.replace('.', '/')))
def page_of(d):
    return {x['id']: x['pageId'] for x in sk('displays.list')['value']}[d]

errors = []
with sync_playwright() as p:
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-sandbox'])
    pg = b.new_page(viewport={'width': 390, 'height': 844}, device_scale_factor=2, is_mobile=True, has_touch=True, ignore_https_errors=TLS)
    login(pg, 'crew')                     # a read/write user: the remote needs no admin
    pg.on('pageerror', lambda e: errors.append(str(e)))
    pg.on('console', lambda m: errors.append(m.text) if m.type == 'error' else None)
    pg.goto(BASE + '/displaysk-remote/')
    pg.wait_for_function('document.querySelectorAll(".disp").length >= 3', timeout=15000)
    names = pg.locator('.disp h3').all_inner_texts()
    print('displays:', names)
    pages = pg.evaluate('window.__remote.list.map(d => [d.id, d.pages.map(p => p.id).join(","), d.pageId])')
    print('pages per display:', pages)
    pg.screenshot(path='r1_start.png', full_page=True)

    # set a page on one display
    card = pg.locator('.disp', has=pg.locator('h3', has_text='Mast'))
    card.locator('.pages button', has_text='Boat').click()
    time.sleep(1)
    assert page_of('mast') == 'boat'
    assert 'cur' in card.locator('.pages button', has_text='Boat').get_attribute('class')
    card.locator('button[title="Next page"]').click(); time.sleep(1)
    assert page_of('mast') == 'sail', 'next wraps around'

    # create two scenes in edit mode
    def new_scene(name, assign):
        pg.click('#edit-btn')
        pg.click('.scene.add')
        pg.locator('.chips button', has_text=name).click()
        for row in pg.locator('.assign').all():
            disp = row.locator('.name').inner_text().strip()
            sel = row.locator('select')
            if disp in assign:
                v = assign[disp]
                sel.select_option(v if v else '')
        pg.screenshot(path=f'r2_edit_{name}.png', full_page=True)
        pg.click('.sheet-actions button.primary')
        time.sleep(0.8)
        pg.click('#edit-btn')
    new_scene('Anchoring', {'Mast': 'boat', 'cockpit': 'wind', 'helm': ''})
    new_scene('Sailing', {'Mast': 'sail', 'cockpit': 'sail', 'helm': 'nav'})
    scenes = sk('displays.scenes')['value']
    print('scenes on server:', [(s['id'], s['icon'], s['pages']) for s in scenes])
    assert [s['id'] for s in scenes] == ['anchoring', 'sailing']
    assert 'helm' not in scenes[0]['pages'], "don't change"

    # apply scenes
    pg.locator('.scene', has_text='Anchoring').click(); time.sleep(1.2)
    assert (page_of('mast'), page_of('cockpit')) == ('boat', 'wind')
    assert 'active' in pg.locator('.scene', has_text='Anchoring').get_attribute('class')
    pg.screenshot(path='r3_anchoring.png', full_page=True)
    helm_before = page_of('helm')
    pg.locator('.scene', has_text='Sailing').click(); time.sleep(1.2)
    assert (page_of('mast'), page_of('cockpit'), page_of('helm')) == ('sail', 'sail', 'nav')
    assert 'active' not in pg.locator('.scene', has_text='Anchoring').get_attribute('class')
    act = sk('displays.activeScene')['value']
    assert act['id'] == 'sailing' and act['applied'] == 3
    # a manual change breaks the match
    pg.locator('.disp', has=pg.locator('h3', has_text='helm')).locator('.pages button', has_text='Wind').click(); time.sleep(1)
    cls = pg.locator('.scene', has_text='Sailing').get_attribute('class')
    assert 'active' not in cls and 'partial' in cls, cls

    # the fake displays really received the page changes
    mastlog = open('mast.log').read()
    assert 'displays.mast.page 3' in mastlog and 'displays.mast.page 0' in mastlog

    # edit an existing scene: rename + delete flow
    pg.click('#edit-btn')
    pg.locator('.scene', has_text='Sailing').click()
    pg.fill('.sheet input', 'Windward')
    pg.click('.sheet-actions button.primary'); time.sleep(0.8)
    assert [s['name'] for s in sk('displays.scenes')['value']] == ['Anchoring', 'Windward']
    assert [s['id'] for s in sk('displays.scenes')['value']] == ['anchoring', 'sailing'], 'id stays stable on rename'
    pg.click('#edit-btn')

    # night palette from the remote
    pg.click('#night-btn'); time.sleep(1)
    assert pg.evaluate('document.body.classList.contains("night")')
    assert 'displays.mast.night true' in open('mast.log').read()
    pg.screenshot(path='r4_night.png', full_page=True)
    pg.click('#night-btn'); time.sleep(1)

    # survives a reload and is persisted in the plugin configuration
    pg.reload(); pg.wait_for_selector('.scene:not(.add)')
    assert pg.locator('.scene:not(.add)').count() == 2
    b.close()

conf = json.load(open(os.environ.get('CONF', '/tmp/skconf') + '/plugin-config-data/displaysk-editor.json'))
assert [s['id'] for s in conf['configuration']['scenes']] == ['anchoring', 'sailing']
print('JS errors:', errors)
assert not [e for e in errors if 'favicon' not in e]
print('REMOTE E2E PASSED')

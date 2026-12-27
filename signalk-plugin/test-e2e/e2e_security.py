# Who may do what, with security on: nobody logged in, a read-only user (guest), a read/write
# user (crew), an admin, and device tokens, in the editor, the remote and the plugin's routes.
#   SECURITY=1 [TLS=1] sh reset.sh && SECURITY=1 [TLS=1] python3 e2e_security.py
import json, os, sys, time, urllib.error, urllib.request
from playwright.sync_api import sync_playwright
from sk_env import AUTH, BASE, READONLY, SECURITY, TLS, login, token, urlopen

assert SECURITY, 'run with SECURITY=1'
failed = []
def check(name, ok, info=''):
    print('ok  ' if ok else 'FAIL', name, '' if ok else info, flush=True)
    if not ok: failed.append(name)

API = '/plugins/displaysk-editor'
VESSEL = '/signalk/v1/api/vessels/self/'
def status(path, bearer, method='GET', value=None):
    body = None if value is None else json.dumps(value).encode()
    try: return urlopen(urllib.request.Request(BASE + path, body, {'Content-Type': 'application/json'}, method=method), bearer).status
    except urllib.error.HTTPError as e: return e.code
def state(): return json.load(urlopen(BASE + API + '/api/state'))
def page_of(d): return next(x['page'] for x in state()['displays'] if x['id'] == d)

# --- the routes and PUTs
WHO = {'nobody': '', 'guest': token('guest'), 'crew': token('crew'), 'admin': token('admin'),
       'device': AUTH['devices']['helm'], 'read-only device': AUTH['devices']['reader'], 'bad token': 'x.y.z'}
png = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'public', 'splash-default.png'), 'rb').read()
urlopen(urllib.request.Request(BASE + API + '/api/splash', png, {'Content-Type': 'application/octet-stream'}, method='PUT'))
splash = state()['splash']['hash']
for who, t in WHO.items():
    reads, writes, admin = who != 'bad token' and (READONLY or who != 'nobody'), who in ('crew', 'admin', 'device'), who == 'admin'
    for path, method, value, may in (
            (API + '/api/state', 'GET', None, admin),
            (API + '/api/config', 'PUT', state()['config'], admin),
            (API + '/api/displays/helm/page', 'POST', {'value': 0}, admin),
            (API + '/splash/' + splash, 'GET', None, reads),
            (VESSEL + 'displays/list', 'GET', None, reads),
            (VESSEL + 'displays/helm/page', 'PUT', {'value': 0}, writes),
            (VESSEL + 'displays/scene', 'PUT', {'value': 'none'}, writes)):
        c = status(path, t, method, value)
        refused = c in (401, 403)
        check(f'{who}: {method} {path.replace(splash, "<hash>")} {"allowed" if may else "refused"}', refused != may, f'HTTP {c}')
        if path.endswith('/config') and may: time.sleep(3)      # the plugin restarts
urlopen(urllib.request.Request(BASE + API + '/api/splash', method='DELETE'))

with sync_playwright() as p:
    b = p.chromium.launch(executable_path=os.environ.get('CHROME') or None, args=['--no-sandbox'])
    errors = []
    def browser(user=None, **kw):
        ctx = b.new_context(ignore_https_errors=TLS, **kw)
        pg = ctx.new_page()
        pg.on('pageerror', lambda e: errors.append(str(e)))
        if user: login(pg, user)
        return ctx, pg
    def shown(pg, sel, ms=9000):
        try: pg.wait_for_selector(sel, timeout=ms); return True
        except Exception: return False
    phone = dict(viewport={'width': 390, 'height': 844}, is_mobile=True, has_touch=True)

    # --- the editor
    for user in (None, 'guest', 'crew'):
        ctx, pg = browser(user)
        pg.goto(BASE + '/displaysk-editor/')
        check(f'editor, {user or "nobody"}: asks for an administrator', shown(pg, '#login:not(.hidden)'))
        ctx.close()

    ctx, pg = browser()
    pg.goto(BASE + '/displaysk-editor/')
    pg.wait_for_selector('#login:not(.hidden)')
    login(pg, 'admin')                      # in another tab
    pg.click('#login-retry')
    check('editor: Retry after the login opens it', shown(pg, '.w'))
    time.sleep(4)
    n = pg.evaluate('(window.__editor.pathInfo || []).length')
    check('editor: Retry also reads the server\'s paths', n > 0, f'{n} paths')
    n = pg.evaluate('Object.keys(window.__editor.values).length')
    check('editor: live values', n > 0, f'{n} values')

    # the session ends with unsaved changes: they must survive the new login
    pg.evaluate("window.__editor.cfg.layouts[0].name = 'Edited'")
    pg.click('text=+ Page')
    pg.click('#palette button[title="Add a value"]')      # an empty page is not saved
    pages = pg.evaluate('window.__editor.cfg.layouts[0].doc.pages.length')
    ctx.clear_cookies()
    pg.click('#save')
    check('editor: Save after the session ended asks for the login', shown(pg, '#login:not(.hidden)'))
    login(pg, 'admin')
    pg.click('#login-retry')
    pg.wait_for_selector('#login', state='hidden')
    time.sleep(1)
    now = pg.evaluate('[window.__editor.cfg.layouts[0].name, window.__editor.cfg.layouts[0].doc.pages.length]')
    check('editor: unsaved changes survive the login', now == ['Edited', pages], f'{now}, expected {["Edited", pages]}')
    if now == ['Edited', pages]:
        pg.click('#save'); time.sleep(3)
        check('editor: then they can be saved', state()['config']['layouts'][0]['name'] == 'Edited')
    ctx.close()

    # the server's own login page, from the overlay's link: a new tab, so the editor stays open
    if status('/admin/', token('admin')) == 200:
        ctx, pg = browser()
        pg.goto(BASE + '/displaysk-editor/')
        with ctx.expect_page() as tab: pg.click('#login a')
        adm = tab.value
        adm.wait_for_selector('input[type=password]')
        adm.fill('input[name=username], input[type=text]', 'admin')
        adm.fill('input[type=password]', AUTH['users']['admin'])
        adm.keyboard.press('Enter')
        adm.wait_for_selector('input[type=password]', state='detached')
        pg.click('#login-retry')
        check('editor: opens after the login on the server\'s page', shown(pg, '.w'))
        ctx.close()
    else:                                   # a local npm install of the server puts its admin page elsewhere
        print('skip the server\'s login page: /admin/ is not served by this installation')

    # --- the remote
    ctx, pg = browser(**phone)
    pg.goto(BASE + '/displaysk-remote/')
    if READONLY:
        check('remote, nobody, reading allowed: sees the displays', shown(pg, '.disp'))
        pg.locator('.disp', has=pg.locator('h3', has_text='Mast')).locator('button[title="Next page"]').click()
    ok = shown(pg, '#notice:not(.hidden) a[href*="login"]')
    if not READONLY: pg.screenshot(path='s1_remote_nobody.png')
    check('remote, nobody: asks for a login', ok, pg.inner_text('body')[:200])
    login(pg, 'crew')
    pg.reload()
    check('remote, after the login: displays', shown(pg, '.disp'))
    ctx.close()

    ctx, pg = browser('guest', **phone)
    pg.goto(BASE + '/displaysk-remote/')
    check('remote, guest: sees the displays', shown(pg, '.disp'))
    was = page_of('mast')
    pg.locator('.disp', has=pg.locator('h3', has_text='Mast')).locator('button[title="Next page"]').click()
    check('remote, guest: a page change asks for a user that can write', shown(pg, '#notice:not(.hidden) a[href*="login"]'))
    check('remote, guest: the page did not change', page_of('mast') == was)
    ctx.close()

    ctx, pg = browser('crew', **phone)
    pg.goto(BASE + '/displaysk-remote/')
    pg.wait_for_selector('.disp')
    was = page_of('mast')
    pg.locator('.disp', has=pg.locator('h3', has_text='Mast')).locator('button[title="Next page"]').click()
    time.sleep(1.5)
    check('remote, crew: changes the page', page_of('mast') != was)
    # the session ends while it is open
    ctx.clear_cookies()
    pg.locator('.disp', has=pg.locator('h3', has_text='Mast')).locator('button[title="Next page"]').click()
    check('remote: a page change after the session ended asks for the login', shown(pg, '#notice:not(.hidden) a[href*="login"]'))
    ctx.close()
    check('no JavaScript errors', not errors, errors)
    b.close()

print(f'{len(failed)} FAILED: {failed}' if failed else 'SECURITY E2E PASSED')
sys.exit(1 if failed else 0)

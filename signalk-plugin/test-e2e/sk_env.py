# The test server as reset.sh started it: SK_PORT, TLS=1 (https/wss with the server's
# self-signed certificate), SECURITY=1 (users and tokens in $CONF/e2e-auth.json).
import json, os, ssl, urllib.request

PORT = os.environ.get('SK_PORT', '3000')
TLS = os.environ.get('TLS') == '1'
SECURITY = os.environ.get('SECURITY') == '1'
READONLY = os.environ.get('READONLY') == '1'      # reading needs no login
CONF = os.environ.get('CONF', '/tmp/skconf')
BASE = ('https' if TLS else 'http') + '://localhost:' + PORT
AUTH = json.load(open(CONF + '/e2e-auth.json')) if SECURITY else None
_ctx = ssl._create_unverified_context() if TLS else None      # localhost, self-signed
_tokens = {}

def token(user):
    if user not in _tokens:
        body = json.dumps({'username': user, 'password': AUTH['users'][user]}).encode()
        r = urllib.request.Request(BASE + '/signalk/v1/auth/login', body, {'Content-Type': 'application/json'})
        _tokens[user] = json.load(urllib.request.urlopen(r, context=_ctx))['token']
    return _tokens[user]

def urlopen(req, bearer=None):
    """urllib's urlopen, as the admin when security is on (bearer: another token, '' = none)"""
    if isinstance(req, str): req = urllib.request.Request(req)
    if bearer is None: bearer = token('admin') if SECURITY else ''
    if bearer: req.add_header('Authorization', 'Bearer ' + bearer)
    return urllib.request.urlopen(req, context=_ctx)

def login(page, user):
    """log the browser in, as the server's login page does (session cookie)"""
    if not SECURITY: return
    r = page.request.post(BASE + '/signalk/v1/auth/login', data={'username': user, 'password': AUTH['users'][user]})
    assert r.ok, f'login as {user}: HTTP {r.status}'

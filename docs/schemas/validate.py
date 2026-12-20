#!/usr/bin/env python3
"""Check that the compiler's output matches the published schema.

    python3 docs/schemas/validate.py            (from the repository root)

Compiles every MDL file in signalk-plugin/examples/ with public/mdl.js (Node),
adds the per-display "rot" the plugin adds, and validates the result against
layout-v2.schema.json. Also validates host-test/example_layout.json, the copy the
firmware tests use, and every player config file (players/**/*.conf) against
player-config.schema.json. The sample KIP configuration (signalk-plugin/examples/
kip-config.json) is checked against kip-import.schema.json, and what the editor's
Import makes of it (MDL.importKip, free and grid) against the layout schema.
Needs Node and the Python package jsonschema.
"""
import glob
import json
import os
import subprocess
import sys

from jsonschema import Draft202012Validator

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
SCHEMA = json.load(open(os.path.join(ROOT, 'docs', 'schemas', 'layout-v2.schema.json')))
Draft202012Validator.check_schema(SCHEMA)
validator = Draft202012Validator(SCHEMA)

COMPILE = """
const m = require(process.argv[1]); const fs = require('fs');
const L = m.compile(fs.readFileSync(process.argv[2], 'utf8')).layout;
L.rot = L.h > L.w ? 90 : 0;
L.splash = { ms: 15000, bg: '#ffffff', hash: '', fmt: '', size: 0 };   // what the plugin adds (built-in logo)
process.stdout.write(JSON.stringify(L));
"""


def check(name, layout):
    errors = sorted(validator.iter_errors(layout), key=lambda e: list(e.path))
    for e in errors:
        print(f'{name}: {"/".join(map(str, e.path))}: {e.message}')
    print(f'{name}: {"OK" if not errors else "INVALID"}')
    return not errors


ok = True
mdl_js = os.path.join(ROOT, 'signalk-plugin', 'public', 'mdl.js')
for f in sorted(glob.glob(os.path.join(ROOT, 'signalk-plugin', 'examples', '*.mdl'))):
    out = subprocess.run(['node', '-e', COMPILE, mdl_js, f], capture_output=True, text=True, check=True).stdout
    ok &= check(os.path.relpath(f, ROOT), json.loads(out))
# KIP / SKip import: the sample configuration, then the layouts the editor makes of it
KSCHEMA = json.load(open(os.path.join(ROOT, 'docs', 'schemas', 'kip-import.schema.json')))
Draft202012Validator.check_schema(KSCHEMA)
kip = os.path.join(ROOT, 'signalk-plugin', 'examples', 'kip-config.json')
kerrors = list(Draft202012Validator(KSCHEMA).iter_errors(json.load(open(kip))))
for e in kerrors:
    print(f'{os.path.relpath(kip, ROOT)}: {"/".join(map(str, e.path))}: {e.message}')
print(f'{os.path.relpath(kip, ROOT)} (kip-import schema): {"OK" if not kerrors else "INVALID"}')
ok &= not kerrors
IMPORT = """
const m = require(process.argv[1]); const fs = require('fs');
const r = m.importKip(fs.readFileSync(process.argv[2], 'utf8'), { placement: process.argv[3] });
const L = m.compile(r.doc).layout; L.rot = L.h > L.w ? 90 : 0;
process.stdout.write(JSON.stringify(L));
"""
for placement in ('free', 'grid'):
    out = subprocess.run(['node', '-e', IMPORT, mdl_js, kip, placement], capture_output=True, text=True, check=True).stdout
    ok &= check(f'{os.path.relpath(kip, ROOT)} imported ({placement})', json.loads(out))
# a custom splash image, as index.js publishes it
out = subprocess.run(['node', '-e', COMPILE, mdl_js, os.path.join(ROOT, 'signalk-plugin', 'examples', 'default.mdl')], capture_output=True, text=True, check=True).stdout
L = json.loads(out)
L['splash'] = {'ms': 2500, 'bg': '#0a1b2c', 'hash': '7b7647f7', 'fmt': 'png', 'size': 30271}
ok &= check('default.mdl with a custom splash image', L)
ok &= check('host-test/example_layout.json', json.load(open(os.path.join(ROOT, 'host-test', 'example_layout.json'))))

# player configs: 'name = value' lines, as players/common/src/player_config.c reads them
PSCHEMA = json.load(open(os.path.join(ROOT, 'docs', 'schemas', 'player-config.schema.json')))
Draft202012Validator.check_schema(PSCHEMA)
pvalidator = Draft202012Validator(PSCHEMA)
for f in sorted(glob.glob(os.path.join(ROOT, 'players', '**', '*.conf*'), recursive=True)):
    if '/build' in f:
        continue
    conf = {}
    for line in open(f):
        line = line.strip()
        if not line or line.startswith('#'):
            continue
        k, _, v = line.partition('=')
        conf[k.strip()] = v.strip().strip('"\'')
    errors = list(pvalidator.iter_errors(conf))
    for e in errors:
        print(f'{os.path.relpath(f, ROOT)}: {"/".join(map(str, e.path))}: {e.message}')
    print(f'{os.path.relpath(f, ROOT)}: {"OK" if not errors else "INVALID"}')
    ok &= not errors
sys.exit(0 if ok else 1)

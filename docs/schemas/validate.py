#!/usr/bin/env python3
"""Check that the compiler's output matches the published schema.

    python3 docs/schemas/validate.py            (from the repository root)

Compiles every MDL file in signalk-plugin/examples/ with public/mdl.js (Node),
adds the per-display "rot" the plugin adds, and validates the result against
layout-v2.schema.json. Also validates host-test/example_layout.json, the copy the
firmware tests use. Needs Node and the Python package jsonschema.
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
ok &= check('host-test/example_layout.json', json.load(open(os.path.join(ROOT, 'host-test', 'example_layout.json'))))
sys.exit(0 if ok else 1)

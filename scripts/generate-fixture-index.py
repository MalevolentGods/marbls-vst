#!/usr/bin/env python3
"""Generate a C++ test inventory from the accepted, independently verified manifest."""
import hashlib
import json
from pathlib import Path
import sys

root = Path(__file__).resolve().parents[1]
manifest = root / 'tests/fixtures/manifest.json'
data = json.loads(manifest.read_text())
lines = ['// Generated from tests/fixtures/manifest.json; do not edit.\n',
         '// SHA256 ' + hashlib.sha256(manifest.read_bytes()).hexdigest() + '\n']
for f in data['fixtures']:
    if f['id'] == 'owned-reflections-30s' and '--local-music' not in sys.argv:
        continue
    values = [f['id'], f['family'], f['codec'], f['file'], f.get('oracle_file', ''), f['expected']]
    fields = [json.dumps(v) for v in values]
    fields += [str(f.get('rate', 0)), str(f.get('channels', 0)), str(f.get('depth', 0)),
               str(f.get('oracle_frames', 0)) + 'ull', 'true' if f.get('sparse') else 'false',
               str(f.get('trim', {}).get('apple_mp3_decoder_lead_frames', 0))]
    lines.append('{' + ','.join(fields) + '},\n')
destination = Path(sys.argv[1])
destination.parent.mkdir(parents=True, exist_ok=True)
destination.write_text(''.join(lines))

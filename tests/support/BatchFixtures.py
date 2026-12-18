# SPDX-License-Identifier: AGPL-3.0-only
"""Build temporary tooling inputs. Synthetic observations never qualify a host."""
import gzip
from pathlib import Path
import subprocess
import xml.etree.ElementTree as ET

FIXTURES = Path(__file__).resolve().parents[1] / 'fixtures'
DATA = FIXTURES / 'regression'


def configure(render, folder):
    template = ET.parse(DATA / 'routing.xml')
    template.find('.//ProcessorState').text = (DATA / 'template.bin').read_bytes().hex()
    render.TEMPLATE = folder / 'routing.xml.gz'
    render.TEMPLATE.write_bytes(gzip.compress(ET.tostring(template.getroot()), mtime=0))
    render.TEMPLATE_HASH = render.sha256(render.TEMPLATE)


def import_run(render, folder, ids, copies=None):
    manifest = FIXTURES / 'manifest.json'
    fixtures = {f['id']: f for f in render.read_json(manifest)['fixtures']}
    payloads = render.read_json(DATA / 'payloads.json')
    results = folder / 'results'
    results.mkdir(parents=True)
    rows, checks = [], []
    for fid in ids:
        fixture = fixtures[fid]
        row = {'id': fid}
        for key, field in [('source', 'file'), ('oracle', 'oracle_file')]:
            source = FIXTURES / fixture[field]
            target = folder / source.name
            if copies is not None:
                copies.append((source, source.stat().st_ctime_ns, target))
            # APFS clone gives the test a separate inode without copying sparse padding.
            subprocess.run(['/bin/cp', '-c', source, target], check=True)
            row[key] = target.name
        preset = gzip.decompress((DATA / (fid + '.preset.gz')).read_bytes())
        (results / (fid + '.mmucs')).write_bytes(preset)
        rows.append(row)
        checks.append(dict(id=fid, status='PASS', outcome='ACCEPTED', **payloads[fid]))
    plan = folder / 'plan.json'
    render.write_json(plan, dict(rows=rows, fixture_manifest_sha256=render.sha256(manifest)))
    render.write_json(results / 'verification.json', dict(status='PASS', rows=checks,
                      plan_sha256=render.sha256(plan), candidate_sha256='SYNTHETIC'))
    return folder

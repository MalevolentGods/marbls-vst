#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Resumable T076 native collection evidence. No Live input or plug-in commands."""
import argparse
import copy
import ctypes
import datetime
import hashlib
import importlib.util
import json
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

from render_batch_oracle import require, wave_info

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('collection_render', ROOT/'scripts/native-render-batch.py')
render = importlib.util.module_from_spec(spec)
spec.loader.exec_module(render)
sha256, owned_path, read_json, write_json = render.sha256, render.owned_path, render.read_json, render.write_json
STAGES = ('baseline', 'collected', 'collected-reopened', 'moved', 'relinked', 'recovered', 'reset', 'reset-reopened')
AUDIO = set(STAGES) - {'collected', 'relinked'}
ACTIONS = {
    'baseline': ['external_import', 'capture', 'working_edit', 'saved'],
    'collected': ['collect_sample_into_project', 'save_instruction_seen', 'saved'],
    'collected-reopened': ['closed_and_reopened', 'saved'],
    'moved': ['opened_moved_set', 'sample_status_observed', 'saved'],
    'relinked': ['recovery_observed', 'saved'],
    'recovered': ['closed_and_reopened', 'saved'],
    'reset': ['reset_to_capture', 'saved'],
    'reset-reopened': ['closed_and_reopened', 'saved'],
    'hide-source': ['sample_still_loaded'],
    'move-project': ['project_closed'],
}
SETTINGS = dict(render.SETTINGS, length_beats=4)
FRAMES = 96000


def now():
    return datetime.datetime.now(datetime.timezone.utc).isoformat()


def layout(number):
    require(number in range(3, 11), 'only Trials 03–10 belong to this workflow')
    # Both copy and typed fallback occur for both storage types.
    floating = number % 2 == 0
    return {'trial': number, 'fixture': 'WAV-'+('float' if floating else 'pcm')+'-48000-2ch-32bit',
            'storage': int(floating), 'route': 'typed-wav' if number in (5, 6, 9, 10) else 'source-copy',
            'working_transpose': -5 if floating else 7}


def prepare(args):
    require(not args.output.exists(), 'output must be new; Trials 01–02 are never modified')
    candidate = args.candidate.resolve(strict=True)
    helper = args.collection_helper.resolve(strict=True)
    manifest = read_json(args.manifest)
    fixtures = {f['id']: f for f in manifest['fixtures']}
    args.output.mkdir(parents=False)
    index = {'schema': 1, 'kind': 'mmucs-collection-trials', 'native_status': 'PENDING', 'trials': []}
    for number in range(3, 11):
        trial = layout(number); folder = args.output/('trial-%02d' % number); folder.mkdir()
        for name in ('sources', 'unavailable-sources', 'original', 'relocated', 'exports', 'records', 'events', 'evidence'):
            (folder/name).mkdir()
        fixture = fixtures[trial['fixture']]
        source = owned_path(args.manifest.resolve().parent, fixture['file'])
        require(sha256(source) == fixture['sha256'], 'fixture changed')
        target = folder/'sources'/source.name; shutil.copyfile(source, target)
        require(sha256(target) == fixture['sha256'], 'owned copy changed')
        seed_args = argparse.Namespace(output=folder/'seed', candidate=candidate, helper=args.helper,
            manifest=args.manifest, import_run=args.import_run, select=[trial['fixture']], pilot=False,
            remaining=False, batch_size=1, boundary=False)
        render.prepare(seed_args)
        seed_root = folder/'seed/batch-001'
        seed_plan = read_json(seed_root/'plan.json')
        launch = folder/'launch'; launch.mkdir()
        launch_rows = copy.deepcopy(seed_plan['rows'])
        for row in launch_rows:
            row['state'] = str((seed_root/row['state']).resolve())
        render.generate_set(launch_rows, [r['inspection'] for r in launch_rows], launch, 4)
        launch_plan = copy.deepcopy(seed_plan); launch_plan['settings'] = SETTINGS
        render.inspect_set(launch_plan, folder, launch/'prepared.als')
        project = 'Trial %02d Project' % number
        plan = dict(trial, schema=1, kind='mmucs-collection-trial', root=str(folder.resolve()),
            candidate=str(candidate), candidate_sha256=sha256(candidate),
            candidate_bundle_files=render.bundle_identity(candidate), helper=str(helper), helper_sha256=sha256(helper),
            render_helper=str(args.helper.resolve()), render_helper_sha256=sha256(args.helper),
            tools={str(p.relative_to(ROOT)): sha256(p) for p in
                   (Path(__file__), ROOT/'scripts/native-render-batch.py', ROOT/'scripts/render_batch_oracle.py', ROOT/'scripts/native-import-batch.py')},
            source=str(target.relative_to(folder)), source_sha256=fixture['sha256'],
            unavailable_source='unavailable-sources/'+source.name, original_project='original/'+project,
            relocated_project='relocated/'+project, seed_plan='seed/batch-001/plan.json',
            prepared_set='launch/prepared.als', prepared_set_sha256=sha256(launch/'prepared.als'),
            seed_plan_sha256=sha256(folder/'seed/batch-001/plan.json'), settings=SETTINGS,
            render_frames=FRAMES, native_status='PENDING', recorded_at=now())
        write_json(folder/'plan.json', plan)
        write_json(folder/'context.pending.json', dict(status='PENDING', candidate_sha256=plan['candidate_sha256'],
            host_version='12.2.7', host_path='', host_sha256='', loaded_module_path='',
            module_evidence='', module_evidence_sha256='', os_version='', architecture='arm64',
            pid=None, buffer_frames=None, processing_rate=48000, operator='', recorded_at=''))
        index['trials'].append({'trial': number, 'plan': str((folder/'plan.json').relative_to(args.output)), 'route': trial['route']})
    write_json(args.output/'index.json', index)
    return index


def load_plan(path):
    path = Path(path).resolve(strict=True); p = read_json(path); root = path.parent
    require(p.get('schema') == 1 and p.get('kind') == 'mmucs-collection-trial', 'unsupported collection plan')
    require(str(root) == p['root'], 'move only the owned Project, not the harness directory')
    for name in ('sources','unavailable-sources','original','relocated','exports','records','events','evidence'):
        require(owned_path(root, name).is_dir(), 'missing owned directory: '+name)
    require({k: p[k] for k in layout(p['trial'])} == layout(p['trial']), 'trial recipe changed')
    require(p['settings'] == SETTINGS and p['render_frames'] == FRAMES, 'unsupported settings')
    require(sha256(p['candidate']) == p['candidate_sha256'] and render.bundle_identity(p['candidate']) == p['candidate_bundle_files'], 'candidate changed')
    for key in ('helper', 'render_helper'):
        require(sha256(p[key]) == p[key+'_sha256'], key+' changed')
    for name, digest in p['tools'].items():
        require(sha256(owned_path(ROOT, name)) == digest, 'harness changed; prepare a fresh run')
    seed = owned_path(root, p['seed_plan']); require(sha256(seed) == p['seed_plan_sha256'], 'seed plan changed')
    render.load_plan(seed)
    require(sha256(owned_path(root, p['prepared_set'])) == p['prepared_set_sha256'], 'prepared collection Set changed')
    source, hidden = (owned_path(root, p[k]) for k in ('source', 'unavailable_source'))
    require(source.exists() != hidden.exists(), 'owned source must exist at exactly one recorded location')
    require(sha256(source if source.exists() else hidden) == p['source_sha256'], 'owned source changed')
    return p, root


def project_path(p, root, moved=False):
    return owned_path(root, p['relocated_project' if moved else 'original_project'])


def resolved_artifact(p, root, relative):
    """Historical Set paths follow only the explicitly journalled whole-project move."""
    path = owned_path(root, relative)
    prefix = Path(p['original_project'])
    if Path(relative).is_relative_to(prefix) and not project_path(p, root).exists():
        require((root/'events/move-project.intent.json').is_file(), 'unrecorded project move')
        path = owned_path(root, str(Path(p['relocated_project'])/Path(relative).relative_to(prefix)))
    return path


def observation_template(plan_path, stage):
    p, root = load_plan(plan_path)
    moved = stage in STAGES[3:]
    result = dict(schema=1, status='PENDING', stage=stage, plan_sha256=sha256(plan_path),
        context='context.json', context_sha256='', ui_evidence='', ui_evidence_sha256='',
        actions={a: False for a in ACTIONS[stage]}, operator='', recorded_at='')
    if stage in STAGES:
        result.update(saved_set=str(Path(p['relocated_project' if moved else 'original_project'])/(stage+'.als')),
                      saved_set_sha256='')
    if stage in AUDIO:
        result.update(export='exports/'+stage+'.wav', export_sha256='', export_complete=False,
                      settings=SETTINGS, settings_evidence='', settings_evidence_sha256='')
    if stage == 'moved': result['sample_status'] = ''  # Missing Sample or Ready
    if stage == 'relinked': result['folder_relink_performed'] = False
    if stage == 'reset-reopened': result['listening'] = {'status': 'PENDING', 'listener': '', 'notes': ''}
    return result


def evidence_file(root, observation, key):
    path = owned_path(root, observation[key])
    require(path.is_file() and path.stat().st_size > 0 and sha256(path) == observation[key+'_sha256'], 'missing/changed '+key)
    return path


def seal_observation(plan_path, draft, output, context=False):
    """Hash existing artifacts only; never infer native completion or actions."""
    p, root = load_plan(plan_path); obs = read_json(draft)
    require(obs['status'] == 'COMPLETE', 'finish native observations before sealing')
    keys = ['module_evidence'] if context else ['context', 'ui_evidence']
    if context:
        for key in ('host',): obs[key+'_sha256'] = sha256(obs[key+'_path'])
    elif obs.get('stage') in STAGES:
        obs['saved_set_sha256'] = sha256(owned_path(root, obs['saved_set']))
        if obs['stage'] in AUDIO: keys += ['export', 'settings_evidence']
    for key in keys: obs[key+'_sha256'] = sha256(owned_path(root, obs[key]))
    if not context: validate_observation(p, root, plan_path, obs, obs['stage'])
    write_json(output, obs)
    return obs


def validate_observation(p, root, plan_path, observation, stage):
    require(observation['status'] == 'COMPLETE' and observation['stage'] == stage and
            observation['plan_sha256'] == sha256(plan_path), 'incomplete/wrong native observation')
    require(observation['operator'] and observation['recorded_at'], 'missing observer/time')
    require(all(observation['actions'].get(a) is True for a in ACTIONS[stage]), 'native actions not observed')
    evidence_file(root, observation, 'ui_evidence')
    context = read_json(evidence_file(root, observation, 'context'))
    require(context['status'] == 'COMPLETE' and context['candidate_sha256'] == p['candidate_sha256'], 'incomplete candidate context')
    require(sha256(context['loaded_module_path']) == p['candidate_sha256'] and
            render.bundle_identity(context['loaded_module_path']) == p['candidate_bundle_files'], 'loaded candidate mismatch')
    require(context['host_version'] == '12.2.7' and sha256(context['host_path']) == context['host_sha256'], 'host mismatch')
    evidence_file(root, context, 'module_evidence')
    require(context['os_version'] and context['architecture'] == 'arm64' and context['operator'] and context['recorded_at'] and
            type(context['pid']) is int and context['pid'] > 0 and type(context['buffer_frames']) is int and
            context['buffer_frames'] > 0 and context['processing_rate'] == 48000, 'missing native context')
    if stage in AUDIO:
        require(observation['settings'] == SETTINGS and observation['export_complete'] is True, 'wrong/incomplete export settings')
        evidence_file(root, observation, 'settings_evidence')
        require(observation['export'] == 'exports/'+stage+'.wav', 'use the stage-specific export destination')
        evidence_file(root, observation, 'export')


def inspect_native(p, root, path):
    live = render.read_set(path)
    tracks = live.findall('.//LiveSet/Tracks/MidiTrack')
    require(len(tracks) == 1, 'expected one independent native instrument')
    chunks = tracks[0].findall('.//ProcessorState'); require(len(chunks) == 1, 'unexpected processor states')
    raw = bytes.fromhex(chunks[0].text or '')
    with tempfile.TemporaryDirectory(prefix='mmucs-collection-inspect-') as tmp:
        state = Path(tmp)/'state.bin'; state.write_bytes(raw)
        decoded = render.helper(p['render_helper'], 'inspect', state)
        extra = render.helper(p['helper'], 'inspect', state)
    # Reuse structural/host automation/MIDI checks with the observed state. The
    # stage verifier below compares that state against the independently retained baseline.
    seed = read_json(owned_path(root, p['seed_plan'])); adapted = copy.deepcopy(seed)
    adapted['settings'] = SETTINGS; adapted['rows'][0]['inspection'] = decoded
    render.inspect_set(adapted, root, path)
    return raw, decoded, extra


def compare_states(p, a, b):
    with tempfile.TemporaryDirectory(prefix='mmucs-collection-compare-') as tmp:
        left, right = Path(tmp)/'a.bin', Path(tmp)/'b.bin'; left.write_bytes(a); right.write_bytes(b)
        return render.helper(p['helper'], 'compare', left, right)


def compare_audio(path, baseline=None, silent=False):
    info = wave_info(path); require(info['frames'] == FRAMES, 'wrong render length')
    other = wave_info(baseline) if baseline else info
    require(other['frames'] == FRAMES, 'wrong baseline length')
    peak = error = 0.0; exact = True
    with Path(path).open('rb') as stream, Path(baseline or path).open('rb') as reference:
        stream.seek(info['offset']); reference.seek(other['offset'])
        for start in range(0, FRAMES, 4096):
            count = min(4096, FRAMES-start)*2
            a = stream.read(count*4); b = reference.read(count*4); exact &= a == b
            for x, y in zip(struct.unpack('<%df' % count, a), struct.unpack('<%df' % count, b)):
                require(math.isfinite(x) and math.isfinite(y), 'non-finite audio')
                peak = max(peak, abs(x)); error = max(error, abs(x-y))
    require(peak == 0 if silent else peak > 0, 'expected silence' if silent else 'unexpected silent render')
    require(error <= 1e-5, 'audio differs from baseline')
    return dict(frames=FRAMES, maximum_absolute_error=error, sample_bytes_identical=exact, peak=peak,
                tolerance=1e-5, alignment_search=False, gain_fit=False, expected_silence=silent)


def pcm_data(path, storage):
    """Only the two bounded qualification fixtures/typed outputs, not a decoder."""
    require(path.stat().st_size <= 1024*1024, 'unexpected collection WAV size')
    data = path.read_bytes(); require(data[:4] == b'RIFF' and data[8:12] == b'WAVE' and
        struct.unpack_from('<I', data, 4)[0]+8 == len(data), 'invalid collected WAV')
    chunks = {}; pos = 12
    while pos < len(data):
        require(pos+8 <= len(data), 'truncated chunk')
        tag, size = struct.unpack_from('<4sI', data, pos); end = pos+8+size
        require(end+(size%2) <= len(data) and tag not in chunks, 'invalid/duplicate chunk')
        chunks[tag] = data[pos+8:end]; pos = end+(size%2)
    fmt = struct.unpack_from('<HHIIHH', chunks[b'fmt '])
    require(fmt == (3 if storage else 1, 2, 48000, 384000, 8, 32), 'wrong typed PCM representation')
    require(len(chunks[b'data']) == 3000*8, 'wrong collected sample extent')
    return chunks[b'data']


def media_check(p, root, decoded, moved):
    require(decoded['reference_kind'] == 2 and decoded['reference'].startswith('Samples/MARBLS/'), 'not project-relative')
    project = project_path(p, root, moved)
    if not project.exists(): project = project_path(p, root, True)  # historical verification after move
    media = owned_path(project, decoded['reference'])
    require(sha256(media) == decoded['reference_sha256'] and media.stat().st_size == decoded['reference_bytes'], 'collected file changed')
    source = owned_path(root, p['source'])
    if not source.exists(): source = owned_path(root, p['unavailable_source'])
    require(pcm_data(media, p['storage']) == pcm_data(source, p['storage']), 'collected PCM differs')
    if p['route'] == 'source-copy': require(sha256(media) == p['source_sha256'], 'source-copy bytes differ')
    files = inventory(project/'Samples/MARBLS')
    require(len(files) == 1, 'unexpected additional collected media')
    return dict(relative_path=decoded['reference'], sha256=sha256(media), bytes=media.stat().st_size,
                pcm_exact=True, file_bytes_equal_source=sha256(media) == p['source_sha256'])


def receipt(root, stage):
    return read_json(root/'records'/(stage+'.json'))


def check_stage(p, root, stage, obs):
    moved = stage in STAGES[3:]
    relative = Path(obs['saved_set']); prefix = Path(p['relocated_project' if moved else 'original_project'])
    require(relative.is_relative_to(prefix) and relative.suffix == '.als', 'Set outside expected Project')
    path = resolved_artifact(p, root, str(relative))
    require(sha256(path) == obs['saved_set_sha256'], 'saved Set changed')
    raw, state, extra = inspect_native(p, root, path)
    require(state['storage'] == p['storage'] and state['source_sha256'] == p['source_sha256'] and
            state['frames'] == 3000 and state['rate'] == 48000 and state['channels'] == 2, 'wrong sample/provenance')
    require(extra['has_sample'] and extra['capture_present'] and state['pending'] == 0 and state['pending_reset'] == 0, 'missing capture or pending actions')
    result = dict(state=state, detail=extra, state_sha256=hashlib.sha256(raw).hexdigest())
    if stage == 'baseline':
        require(state['reference_kind'] == 1 and state['reference'] == str(owned_path(root, p['source'])), 'baseline must use owned external import')
        require(abs(state['controls']['805']-p['working_transpose']) < 1e-5 and extra['capture_transpose'] == 0 and
                not extra['controls_equal_capture'] and all(extra[k] for k in ('capture_sample_equal','capture_region_equal','capture_slices_equal')), 'baseline must retain distinct native capture/working controls')
        seed = read_json(owned_path(root, p['seed_plan']))['rows'][0]['inspection']
        require(state['audio_sha256'] == seed['audio_sha256'], 'baseline playable identity differs from verified fixture')
    else:
        previous = receipt(root, 'baseline')['observation']
        base_raw, baseline, _ = inspect_native(p, root, resolved_artifact(p, root, previous['saved_set']))
        flags = compare_states(p, base_raw, raw); result['comparison'] = flags
        keys = ['schema_equal','sample_equal','provenance_equal','capture_equal']
        keys += ['reset_controls_equal','reset_region_equal','reset_slices_equal','reset_seed_action_equal'] if stage.startswith('reset') else [
            'controls_equal','region_equal','slices_equal','initial_restart_equal','initial_beat_equal','seed_action_equal']
        require(all(flags[k] for k in keys), 'musical/captured state differs: '+','.join(k for k in keys if not flags[k]))
        require(state['audio_sha256'] == baseline['audio_sha256'], 'playable identity changed')
        result['media'] = media_check(p, root, state, moved)
        expected_root = project_path(p, root, moved)
        if stage == 'moved' and obs['sample_status'] == 'Missing Sample': expected_root = project_path(p, root)
        require(extra['root_hint'] == str(expected_root), 'wrong persisted project root')
    if stage == 'collected' and p['route'] == 'typed-wav':
        require((root/'events/hide-source.json').exists(), 'typed fallback requires recorded source removal first')
    if stage == 'moved':
        require(obs['sample_status'] in ('Missing Sample', 'Ready'), 'record actual moved sample status')
    if moved:
        require((root/'events/move-project.json').exists() and not project_path(p, root).exists() and
                not owned_path(root, p['source']).exists(), 'old project/source still available or move unrecorded')
    if stage == 'relinked':
        missing = receipt(root, 'moved')['observation']['sample_status'] == 'Missing Sample'
        require(not missing or obs['folder_relink_performed'] is True, 'folder relink not observed')
    if stage in AUDIO:
        baseline = None
        if stage not in ('baseline', 'reset') and not (stage == 'moved' and obs['sample_status'] == 'Missing Sample'):
            baseline = owned_path(root, receipt(root, 'reset' if stage == 'reset-reopened' else 'baseline')['observation']['export'])
        result['audio'] = compare_audio(owned_path(root, obs['export']), baseline,
            silent=stage == 'moved' and obs['sample_status'] == 'Missing Sample')
    return result


def inventory(folder):
    require(folder.is_dir() and not folder.is_symlink(), 'unsafe/missing owned directory')
    result = {}
    for path in sorted(folder.rglob('*')):
        require(not path.is_symlink(), 'symlink in owned directory')
        if path.is_file(): result[str(path.relative_to(folder))] = sha256(path)
        else: require(path.is_dir(), 'unsupported filesystem entry')
    return result


def rename_exclusive(source, destination):
    # Native macOS qualification only. RENAME_EXCL atomically refuses even a
    # raced empty destination directory; Path.rename would replace it.
    require(sys.platform == 'darwin', 'owned relocation requires macOS renamex_np')
    library = ctypes.CDLL(None, use_errno=True)
    function = library.renamex_np
    function.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint]
    function.restype = ctypes.c_int
    if function(os.fsencode(source), os.fsencode(destination), 0x4):
        error = ctypes.get_errno()
        raise OSError(error, os.strerror(error), str(destination))
    for parent in {source.parent, destination.parent}:
        descriptor = os.open(parent, os.O_RDONLY)
        try: os.fsync(descriptor)
        finally: os.close(descriptor)


def verify_events(p, root, plan_path):
    for action in ('hide-source', 'move-project'):
        done = root/'events'/(action+'.json')
        if not done.exists(): continue
        event = read_json(done); intent_path = root/'events'/(action+'.intent.json'); intent = read_json(intent_path)
        require(event['status'] == 'DONE' and event['intent_sha256'] == sha256(intent_path) and
                intent['plan_sha256'] == sha256(plan_path), 'changed move journal')
        validate_observation(p, root, plan_path, intent['observation'], action)
        require(not owned_path(root, intent['source']).exists() and owned_path(root, intent['destination']).exists(), 'move no longer in effect')
        if action == 'hide-source':
            require(intent['source'] == p['source'] and intent['destination'] == p['unavailable_source'] and
                    intent['inventory'] == {'file': p['source_sha256']}, 'source journal mismatch')
        else:
            require(intent['source'] == p['original_project'] and intent['destination'] == p['relocated_project'], 'project journal mismatch')


def verify_records(p, root, plan_path):
    verify_events(p, root, plan_path)
    results = []; previous_digest = None; gap = False; sets = set()
    for stage in STAGES:
        path = root/'records'/(stage+'.json')
        if not path.exists(): gap = True; continue
        require(not gap, 'out-of-order stage receipt')
        record = read_json(path)
        require(record['status'] == 'PASS' and record['plan_sha256'] == sha256(plan_path) and
                record['previous_sha256'] == previous_digest, 'broken checkpoint chain')
        obs = record['observation']; validate_observation(p, root, plan_path, obs, stage)
        set_path = resolved_artifact(p, root, obs['saved_set'])
        require(set_path not in sets, 'stages must preserve distinct native saved Sets'); sets.add(set_path)
        measured = check_stage(p, root, stage, obs)
        require(measured == record['measured'], 'checkpoint measurement changed')
        results.append(stage); previous_digest = sha256(path)
    return results


def record_stage(plan_path, stage, observation_path):
    p, root = load_plan(plan_path)
    done = verify_records(p, root, plan_path)
    require(len(done) < len(STAGES) and STAGES[len(done)] == stage, 'stage already complete or out of order')
    obs = read_json(observation_path); validate_observation(p, root, plan_path, obs, stage)
    require(all(obs['saved_set'] != receipt(root, prior)['observation']['saved_set'] for prior in done), 'do not overwrite a previous Set')
    # Gate chronology at recording time, not merely the final filesystem state.
    if stage == 'baseline': require(not (root/'events/hide-source.intent.json').exists(), 'baseline must precede source removal')
    if stage in ('collected','collected-reopened'):
        require(not (root/'events/move-project.intent.json').exists(), 'collection reopen must precede relocation')
        if p['route'] == 'source-copy': require(owned_path(root, p['source']).exists(), 'source-copy collection needs the original copy')
    result = dict(schema=1, status='PASS', stage=stage, plan_sha256=sha256(plan_path),
                  previous_sha256=sha256(root/'records'/(done[-1]+'.json')) if done else None,
                  observation=obs, recorded_at=now(), measured=check_stage(p, root, stage, obs))
    write_json(root/'records'/(stage+'.json'), result)
    return result


def move_owned(plan_path, action, observation_path=None):
    p, root = load_plan(plan_path)
    done = verify_records(p, root, plan_path)
    intent_path = root/'events'/(action+'.intent.json'); complete_path = root/'events'/(action+'.json')
    if complete_path.exists(): return read_json(complete_path)
    if action == 'hide-source':
        require(done == (['baseline'] if p['route'] == 'typed-wav' else list(STAGES[:3])), 'source removal at wrong checkpoint')
        source, destination = p['source'], p['unavailable_source']
    else:
        require(action == 'move-project' and done == list(STAGES[:3]) and
                (root/'events/hide-source.json').exists(), 'close/reopen and source removal required before project move')
        source, destination = p['original_project'], p['relocated_project']
    src, dst = owned_path(root, source), owned_path(root, destination)
    if not intent_path.exists():
        require(observation_path is not None, 'native action observation required')
        obs = read_json(observation_path); validate_observation(p, root, plan_path, obs, action)
        require(src.exists() and not dst.exists(), 'move destination must be new')
        snapshot = {'file': sha256(src)} if action == 'hide-source' else inventory(src)
        write_json(intent_path, dict(plan_sha256=sha256(plan_path), source=source, destination=destination,
            inventory=snapshot, observation=obs, recorded_at=now()))
    intent = read_json(intent_path)
    require(intent['plan_sha256'] == sha256(plan_path) and intent['source'] == source and intent['destination'] == destination, 'move journal mismatch')
    validate_observation(p, root, plan_path, intent['observation'], action)
    require(src.exists() != dst.exists(), 'ambiguous interrupted move; preserve both paths for inspection')
    existing = src if src.exists() else dst
    snapshot = {'file': sha256(existing)} if action == 'hide-source' else inventory(existing)
    require(snapshot == intent['inventory'], 'move inventory changed')
    if src.exists(): rename_exclusive(src, dst)
    require(not src.exists(), 'old location still exists')
    after = {'file': sha256(dst)} if action == 'hide-source' else inventory(dst)
    require(after == snapshot, 'moved bytes changed')
    result = dict(status='DONE', action=action, intent_sha256=sha256(intent_path), recorded_at=now())
    write_json(complete_path, result)
    return result


def status(plan_path):
    p, root = load_plan(plan_path); done = verify_records(p, root, plan_path)
    result = dict(trial=p['trial'], route=p['route'], status='PENDING', completed=done,
                  next_stage=STAGES[len(done)] if len(done) < len(STAGES) else None,
                  listening='PENDING', native_collect_all_and_save='NOT_QUALIFIED', full_T076='PENDING')
    for action in ('hide-source','move-project'):
        if (root/'events'/(action+'.intent.json')).exists() and not (root/'events'/(action+'.json')).exists():
            result['next_action'] = 'Resume '+action+'; interrupted move journal retained'; return result
    if len(done) == len(STAGES):
        listening = receipt(root, STAGES[-1])['observation'].get('listening', {})
        if (root/'records/listening.json').exists():
            listening = read_json(root/'records/listening.json')
            require(listening['plan_sha256'] == sha256(plan_path), 'listening plan mismatch')
            evidence_file(root, listening, 'evidence')
        result['status'] = 'MEASURED_PASS_LISTENING_PENDING'
        if listening.get('status') == 'PASS' and listening.get('listener') and listening.get('notes'):
            result.update(status='TRIAL_PASS', listening='PASS')
        elif listening.get('status') == 'FAIL': result.update(status='FAIL', listening='FAIL')
    elif (done == ['baseline'] and p['route'] == 'typed-wav') or done == list(STAGES[:3]):
        result['next_action'] = ('hide-source' if not (root/'events/hide-source.json').exists() else
                                 'move-project' if len(done) == 3 and not (root/'events/move-project.json').exists() else result['next_stage'])
    return result


def record_listening(plan_path, observation_path):
    p, root = load_plan(plan_path)
    require(verify_records(p, root, plan_path) == list(STAGES), 'complete measured stages before listening acceptance')
    obs = read_json(observation_path)
    require(obs['plan_sha256'] == sha256(plan_path) and obs['status'] in ('PASS', 'FAIL') and
            obs['listener'] and obs['notes'] and obs['recorded_at'], 'incomplete listening observation')
    evidence_file(root, obs, 'evidence')
    write_json(root/'records/listening.json', obs)
    return status(plan_path)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    p = commands.add_parser('prepare', help='Prepare independent Trials 03–10; no native passes')
    p.add_argument('--output', type=Path, required=True); p.add_argument('--candidate', type=Path, required=True)
    p.add_argument('--helper', type=Path, default=ROOT/'build/dev/tests/render_batch_state')
    p.add_argument('--collection-helper', type=Path, default=ROOT/'build/dev/tests/collection_batch_state')
    p.add_argument('--manifest', type=Path, default=ROOT/'tests/fixtures/manifest.json')
    p.add_argument('--import-run', type=Path, default=render.IMPORT_RUN)
    p = commands.add_parser('observe', help='Write a pending observation template; fill from actual native work')
    p.add_argument('plan', type=Path); p.add_argument('stage', choices=list(ACTIONS)); p.add_argument('--output', type=Path, required=True)
    p = commands.add_parser('seal', help='Hash an already completed native observation; no inferred actions')
    p.add_argument('plan', type=Path); p.add_argument('--input', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True); p.add_argument('--context', action='store_true')
    p = commands.add_parser('record', help='Verify and append a native checkpoint')
    p.add_argument('plan', type=Path); p.add_argument('stage', choices=STAGES); p.add_argument('--observation', type=Path, required=True)
    for action in ('hide-source','move-project'):
        p = commands.add_parser(action); p.add_argument('plan', type=Path); p.add_argument('--observation', type=Path)
    p = commands.add_parser('status', help='Reverify recorded checkpoints and show next action'); p.add_argument('plan', type=Path)
    p = commands.add_parser('listen', help='Append listener-reported results without rewriting checkpoints')
    p.add_argument('plan', type=Path); p.add_argument('--observation', type=Path, required=True)
    p = commands.add_parser('summary', help='Report all eight trials without promoting T076'); p.add_argument('index', type=Path)
    args = parser.parse_args(argv)
    try:
        if args.command == 'prepare': result = prepare(args)
        elif args.command == 'observe':
            result = observation_template(args.plan, args.stage); write_json(args.output, result)
        elif args.command == 'record': result = record_stage(args.plan, args.stage, args.observation)
        elif args.command == 'seal': result = seal_observation(args.plan, args.input, args.output, args.context)
        elif args.command == 'listen': result = record_listening(args.plan, args.observation)
        elif args.command in ('hide-source','move-project'): result = move_owned(args.plan, args.command, args.observation)
        elif args.command == 'status': result = status(args.plan)
        else:
            index = read_json(args.index); require(index.get('kind') == 'mmucs-collection-trials' and
                [t['trial'] for t in index['trials']] == list(range(3,11)), 'invalid trial index')
            rows = [status(owned_path(args.index.resolve().parent, t['plan'])) for t in index['trials']]
            result = dict(status='FAIL' if any(t['status'] == 'FAIL' for t in rows) else
                          'TRIALS_PASS' if all(t['status'] == 'TRIAL_PASS' for t in rows) else 'PENDING', trials=rows,
                          full_T076='PENDING: Trials 01–02 and isolated failure/conflict gates remain separate')
        print(json.dumps(result, indent=2, allow_nan=False)); return int(result.get('status') == 'FAIL')
    except (ValueError, KeyError, OSError, TypeError, struct.error, subprocess.SubprocessError) as error:
        failure = dict(status='FAIL', error=str(error), recorded_at=now())
        # Failed attempts are preserved separately, never installed as successful receipts.
        if args.command == 'record' and args.plan.exists():
            attempts = args.plan.resolve().parent/'attempts'
            if not attempts.is_symlink():
                attempts.mkdir(exist_ok=True)
                failure['observation_path'] = str(args.observation.resolve())
                if args.observation.is_file(): failure['observation_text'] = args.observation.read_text()
                write_json(attempts/(datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%dT%H%M%S%f')+'.json'), failure)
        print(json.dumps(failure, indent=2)); return 1


if __name__ == '__main__':
    raise SystemExit(main())

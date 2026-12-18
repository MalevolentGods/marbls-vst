#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""External Live Set preparation and fail-closed render verification.

Live UI execution is performed by Codex or an operator, never by the plugin.
"""
import argparse
import os
import copy
import fnmatch
import gzip
import hashlib
import importlib.util
import json
import math
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

from render_batch_oracle import compare, require, RATE

ROOT = Path(__file__).resolve().parents[1]
EVIDENCE = Path(os.environ.get('MARBLS_EVIDENCE', ROOT / 'tests/qualification/evidence')) / 'native/us1-import'
TEMPLATE = EVIDENCE/'instrument-20261205/native-render.als'
TEMPLATE_HASH = '92d6c8349649825c1bc0835b13a6d8a63ddba2dcc3ecfc21b0728da66420a5c6'
IMPORT_RUN = EVIDENCE/'batch-20261204/run'
PILOT = ['WAV-pcm-48000-2ch-16bit', 'WAV-pcm-48000-1ch-16bit',
         'WAV-pcm-44100-2ch-24bit', 'WAV-pcm-96000-2ch-24bit',
         'FLAC-flac-48000-6ch-24bit', 'M4A-alac-48000-2ch-24bit',
         'OGG-libvorbis-48000-2ch-32bit', 'MP3-libmp3lame-48000-2ch-16bit-cbr']
BOUNDARIES = {'boundary-2147483648-audio', 'boundary-2147483648-video',
              'pcm-duration-48000-14400000', 'pcm-duration-192000-57600000'}
SETTINGS = {'track': 'Selected Tracks Only', 'format': 'WAV float32', 'rate': RATE,
            'start_beats': 0, 'include_return_and_main_effects': False, 'normalize': False,
            'render_as_loop': False, 'mono': False, 'dither': 'No Dither', 'encode_mp3': False,
            'create_analysis_file': False}
spec = importlib.util.spec_from_file_location('import_batch', ROOT/'scripts/native-import-batch.py')
imports = importlib.util.module_from_spec(spec)
spec.loader.exec_module(imports)
sha256, owned_path = imports.sha256, imports.owned_path


def write_json(path, data):
    with Path(path).open('x') as stream:
        json.dump(data, stream, indent=2, allow_nan=False); stream.write('\n')


def read_json(path):
    return json.loads(Path(path).read_text())


def helper(tool, *args):
    result = subprocess.run([str(tool), *map(str, args)], capture_output=True, text=True, timeout=30)
    require(result.returncode==0, 'state helper failed: '+result.stderr.strip())
    return json.loads(result.stdout)


def bundle_identity(executable):
    bundle = Path(executable).parent.parent.parent
    require(bundle.suffix=='.vst3', 'candidate must be a VST3 bundle executable')
    files = {str(p.relative_to(bundle)):sha256(p) for p in sorted(bundle.rglob('*')) if p.is_file()}
    require(files and not any(p.is_symlink() for p in bundle.rglob('*')), 'unsupported bundle inventory')
    return files


def value(element, path):
    found = element.find(path)
    require(found is not None and 'Value' in found.attrib, 'missing Set field: '+path)
    return found.get('Value')


def put(element, path, v):
    value(element, path)
    element.find(path).set('Value', str(v).lower() if isinstance(v, bool) else str(v))


def read_set(path):
    with gzip.open(path, 'rb') as stream:
        data = stream.read(32*1024*1024+1)
    require(len(data)<=32*1024*1024 and b'<!DOCTYPE' not in data, 'oversized/unsupported Set')
    try:
        root = ET.fromstring(data)
    except ET.ParseError as error:
        raise ValueError('malformed Live Set XML') from error
    require(root.get('Creator')=='Ableton Live 12.2.7' and root.get('MinorVersion')=='12.0_12203',
            'unqualified Live Set version')
    return root


def global_id(e):
    return 'Id' in e.attrib and (e.tag.endswith('Target') or e.tag=='Pointee' or e.tag.startswith('ControllerTargets.'))


def generate_set(rows, states, output, beats):
    require(sha256(TEMPLATE)==TEMPLATE_HASH, 'template changed')
    root = read_set(TEMPLATE); live = root.find('LiveSet'); tracks = live.find('Tracks')
    original = copy.deepcopy(tracks.find("MidiTrack[@Id='19']"))
    require(original is not None, 'template instrument absent')
    tracks.clear()
    for path in ['SendsPre', 'SignalModulations', 'Locators', 'LinkedTrackGroups']:
        element = live.find(path)
        if element is not None:
            element.clear()
    for tag in ['MainTrack', 'PreHearTrack']:
        e = live.find(tag)
        for path in ['DeviceChain/DeviceChain/Devices', 'DeviceChain/Mixer/Sends', 'AutomationEnvelopes/Envelopes']:
            node = e.find(path)
            if node is not None:
                node.clear()
    put(live, 'MainTrack/DeviceChain/Mixer/Tempo/Manual', 120)
    put(live, 'MainTrack/DeviceChain/Mixer/Volume/Manual', 1)
    put(live, 'MainTrack/DeviceChain/Mixer/Pan/Manual', 0)
    next_id = max(int(e.get('Id')) for e in root.iter() if global_id(e))+1
    for index, (row, state) in enumerate(zip(rows, states)):
        track = copy.deepcopy(original); track.set('Id', str(index+1))
        for path in ['Name/EffectiveName', 'Name/UserName']:
            put(track, path, row['track'])
        put(track, 'TrackDelay/Value', 0)
        put(track, 'DeviceChain/Mixer/SoloSink', False)
        put(track, 'DeviceChain/Mixer/Volume/Manual', 1)
        put(track, 'DeviceChain/Mixer/Pan/Manual', 0)
        put(track, 'DeviceChain/Mixer/Speaker/Manual', True)
        put(track, 'DeviceChain/MainSequencer/MonitoringEnum', 2)
        put(track, 'DeviceChain/MainSequencer/Recorder/IsArmed', False)
        put(track, 'DeviceChain/MidiInputRouting/Target', 'MidiIn/None')
        put(track, 'DeviceChain/MidiInputRouting/UpperDisplayString', 'No Input')
        track.find('DeviceChain/Mixer/Sends').clear()
        track.find('AutomationEnvelopes/Envelopes').clear()
        clips = track.findall('.//MidiClip')
        require(len(clips)==1, 'unexpected template MIDI clips')
        clip = clips[0]
        for path, v in [('CurrentStart',0),('CurrentEnd',beats),('Loop/LoopStart',0),
                        ('Loop/LoopEnd',beats),('Loop/OutMarker',beats),('Loop/LoopOn',False)]:
            put(clip,path,v)
        clip.find('Envelopes/Envelopes').clear()
        put(clip,'Name',row['track'])
        preset = track.find('.//Vst3Preset')
        preset.find('ProcessorState').text = (output/row['state']).read_bytes().hex().upper()
        preset.find('ControllerState').text = None
        for parameter in track.findall('.//PluginFloatParameter'):
            pid = value(parameter,'ParameterId')
            if pid in state['controls']:
                put(parameter,'ParameterValue/Manual',state['controls'][pid])
        mapping = {}
        for element in track.iter():
            if global_id(element):
                old = element.get('Id')
                require(old not in mapping, 'duplicate template pointee')
                mapping[old] = str(next_id); next_id += 1
                element.set('Id',mapping[old])
        for element in track.iter():
            if element.tag=='PointeeId':
                require(element.get('Value') in mapping, 'external track reference')
                element.set('Value',mapping[element.get('Value')])
        tracks.append(track)
    put(live,'NextPointeeId',next_id)
    put(live,'HighlightedTrackIndex',0)
    put(live,'Transport/LoopOn',False)
    put(live,'Transport/CurrentTime',0)
    put(live,'Transport/LoopStart',0)
    put(live,'Transport/LoopLength',beats)
    put(live,'SelectedDocumentViewInMainWindow',0)
    data = ET.tostring(root, encoding='utf-8', xml_declaration=True)
    with (output/'prepared.als').open('xb') as stream:
        stream.write(gzip.compress(data, mtime=0))


def inspect_set(plan, root, path):
    set_path = path
    live = read_set(path).find('LiveSet')
    ids = [e.get('Id') for e in live.iter() if global_id(e)]
    require(len(ids)==len(set(ids)), 'duplicate global Set IDs')
    require(int(value(live,'NextPointeeId'))>max(map(int,ids)), 'invalid next pointee')
    require(all(e.get('Value') in ids for e in live.iter() if e.tag=='PointeeId'), 'dangling Set reference')
    require(value(live,'Transport/LoopOn')=='false', 'Arrangement Loop enabled')
    require(float(value(live,'MainTrack/DeviceChain/Mixer/Tempo/Manual'))==120, 'wrong tempo')
    require(value(live,'LatencyCompensation')=='2', 'latency compensation changed')
    require(not live.findall('.//MainTrack/DeviceChain/DeviceChain/Devices/*'), 'Main effects present')
    tracks = list(live.find('Tracks'))
    require(len(tracks)==len(plan['rows']) and all(t.tag=='MidiTrack' for t in tracks), 'unexpected tracks')
    require(len({t.get('Id') for t in tracks})==len(tracks), 'duplicate track ID')
    checks = []
    for track, row in zip(tracks,plan['rows']):
        require(value(track,'Name/EffectiveName')==row['track'], 'wrong track order/name')
        for path, expected in [('TrackDelay/Value',0),('DeviceChain/Mixer/Volume/Manual',1),
                               ('DeviceChain/Mixer/Pan/Manual',0),('DeviceChain/MainSequencer/MonitoringEnum',2)]:
            require(float(value(track,path))==expected, 'changed '+path)
        for path in ['DeviceChain/Mixer/SoloSink','DeviceChain/MainSequencer/Recorder/IsArmed']:
            require(value(track,path)=='false','armed/solo track')
        require(value(track,'DeviceChain/Mixer/Speaker/Manual')=='true','muted track')
        require(value(track,'DeviceChain/MidiInputRouting/Target')=='MidiIn/None','external MIDI enabled')
        require(value(track,'DeviceChain/AudioOutputRouting/Target')=='AudioOut/Main','changed audio routing')
        require(not track.findall('DeviceChain/Mixer/Sends/*') and not track.findall('.//AutomationEnvelope'), 'sends/automation present')
        devices = track.findall('DeviceChain/DeviceChain/Devices/*')
        require(len(devices)==1 and len(track.findall('.//Vst3Preset'))==1, 'unexpected devices')
        require([value(track,'.//Vst3Preset/Uid/Fields.'+str(i)) for i in range(4)]==
                ['-557416571','-970044886','-1366683473','1056341377'], 'wrong VST3 class')
        require(value(track,'.//Vst3Preset/IsOn')=='true', 'plugin switched off')
        clips = track.findall('.//MidiClip'); require(len(clips)==1,'unexpected clip count')
        clip = clips[0]
        require(value(clip,'Loop/LoopOn')=='false' and float(value(clip,'CurrentStart'))==0 and
                float(value(clip,'CurrentEnd'))==plan['settings']['length_beats'], 'wrong clip range/loop')
        notes = clip.findall('.//MidiNoteEvent')
        require(float(clip.get('Time'))==0 and float(value(clip,'Loop/StartRelative'))==0 and
                value(clip,'Disabled')=='false', 'shifted/disabled MIDI clip')
        require(len(notes)==1 and float(notes[0].get('Time'))==2 and float(notes[0].get('Duration'))==.25 and
                float(notes[0].get('Velocity'))==127 and value(clip,'.//MidiKey')=='38', 'wrong MIDI event')
        raw = bytes.fromhex(track.find('.//ProcessorState').text or '')
        with tempfile.TemporaryDirectory(prefix='mmucs-render-inspect-') as folder:
            state_path = Path(folder)/'state.bin'; state_path.write_bytes(raw)
            state = helper(plan['helper'], 'inspect', state_path)
        require(state==row['inspection'], 'restored playback state differs: '+row['id'])
        for parameter in track.findall('.//PluginFloatParameter'):
            pid = value(parameter,'ParameterId')
            if pid in state['controls']:
                require(abs(float(value(parameter,'ParameterValue/Manual'))-state['controls'][pid])<1e-6,
                        'host parameter differs from state')
        checks.append({'id':row['id'], 'state_sha256':hashlib.sha256(raw).hexdigest()})
    return {'status':'PASS','set_sha256':sha256(set_path),'rows':checks}


def prepare(args):
    require(args.batch_size in (1,8,16,32), 'batch size must be 1, 8, 16 or 32')
    manifest = read_json(args.manifest)
    source_plan = read_json(args.import_run/'plan.json')
    verification = read_json(args.import_run/'results/verification.json')
    require(sha256(args.manifest)==source_plan['fixture_manifest_sha256'], 'fixture manifest changed')
    require(verification['status']=='PASS' and verification['plan_sha256']==sha256(args.import_run/'plan.json'),
            'import evidence incomplete/mismatched')
    fixtures = {f['id']:f for f in manifest['fixtures']}
    passed = {r['id']:r for r in verification['rows'] if r['status']=='PASS' and r['outcome']=='ACCEPTED'}
    source_rows = {r['id']:r for r in source_plan['rows']}
    patterns = PILOT if args.pilot else args.select
    require(patterns or args.remaining, 'select fixtures, --pilot, or --remaining')
    require(sum((bool(args.pilot),bool(args.remaining),bool(args.select)))==1, 'choose one selection mode')
    for pattern in patterns:
        require(any(x in passed and fnmatch.fnmatchcase(x,pattern) for x in source_rows),
                'selection has no accepted fixture: '+pattern)
    selected = [x for x in source_rows if x in passed and
                ((args.remaining and x not in PILOT) or any(fnmatch.fnmatchcase(x,p) for p in patterns))]
    if args.pilot:
        require(set(PILOT)<=set(selected), 'pilot fixture unavailable'); selected=PILOT
    require(selected, 'no accepted fixtures selected')
    boundary = getattr(args, 'boundary', False)
    if boundary:
        require(args.batch_size==1 and len(selected)==1 and selected[0] in BOUNDARIES and
                args.select==selected and not args.pilot and not args.remaining,
                'boundary mode requires one named boundary fixture and --batch-size 1')
    else:
        require(not BOUNDARIES.intersection(selected), 'boundary fixtures require --boundary')
    candidate, tool = args.candidate.resolve(strict=True), args.helper.resolve(strict=True)
    bundle_files = bundle_identity(candidate)
    require(not args.output.exists(), 'output must be new')
    # Explicit, individually selected boundary runs never widen ordinary batches.
    total = 0
    for fid in selected:
        source = source_rows[fid]
        preset = owned_path(args.import_run,'results/'+fid+'.mmucs')
        require(preset.stat().st_size<=(512 if boundary else 100)*1024*1024,
                'payload exceeds preparation limit')
        require(sha256(preset)==passed[fid]['preset_sha256'], 'payload hash changed')
        require(sha256(owned_path(args.import_run,source['source']))==fixtures[fid]['sha256'], 'source hash changed')
        oracle = owned_path(args.import_run,source['oracle'])
        require(sha256(oracle)==fixtures[fid]['oracle_sha256'], 'oracle hash changed')
        imports.compare_payload(preset,oracle,fixtures[fid],passed[fid]['inspection'])
        total += preset.stat().st_size
    require(shutil.disk_usage(args.output.parent).free>total+256*1024*1024, 'insufficient preparation space')
    args.output.mkdir()
    index = {'schema':1,'kind':'mmucs-render-batches','batches':[], 'batch_size':args.batch_size,
             'native_status':'PENDING','boundary_runs':'SEPARATE',
             'qualification_scope':'SINGLE_BOUNDARY' if boundary else 'ORDINARY'}
    template_state = bytes.fromhex(read_set(TEMPLATE).find(".//MidiTrack[@Id='19']//ProcessorState").text)
    for start in range(0,len(selected),args.batch_size):
        output = args.output/('batch-%03d'%(start//args.batch_size+1)); output.mkdir()
        (output/'media').mkdir(); (output/'states').mkdir(); (output/'exports').mkdir()
        (output/'template-state.bin').write_bytes(template_state)
        rows, states = [], []
        for number, fid in enumerate(selected[start:start+args.batch_size],1):
            preset = args.import_run/'results'/(fid+'.mmucs')
            media = output/'media'/(fid+'.mmucs'); shutil.copyfile(preset,media)
            require(sha256(media)==passed[fid]['preset_sha256'], 'payload changed during copy')
            raw, _, _ = imports.preset_sections(media)
            manifest_path = output/'states'/(fid+'.import.bin'); manifest_path.write_bytes(raw)
            state_path = output/'states'/(fid+'.bin')
            state = helper(tool,'prepare',output/'template-state.bin',manifest_path,media.resolve(),sha256(media),state_path)
            row = {'id':fid,'track':'R%02d'%number,'payload':str(media.relative_to(output)),
                   'state':str(state_path.relative_to(output)), 'state_sha256':sha256(state_path),
                   'payload_sha256':sha256(media),'source_sha256':fixtures[fid]['sha256'],
                   'oracle_sha256':fixtures[fid]['oracle_sha256'],'inspection':state,
                   'decoder_status':'PASS','decoder_candidate_sha256':verification['candidate_sha256']}
            rows.append(row); states.append(state)
        longest = max(math.ceil(s['frames']/(s['rate']/RATE)) for s in states)
        beats = math.ceil((RATE+longest+RATE)/(RATE/2))
        plan = {'schema':1,'kind':'mmucs-render-batch','candidate':str(candidate),'candidate_sha256':sha256(candidate),
                'candidate_bundle_files':bundle_files,
                'helper':str(tool),'helper_sha256':sha256(tool),'template_sha256':TEMPLATE_HASH,
                'import_verification':str((args.import_run/'results/verification.json').resolve()),
                'import_verification_sha256':sha256(args.import_run/'results/verification.json'),
                'tool_sha256':sha256(__file__), 'oracle_tool_sha256':sha256(ROOT/'scripts/render_batch_oracle.py'),
                'decoder_tool_sha256':sha256(ROOT/'scripts/native-import-batch.py'),
                'settings':dict(SETTINGS,length_beats=beats),'render_frames':beats*(RATE//2),
                'rows':rows,'native_status':'PENDING',
                'qualification_scope':index['qualification_scope']}
        generate_set(rows,states,output,beats)
        plan['prepared_set_sha256']=sha256(output/'prepared.als')
        check=inspect_set(plan,output,output/'prepared.als')
        write_json(output/'prepared-inspection.json',check)
        write_json(output/'plan.json',plan)
        write_json(output/'observation.pending.json', {'schema':1,'status':'PENDING','plan_sha256':sha256(output/'plan.json'),
            'host_path':'','host_sha256':'','host_version':'12.2.7','candidate_sha256':plan['candidate_sha256'],
            'loaded_module_path':'','loaded_module_evidence':'','loaded_module_evidence_sha256':'',
            'saved_set':'native.als','saved_set_sha256':'',
            'processing_rate':RATE,'settings':plan['settings'],'settings_evidence':'','export_complete':False,
            'settings_evidence_sha256':'','os_version':'','architecture':'arm64','buffer_frames':128,
            'pid':None,'loading_seconds':None,'memory_before_bytes':None,'memory_after_bytes':None,
            'operator':'','recorded_at':'','exports':{r['track']:'' for r in rows}})
        index['batches'].append({'plan':str((output/'plan.json').relative_to(args.output)), 'rows':len(rows)})
    write_json(args.output/'index.json',index)
    return index


def load_plan(path):
    plan=read_json(path); root=path.resolve().parent
    require(plan.get('schema')==1 and plan.get('kind')=='mmucs-render-batch','unsupported plan')
    require(sha256(plan['candidate'])==plan['candidate_sha256'],'candidate changed')
    require(bundle_identity(plan['candidate'])==plan['candidate_bundle_files'],'candidate bundle changed')
    require(sha256(plan['helper'])==plan['helper_sha256'],'state helper changed')
    require(sha256(root/'prepared.als')==plan['prepared_set_sha256'],'prepared Set changed')
    require(sha256(plan['import_verification'])==plan['import_verification_sha256'],'decoder evidence changed')
    for row in plan['rows']:
        require(sha256(owned_path(root,row['payload']))==row['payload_sha256'],'payload changed')
        require(sha256(owned_path(root,row['state']))==row['state_sha256'],'prepared state changed')
    return plan,root


def native_observation(plan_path, plan, root, path):
    root=root.resolve()
    observation=read_json(path)
    require(observation['status']=='COMPLETE' and observation['plan_sha256']==sha256(plan_path), 'incomplete native observation')
    require(observation['candidate_sha256']==plan['candidate_sha256'] and
            sha256(observation['loaded_module_path'])==plan['candidate_sha256'], 'loaded candidate mismatch')
    require(bundle_identity(observation['loaded_module_path'])==plan['candidate_bundle_files'], 'loaded bundle mismatch')
    require(observation['host_version']=='12.2.7' and sha256(observation['host_path'])==observation['host_sha256'], 'host mismatch')
    require(observation['settings']==plan['settings'] and observation['processing_rate']==RATE and
            observation['export_complete'] is True, 'export settings/completion mismatch')
    for key in ['loaded_module_evidence','settings_evidence']:
        evidence=owned_path(root,observation[key])
        require(evidence.is_file() and evidence.stat().st_size>0,'missing native evidence')
        require(sha256(evidence)==observation[key+'_sha256'],'native evidence changed')
    require(observation['operator'] and observation['recorded_at'] and observation['os_version'] and
            observation['architecture']=='arm64' and isinstance(observation['pid'],int) and observation['pid']>0 and
            isinstance(observation['buffer_frames'],int) and observation['buffer_frames']>0,'missing native context')
    saved=owned_path(root,observation['saved_set'])
    require(sha256(saved)==observation['saved_set_sha256'],'saved Set changed')
    inspection=inspect_set(plan,root,saved)
    require(set(observation['exports'])=={r['track'] for r in plan['rows']}, 'export mapping mismatch')
    paths=[owned_path(root,p) for p in observation['exports'].values()]
    require(len(set(paths))==len(paths),'duplicate export mapping')
    require(set(paths)=={p for p in (root/'exports').iterdir() if p.suffix.lower()=='.wav'}, 'missing or unexpected WAV files')
    for row,path in zip(plan['rows'],[owned_path(root,observation['exports'][r['track']]) for r in plan['rows']]):
        require(re.search(r'(?<![A-Za-z0-9])'+row['track']+r'(?![A-Za-z0-9])',path.stem), 'export name lacks track identity')
    return observation,inspection


def verify(args):
    report={'schema':1,'status':'FAIL','plan':str(args.plan.resolve()),
            'scope':'Native offline playback of previously verified PCM',
            'verifier_sha256':sha256(__file__),'oracle_tool_sha256':sha256(ROOT/'scripts/render_batch_oracle.py'),'rows':[]}
    try:
        plan,root=load_plan(args.plan)
        report.update(plan_sha256=sha256(args.plan),candidate_sha256=plan['candidate_sha256'])
        obs,inspection=native_observation(args.plan,plan,root,args.observation)
        report.update(observation=str(args.observation.resolve()),observation_sha256=sha256(args.observation),set_inspection=inspection)
        for row in plan['rows']:
            path=owned_path(root,obs['exports'][row['track']])
            result=compare(path,owned_path(root,row['payload']),row['inspection'],plan['render_frames'])
            result.update(id=row['id'],wave=str(path),wave_sha256=sha256(path),payload_sha256=row['payload_sha256'])
            report['rows'].append(result)
            require(result['status']=='PASS','unexpected audio: '+row['id'])
        report['status']='PASS'
    except (ValueError,KeyError,OSError,subprocess.SubprocessError) as error:
        report['error']=str(error)
    write_json(args.result,report)
    return report


def reconcile(args):
    matrix=read_json(args.matrix); by_id={r['id']:r for r in matrix['rows']}
    reports=[read_json(p) for p in args.reports]
    for report_path,report in zip(args.reports,reports):
        require(report['status']=='PASS','failed/incomplete batch cannot promote rows')
        require(matrix['candidate_executable_sha256']==report['candidate_sha256'],'matrix candidate differs')
        require(sha256(report['plan'])==report['plan_sha256'] and
                sha256(report['observation'])==report['observation_sha256'],'report inputs changed')
        plan,root=load_plan(Path(report['plan']))
        require(plan['candidate_sha256']==report['candidate_sha256'],'report candidate differs from plan')
        observation,_=native_observation(Path(report['plan']),plan,root,Path(report['observation']))
        require([r['id'] for r in report['rows']]==[r['id'] for r in plan['rows']],'partial result')
        for result,prepared in zip(report['rows'],plan['rows']):
            require(Path(result['wave'])==owned_path(root,observation['exports'][prepared['track']]),
                    'report export differs from native observation')
            require(result['status']=='PASS' and sha256(result['wave'])==result['wave_sha256'],'export changed')
            require(compare(Path(result['wave']),owned_path(root,prepared['payload']),prepared['inspection'],
                            plan['render_frames'])['status']=='PASS','independent recheck failed')
            row=by_id[result['id']]
            require(row['candidate_import']=='PASS' and row['decoded_content']=='PASS','decoder not qualified')
            row['instrument_output']='PASS'
            row.setdefault('instrument_evidence',[]).append({'report':str(report_path.resolve()),'report_sha256':sha256(report_path),
                                                           'wave_sha256':result['wave_sha256']})
    matrix['scope']='Derived matrix: preserved import/format evidence plus verified offline instrument exports. Other gates remain pending.'
    matrix['t037_status']='PENDING'
    write_json(args.output,matrix)
    return {'status':'PASS','output':str(args.output),'instrument_passes':sum(r['instrument_output']=='PASS' for r in matrix['rows'])}


def main():
    if len(sys.argv)>1 and sys.argv[1]=='collection':
        import native_collection_batch
        return native_collection_batch.main(sys.argv[2:])
    parser=argparse.ArgumentParser(description=__doc__); commands=parser.add_subparsers(dest='command',required=True)
    p=commands.add_parser('prepare'); p.add_argument('--output',type=Path,required=True)
    p.add_argument('--candidate',type=Path,required=True); p.add_argument('--helper',type=Path,default=ROOT/'build/dev/tests/render_batch_state')
    p.add_argument('--manifest',type=Path,default=ROOT/'tests/fixtures/manifest.json')
    p.add_argument('--import-run',type=Path,default=IMPORT_RUN); p.add_argument('--select',action='append',default=[])
    p.add_argument('--pilot',action='store_true'); p.add_argument('--remaining',action='store_true'); p.add_argument('--batch-size',type=int,default=8)
    p.add_argument('--boundary',action='store_true',help='Explicit single-fixture boundary run; requires --batch-size 1 and exact --select')
    p=commands.add_parser('inspect'); p.add_argument('plan',type=Path); p.add_argument('set',type=Path)
    p=commands.add_parser('verify'); p.add_argument('plan',type=Path); p.add_argument('--observation',type=Path,required=True); p.add_argument('--result',type=Path,required=True)
    p=commands.add_parser('reconcile'); p.add_argument('--matrix',type=Path,required=True); p.add_argument('--reports',type=Path,nargs='+',required=True); p.add_argument('--output',type=Path,required=True)
    args=parser.parse_args()
    try:
        if args.command=='prepare': result=prepare(args)
        elif args.command=='inspect':
            plan,root=load_plan(args.plan); result=inspect_set(plan,root,args.set)
        elif args.command=='verify': result=verify(args)
        else: result=reconcile(args)
        print(json.dumps(result,indent=2)); return 1 if result.get('status')=='FAIL' else 0
    except (ValueError,KeyError,OSError,subprocess.SubprocessError) as error:
        print('FAIL: '+str(error),file=sys.stderr); return 1


if __name__=='__main__':
    raise SystemExit(main())

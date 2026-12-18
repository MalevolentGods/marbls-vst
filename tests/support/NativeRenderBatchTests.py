#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""External harness regression tests; native execution remains separate."""
import argparse
import copy
import gzip
import importlib.util
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'scripts'))
spec=importlib.util.spec_from_file_location('batch',ROOT/'scripts/native-render-batch.py')
batch=importlib.util.module_from_spec(spec); spec.loader.exec_module(batch)
import render_batch_oracle as oracle
from BatchFixtures import DATA, configure, import_run
HELPER=Path(sys.argv.pop(1)).resolve() if len(sys.argv)>1 else ROOT/'build/dev/tests/render_batch_state'


def wave(path, samples):
    data=struct.pack('<'+str(len(samples))+'f',*samples)
    fmt=struct.pack('<HHIIHH',3,2,48000,384000,8,32)
    path.write_bytes(b'RIFF'+struct.pack('<I',36+len(data))+b'WAVEfmt '+struct.pack('<I',16)+fmt+b'data'+struct.pack('<I',len(data))+data)


class HarnessTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp=tempfile.TemporaryDirectory(prefix='mmucs-render-tests-')
        cls.folder=Path(cls.tmp.name)
        configure(batch, cls.folder)
        cls.args=argparse.Namespace(output=cls.folder/'pilot',batch_size=8,pilot=True,remaining=False,select=[],
            candidate=HELPER.parents[1]/'MARBLS.vst3/Contents/MacOS/MARBLS',helper=HELPER,
            manifest=ROOT/'tests/fixtures/manifest.json',import_run=import_run(batch, cls.folder/"inputs", batch.PILOT))
        batch.prepare(cls.args)
        cls.root=cls.args.output/'batch-001'; cls.plan=batch.read_json(cls.root/'plan.json')
        cls.boundary_inputs=[]
        cls.boundary_run=import_run(batch, cls.folder/'boundary-import',
                                    ['boundary-2147483648-audio'], cls.boundary_inputs)
        batch.write_json(cls.folder/'input.json', {'rows': []})

    def test_boundary_inputs_leave_shared_files_unchanged(self):
        for source,ctime,owned in self.boundary_inputs:
            with self.subTest(source=source.name):
                self.assertEqual(source.stat().st_ctime_ns,ctime)
                self.assertFalse(source.samefile(owned))
                self.assertEqual(owned.stat().st_size,source.stat().st_size)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_eight_unique_tracks_and_roundtrip(self):
        result=batch.inspect_set(self.plan,self.root,self.root/'prepared.als')
        self.assertEqual(len(result['rows']),8)
        for row in self.plan['rows']:
            s=row['inspection']
            self.assertEqual(s['slices'],[0,s['frames']]); self.assertFalse(s['capture'])
            self.assertEqual(s['pending'],0)
            self.assertEqual(s['controls']['512'],1)
            self.assertEqual(s['controls']['805'],0)

    def test_set_corruption(self):
        def change(root,path,v): root.find(path).set('Value',str(v))
        changes=[lambda r:change(r,'.//MidiTrack/DeviceChain/Mixer/Volume/Manual',.5),
                 lambda r:change(r,'.//MidiTrack/DeviceChain/MidiInputRouting/Target','MidiIn/External.All/-1'),
                 lambda r:r.find('.//MidiNoteEvent').set('Time','2.0001'),
                 lambda r:change(r,'.//Transport/LoopOn','true'),
                 lambda r:r.find('.//MidiTrack//AutomationTarget').set('Id',r.find('.//MidiTrack//ModulationTarget').get('Id')),
                 lambda r:change(r,'.//MidiClip/Loop/LoopOn','true')]
        for i,mutate in enumerate(changes):
            with self.subTest(case=i):
                root=batch.read_set(self.root/'prepared.als'); mutate(root)
                path=self.folder/'bad.als'; path.write_bytes(gzip.compress(ET.tostring(root)))
                with self.assertRaises(ValueError): batch.inspect_set(self.plan,self.root,path)

    def test_unknown_schema_and_truncated_state(self):
        root=batch.read_set(self.root/'prepared.als'); root.set('Creator','Ableton Live 99')
        path=self.folder/'unknown.als';path.write_bytes(gzip.compress(ET.tostring(root)))
        with self.assertRaises(ValueError):batch.read_set(path)
        path.write_bytes(gzip.compress(b'<Ableton><broken>'))
        with self.assertRaisesRegex(ValueError,'malformed Live Set XML'):batch.read_set(path)
        path=self.folder/'broken.bin';path.write_bytes(b'MMUCSTA1')
        with self.assertRaises(ValueError):batch.helper(HELPER,'inspect',path)

    def test_existing_destination_refused(self):
        with self.assertRaises(ValueError):batch.prepare(self.args)

    def test_boundary_mode_rejects_ordinary_and_multiple_tracks(self):
        for size in (1,8):
            args=copy.copy(self.args);args.output=self.folder/('boundary-invalid-'+str(size))
            args.boundary=True;args.batch_size=size
            with self.assertRaisesRegex(ValueError,'boundary mode requires one named boundary fixture'):
                batch.prepare(args)

    def test_boundary_requires_explicit_mode(self):
        args=copy.copy(self.args);args.output=self.folder/'boundary-without-opt-in'
        args.pilot=False;args.select=['boundary-2147483648-audio'];args.batch_size=1
        args.import_run=self.boundary_run
        with self.assertRaisesRegex(ValueError,'boundary fixtures require --boundary'):
            batch.prepare(args)

    def test_explicit_single_boundary_preparation(self):
        args=copy.copy(self.args);args.output=self.folder/'boundary-single'
        args.boundary=True;args.pilot=False;args.select=['boundary-2147483648-audio'];args.batch_size=1
        args.import_run=self.boundary_run
        result=batch.prepare(args)
        self.assertEqual(result['qualification_scope'],'SINGLE_BOUNDARY')
        p=batch.read_json(args.output/'batch-001/plan.json')
        self.assertEqual(len(p['rows']),1);self.assertEqual(p['rows'][0]['inspection']['frames'],4800)
        self.assertEqual(p['settings']['length_beats'],5)

    def test_zero_payload_and_late_nonzero_match_original_oracle(self):
        spec=importlib.util.spec_from_file_location('original_oracle',Path(__file__).with_name('ScalarOracle.py'))
        original=importlib.util.module_from_spec(spec);spec.loader.exec_module(original)
        path=self.folder/'zero-and-late.pcm'
        for rate in (48000,192000):
            state={'frames':20000,'rate':rate,'channels':2,'storage':0,'payload_offset':0}
            path.write_bytes(bytes(160000))
            total=48000+math.ceil(20000/(rate/48000))+8
            self.assertEqual(list(oracle.expected_frames(path,state,total)),[(0.,0.)]*total)
            # Beyond the first 64 KiB: a partial scan must not classify this as silence.
            with path.open('r+b') as stream:stream.seek(4*(20000+19980));stream.write(struct.pack('<i',2**30))
            actual=list(oracle.expected_frames(path,state,total))
            self.assertTrue(any(a or b for a,b in actual))
            self.assertEqual(actual,list(original.expected_frames(path,state,total)))

    def test_generated_xml_deterministic(self):
        path=self.root/'prepared.als';original=path.read_bytes(); path.unlink()
        try:
            batch.generate_set(self.plan['rows'],[r['inspection'] for r in self.plan['rows']],self.root,self.plan['settings']['length_beats'])
            self.assertEqual(original,path.read_bytes())
        finally:
            path.write_bytes(original)

    def test_archived_native_control(self):
        row=self.plan['rows'][0]
        path=self.folder/'control.wav'
        control=struct.unpack('<6000f', (DATA/'control.f32').read_bytes())
        wave(path,[0.]*96000+list(control)+[0.]*90000)
        result=oracle.compare(path,self.root/row['payload'],row['inspection'],96000)
        self.assertEqual(result['status'],'PASS'); self.assertLess(result['maximum_absolute_error'],4e-9)

    def test_audio_negative_controls(self):
        row=self.plan['rows'][0];state=row['inspection'];payload=self.root/row['payload']
        expected=[v for frame in oracle.expected_frames(payload,state,96000) for v in frame]
        controls={'silence':[0.0]*len(expected),'shift':[0.,0.]+expected[:-2],
                  'channels':[expected[i^1] for i in range(len(expected))],
                  'gain':[v*.5 for v in expected]}
        for name,data in controls.items():
            path=self.folder/(name+'.wav');wave(path,data)
            with self.subTest(case=name): self.assertEqual(oracle.compare(path,payload,state,96000)['status'],'FAIL')
        for name,data in [('nan',[float('nan')]+expected[1:]),('short',expected[:-2])]:
            path=self.folder/(name+'.wav');wave(path,data)
            with self.assertRaises(ValueError):oracle.compare(path,payload,state,96000)

    def test_resampling_duration_mono_and_dc(self):
        # Analytic constant interior: full-kernel normalization yields exactly DC.
        for rate in [8000,16000,22050,24000,32000,44100,48000,96000,192000]:
            path=self.folder/'dc.pcm'; path.write_bytes(struct.pack('<4096f',*([.25]*4096)))
            state={'frames':4096,'rate':rate,'channels':1,'storage':1,'payload_offset':0}
            count=math.ceil(4096/(rate/48000)); total=48000+count+8
            result=list(oracle.expected_frames(path,state,total))
            self.assertEqual(len(result),total);self.assertEqual(result[48000],(0.,0.))
            self.assertEqual(result[48000+count-1],(0.,0.));self.assertEqual(result[-1],(0.,0.))
            ceiling=10**(-1/20)
            target=ceiling*math.tanh(.25/math.sqrt(2)*10**(-12/20)/ceiling)
            self.assertAlmostEqual(result[48000+count//2][0],target,places=12)
            self.assertEqual(result[48000+count//2][0],result[48000+count//2][1])

    def test_one_frame_and_short_fades(self):
        path=self.folder/'one.pcm';path.write_bytes(struct.pack('<f',.5))
        state={'frames':1,'rate':48000,'channels':1,'storage':1,'payload_offset':0}
        self.assertTrue(all(frame==(0.,0.) for frame in oracle.expected_frames(path,state,48002)))
        state['rate']=8000
        result=list(oracle.expected_frames(path,state,48008))
        self.assertTrue(any(a!=0 for a,b in result));self.assertEqual(result[48005],(0.,0.))

    def test_fractional_impulse_phase_and_zero_extension(self):
        # Analytic continuous kernel at a half-frame offset; this check does not
        # use the model's table/weight helpers to construct the expectation.
        def i0(x):
            return sum((x/2)**(2*k)/(math.factorial(k)**2) for k in range(40))
        def kernel(x):
            if abs(x)>=16:return 0.
            return (1. if x==0 else math.sin(math.pi*x)/(math.pi*x))*i0(8.6*math.sqrt(1-(x/16)**2))/i0(8.6)
        path=self.folder/'impulse.pcm'
        planes=[0.]*128;planes[0]=1.;planes[64+4]=.5
        path.write_bytes(struct.pack('<128f',*planes))
        state={'frames':64,'rate':24000,'channels':2,'storage':1,'payload_offset':0}
        result=list(oracle.expected_frames(path,state,48130))
        for n in [1,3,9,17]:
            pos=n/2;denominator=sum(kernel(pos-i) for i in range(math.ceil(pos-16),math.ceil(pos-16)+32))
            envelope=(1-math.cos(math.pi*min(n/64,(127-n)/64)))/2
            ceiling=10**(-1/20);gain=10**(-12/20)
            targets=[ceiling*math.tanh(kernel(pos)*envelope*gain/denominator/ceiling),
                     ceiling*math.tanh(.5*kernel(pos-4)*envelope*gain/denominator/ceiling)]
            for actual,target in zip(result[48000+n],targets):self.assertAlmostEqual(actual,target,places=12)

    def test_wrong_wave_headers_and_truncation(self):
        path=self.folder/'format.wav';wave(path,[0.,0.]*8);valid=path.read_bytes()
        for data in [valid[:-1],valid+b'junk',valid[:24]+struct.pack('<I',44100)+valid[28:],
                     valid[:22]+struct.pack('<H',1)+valid[24:]]:
            path.write_bytes(data)
            with self.assertRaises(ValueError):oracle.wave_info(path)

    def test_pending_observation_cannot_verify_or_reconcile(self):
        result=batch.verify(argparse.Namespace(plan=self.root/'plan.json',observation=self.root/'observation.pending.json',result=self.folder/'failure.json'))
        self.assertEqual(result['status'],'FAIL');self.assertEqual(result['rows'],[])
        with self.assertRaises(ValueError):batch.reconcile(argparse.Namespace(matrix=self.folder/'input.json',reports=[self.folder/'failure.json'],output=self.folder/'matrix.json'))

    def test_payload_tampering(self):
        path=self.root/self.plan['rows'][0]['payload'];data=path.read_bytes()
        try:
            path.write_bytes(data[:-1]+bytes([data[-1]^1]))
            with self.assertRaises(ValueError):batch.load_plan(self.root/'plan.json')
        finally:path.write_bytes(data)

    def test_synthetic_export_resume_and_failure_paths(self):
        # Exercise the evidence protocol, not a native-host claim. Everything
        # here is synthetic, retained only inside this disposable test directory.
        root=self.root
        (root/'native.als').write_bytes((root/'prepared.als').read_bytes())
        evidence=root/'synthetic.txt';evidence.write_text('SYNTHETIC TEST: no Live execution')
        obs=batch.read_json(root/'observation.pending.json')
        obs.update(status='COMPLETE',host_path=self.plan['candidate'],host_sha256=self.plan['candidate_sha256'],
                   loaded_module_path=self.plan['candidate'],loaded_module_evidence='synthetic.txt',
                   loaded_module_evidence_sha256=batch.sha256(evidence),settings_evidence='synthetic.txt',
                   settings_evidence_sha256=batch.sha256(evidence),saved_set_sha256=batch.sha256(root/'native.als'),
                   export_complete=True,operator='SYNTHETIC TEST',recorded_at='2026-12-05T00:00:00Z',
                   os_version='SYNTHETIC',pid=1)
        for row in self.plan['rows']:
            path=root/'exports'/(row['track']+'.wav')
            samples=[v for frame in oracle.expected_frames(root/row['payload'],row['inspection'],self.plan['render_frames']) for v in frame]
            wave(path,samples);obs['exports'][row['track']]=str(path.relative_to(root))
        op=root/'synthetic-observation.json';batch.write_json(op,obs)
        def check(): return batch.native_observation(root/'plan.json',self.plan,root,op)
        check()
        args=argparse.Namespace(plan=root/'plan.json',observation=op,result=root/'synthetic-result.json')
        self.assertEqual(batch.verify(args)['status'],'PASS')
        # The real import matrix is bound to a historical build. Create only
        # synthetic inputs here so the test works after a candidate rebuild.
        inputs={'candidate_executable_sha256':self.plan['candidate_sha256'],
                'rows':[dict(id=row['id'],candidate_import='PASS',decoded_content='PASS',
                             instrument_output='PENDING') for row in self.plan['rows']]}
        matrix=root/'synthetic-input.json'
        batch.write_json(matrix,inputs)
        mismatch=root/'different-candidate.json'
        batch.write_json(mismatch,dict(inputs,candidate_executable_sha256='0'*64))
        with self.assertRaisesRegex(ValueError,'matrix candidate differs'):
            batch.reconcile(argparse.Namespace(matrix=mismatch,reports=[args.result],output=root/'wrong.json'))
        self.assertFalse((root/'wrong.json').exists())
        summary=batch.reconcile(argparse.Namespace(matrix=matrix,reports=[args.result],
            output=root/'synthetic-matrix.json'))
        self.assertEqual(summary['instrument_passes'],8)
        self.assertEqual(batch.read_json(matrix),inputs)
        failures=[]
        changed=copy.deepcopy(obs); changed['settings']['normalize']=True; failures.append(changed)
        changed=copy.deepcopy(obs); changed['exports']['R02']=changed['exports']['R01']; failures.append(changed)
        changed=copy.deepcopy(obs); changed['candidate_sha256']='0'*64; failures.append(changed)
        changed=copy.deepcopy(obs); changed['exports']['R01']='../outside.wav'; failures.append(changed)
        for index,changed in enumerate(failures):
            op.write_text(json.dumps(changed))
            with self.subTest(case=index),self.assertRaises(ValueError):check()
        op.write_text(json.dumps(obs))
        extra=root/'exports/extra.WAV';extra.write_bytes(b'unexpected')
        with self.assertRaises(ValueError):check()
        extra.unlink()
        missing=root/obs['exports']['R01'];saved=missing.read_bytes();missing.unlink()
        with self.assertRaises(ValueError):check()
        missing.write_bytes(saved)
        # Manual resume uses the same untouched plan and a fresh result path.
        args.result=root/'synthetic-resume.json'
        self.assertEqual(batch.verify(args)['status'],'PASS')
        # A forged PASS flag cannot bypass an independent audio recheck.
        damaged=bytearray(saved);damaged[44+48010*8:48+48010*8]=struct.pack('<f',.5);missing.write_bytes(damaged)
        report=batch.read_json(args.result); report['rows'][0]['wave_sha256']=batch.sha256(missing)
        args.result.write_text(json.dumps(report))
        with self.assertRaisesRegex(ValueError,'independent recheck failed'):
            batch.reconcile(argparse.Namespace(matrix=matrix,reports=[args.result],output=root/'forged-matrix.json'))
        missing.write_bytes(saved)


if __name__=='__main__':unittest.main()

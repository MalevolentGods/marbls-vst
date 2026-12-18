#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Tooling regression only: synthetic observations never qualify native behavior."""
import argparse
import copy
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'scripts'))
import native_collection_batch as batch
HELPER = Path(sys.argv.pop(1)).resolve() if len(sys.argv)>1 else ROOT/'build/dev/tests/collection_batch_state'
RENDER_HELPER = Path(sys.argv.pop(1)).resolve() if len(sys.argv)>1 else ROOT/'build/dev/tests/render_batch_state'
from BatchFixtures import DATA as ARCHIVE, configure, import_run


def wave(path, frames=96000, delta=0., silent=False):
    values = [0.]*(frames*2)
    if not silent:
        values[48000*2] = .1+delta; values[48000*2+1] = -.2
    data = struct.pack('<%df' % len(values), *values)
    fmt = struct.pack('<HHIIHH', 3, 2, 48000, 384000, 8, 32)
    path.write_bytes(b'RIFF'+struct.pack('<I',36+len(data))+b'WAVEfmt '+struct.pack('<I',16)+fmt+b'data'+struct.pack('<I',len(data))+data)


class CollectionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory(prefix='marbls-collection-tests-')
        cls.root = Path(cls.tmp.name)
        configure(batch.render, cls.root)
        ids = sorted({batch.layout(n)['fixture'] for n in range(3, 11)})
        cls.args = argparse.Namespace(output=cls.root/'run',
            candidate=HELPER.parents[1]/'MARBLS.vst3/Contents/MacOS/MARBLS',
            helper=RENDER_HELPER, collection_helper=HELPER, manifest=ROOT/'tests/fixtures/manifest.json',
            import_run=import_run(batch.render, cls.root / "inputs", ids))
        cls.index = batch.prepare(cls.args)

    @classmethod
    def tearDownClass(cls): cls.tmp.cleanup()

    def trial(self, number):
        path = self.args.output/('trial-%02d'%number)/'plan.json'
        p, root = batch.load_plan(path)
        return path, p, root

    def test_eight_independent_pending_projects_and_all_route_storage_pairs(self):
        self.assertEqual([r['trial'] for r in self.index['trials']], list(range(3,11)))
        self.assertEqual({(batch.layout(n)['storage'],batch.layout(n)['route']) for n in range(3,11)},
                         {(0,'source-copy'),(1,'source-copy'),(0,'typed-wav'),(1,'typed-wav')})
        for number in range(3,11):
            path,p,root = self.trial(number)
            self.assertEqual(batch.status(path)['completed'], [])
            self.assertEqual(batch.status(path)['status'], 'PENDING')
            self.assertFalse(batch.project_path(p,root).exists())
            self.assertEqual(batch.sha256(root/p['source']), p['source_sha256'])
        with self.assertRaises(ValueError): batch.layout(2)
        with self.assertRaises(ValueError): batch.prepare(self.args)

    def test_observation_templates_do_not_claim_actions(self):
        path,p,root = self.trial(3)
        for stage in batch.ACTIONS:
            o = batch.observation_template(path,stage)
            self.assertEqual(o['status'],'PENDING')
            self.assertFalse(any(o['actions'].values()))
            with self.assertRaisesRegex(ValueError,'incomplete/wrong'):
                batch.validate_observation(p,root,path,o,stage)

    def test_stage_order_and_unrecorded_move_rejected(self):
        path,p,root = self.trial(3)
        with self.assertRaisesRegex(ValueError,'out of order'):
            batch.record_stage(path,'recovered',root/'absent.json')
        with self.assertRaisesRegex(ValueError,'required before project move'):
            batch.move_owned(path,'move-project')
        with self.assertRaisesRegex(ValueError,'wrong checkpoint'):
            batch.move_owned(path,'hide-source')

    def test_full_capture_comparison_and_reset_from_real_archives(self):
        base = ARCHIVE/'baseline-state.bin'
        same = batch.render.helper(HELPER,'compare',base,base)
        for key in ('working_rng_equal','working_engine_equal','working_bridge_equal','working_beat_equal'):
            self.assertTrue(same[key])
        flags = batch.render.helper(HELPER,'compare',base,ARCHIVE/'relinked-reopened-state.bin')
        for key in ('capture_equal','controls_equal','sample_equal','provenance_equal','slices_equal'):
            self.assertTrue(flags[key])
        reset = batch.render.helper(HELPER,'compare',base,ARCHIVE/'reset-reopened-state.bin')
        self.assertTrue(reset['capture_equal']); self.assertTrue(reset['reset_controls_equal'])
        self.assertFalse(reset['controls_equal'])
        initial = batch.render.helper(HELPER,'compare',base,ARCHIVE/'initial-native-state.bin')
        self.assertFalse(initial['capture_equal'])
        # Frozen archived native chunks exercise the decoder, not a new native run.
        data = bytearray(base.read_bytes());data[-1] ^= 1
        corrupt = self.root/'corrupt.bin';corrupt.write_bytes(data)
        with self.assertRaisesRegex(ValueError,'state helper failed'):
            batch.render.helper(HELPER,'inspect',corrupt)

    def test_native_set_host_routing_checked(self):
        path,p,root = self.trial(3)
        seed = root/p['prepared_set']
        batch.inspect_native(p,root,seed)
        xml = batch.render.read_set(seed)
        xml.find('.//MidiTrack/DeviceChain/Mixer/Volume/Manual').set('Value','.5')
        import gzip, xml.etree.ElementTree as ET
        bad = root/'bad-routing.als';bad.write_bytes(gzip.compress(ET.tostring(xml)))
        with self.assertRaisesRegex(ValueError,'changed DeviceChain/Mixer/Volume'):
            batch.inspect_native(p,root,bad)

    def test_audio_tolerance_silence_and_finite_values(self):
        a,b = self.root/'a.wav',self.root/'b.wav';wave(a);wave(b)
        self.assertTrue(batch.compare_audio(a,b)['sample_bytes_identical'])
        wave(b,delta=5e-6);self.assertLess(batch.compare_audio(b,a)['maximum_absolute_error'],1e-5)
        wave(b,delta=.001)
        with self.assertRaisesRegex(ValueError,'audio differs'):batch.compare_audio(b,a)
        wave(b,silent=True);self.assertEqual(batch.compare_audio(b,silent=True)['peak'],0)
        with self.assertRaisesRegex(ValueError,'unexpected silent'):batch.compare_audio(b)
        wave(b,delta=float('nan'))
        with self.assertRaisesRegex(ValueError,'non-finite'):batch.compare_audio(b,a)
        wave(b,frames=96001)
        with self.assertRaisesRegex(ValueError,'wrong render length'):batch.compare_audio(b,a)

    def test_collected_pcm_corruption_and_type_rejected(self):
        _,p,root = self.trial(4);source = root/p['source']
        pcm = batch.pcm_data(source,1);self.assertEqual(len(pcm),24000)
        with self.assertRaisesRegex(ValueError,'wrong typed'):batch.pcm_data(source,0)
        broken = root/'bad.wav';broken.write_bytes(source.read_bytes()[:-1])
        with self.assertRaises(ValueError):batch.pcm_data(broken,1)

    def test_owned_paths_and_symlinks_rejected(self):
        _,p,root = self.trial(4)
        for name in ('../escape','/tmp/escape'):
            with self.assertRaises(ValueError):batch.owned_path(root,name)
        link = root/'escape';link.symlink_to(self.root,target_is_directory=True)
        with self.assertRaisesRegex(ValueError,'symlink'):batch.owned_path(root,'escape/file')
        with self.assertRaisesRegex(ValueError,'symlink'):batch.inventory(root)
        link.unlink()

    def test_plan_tool_and_fixture_binding(self):
        path,p,root = self.trial(4)
        original = path.read_bytes()
        try:
            bad = copy.deepcopy(p);bad['helper_sha256']='0'*64;path.write_text(json.dumps(bad))
            with self.assertRaisesRegex(ValueError,'helper changed'):batch.load_plan(path)
        finally:path.write_bytes(original)
        source = root/p['source'];original = source.read_bytes()
        try:
            source.write_bytes(original+b'changed')
            with self.assertRaisesRegex(ValueError,'owned source changed'):batch.load_plan(path)
        finally:source.write_bytes(original)

    def test_native_context_and_evidence_required(self):
        path,p,root = self.trial(7);obs = self.observation(path,p,root,'baseline')
        batch.validate_observation(p,root,path,obs,'baseline')
        for edit in (lambda o:o['actions'].update(capture=False),
                     lambda o:o.update(export_complete=False),
                     lambda o:o.update(ui_evidence_sha256='0'*64),
                     lambda o:o['settings'].update(normalize=True)):
            bad=copy.deepcopy(obs);edit(bad)
            with self.assertRaises(ValueError):batch.validate_observation(p,root,path,bad,'baseline')

    def test_sealing_never_infers_native_completion(self):
        path,p,root = self.trial(8)
        draft=root/'pending.json';draft.write_text(json.dumps(batch.observation_template(path,'baseline')))
        with self.assertRaisesRegex(ValueError,'finish native'):
            batch.seal_observation(path,draft,root/'sealed.json')
        self.assertFalse((root/'sealed.json').exists())

    def test_exclusive_move_preserves_conflicting_destination(self):
        source=self.root/'move-a';destination=self.root/'move-b';source.mkdir();destination.mkdir()
        (source/'owned.txt').write_text('owned')
        with self.assertRaises(OSError):batch.rename_exclusive(source,destination)
        self.assertEqual((source/'owned.txt').read_text(),'owned')
        self.assertEqual(list(destination.iterdir()),[])

    def test_record_directory_symlink_rejected(self):
        path,p,root=self.trial(8);records=root/'records';records.rmdir()
        records.symlink_to(self.root,target_is_directory=True)
        try:
            with self.assertRaisesRegex(ValueError,'symlink'):batch.load_plan(path)
        finally:records.unlink();records.mkdir()

    def test_media_identity_and_duplicate_copies_rejected(self):
        _,p,root=self.trial(9);project=batch.project_path(p,root);media=project/'Samples/MARBLS/sample.wav'
        media.parent.mkdir(parents=True);shutil.copyfile(root/p['source'],media)
        decoded=dict(reference_kind=2,reference='Samples/MARBLS/sample.wav',
            reference_sha256=batch.sha256(media),reference_bytes=media.stat().st_size)
        self.assertTrue(batch.media_check(p,root,decoded,False)['pcm_exact'])
        second=media.parent/'extra.wav';shutil.copyfile(media,second)
        with self.assertRaisesRegex(ValueError,'additional collected'):batch.media_check(p,root,decoded,False)
        second.unlink();data=bytearray(media.read_bytes());data[-1]^=1;media.write_bytes(data)
        with self.assertRaisesRegex(ValueError,'collected file changed'):batch.media_check(p,root,decoded,False)

    def observation(self,path,p,root,stage):
        module=root/'evidence/module.txt';module.write_text('SYNTHETIC TEST module/UI observation; no native pass')
        context=dict(status='COMPLETE',candidate_sha256=p['candidate_sha256'],host_version='12.2.7',
            host_path=str(HELPER),host_sha256=batch.sha256(HELPER),loaded_module_path=p['candidate'],
            module_evidence='evidence/module.txt',module_evidence_sha256=batch.sha256(module),
            os_version='SYNTHETIC',architecture='arm64',operator='TEST',recorded_at='TEST',pid=1,buffer_frames=512,processing_rate=48000)
        c=root/'context.json';c.write_text(json.dumps(context))
        ui=root/'evidence'/(stage+'.txt');ui.write_text('SYNTHETIC TEST '+stage)
        obs=batch.observation_template(path,stage);obs.update(status='COMPLETE',operator='TEST',recorded_at='TEST',
            context_sha256=batch.sha256(c),ui_evidence='evidence/'+ui.name,ui_evidence_sha256=batch.sha256(ui))
        obs['actions']={k:True for k in obs['actions']}
        if stage in batch.AUDIO:
            wav=root/obs['export'];wave(wav,silent=stage=='moved');obs.update(export_sha256=batch.sha256(wav),
                export_complete=True,settings_evidence='evidence/'+ui.name,settings_evidence_sha256=batch.sha256(ui))
        return obs

    def test_resumable_workflow_and_interrupted_move(self):
        # Exercise real receipt/evidence/hash/move/audio machinery with synthetic
        # state inspection. The actual codec/helper and host structure have separate tests.
        path,p,root=self.trial(5);project=batch.project_path(p,root);project.mkdir()
        seed=batch.read_json(root/p['seed_plan'])['rows'][0]['inspection']
        state=copy.deepcopy(seed);state.update(reference_kind=1,reference=str(root/p['source']),capture=True,
            source_sha256=p['source_sha256'],pending=0,pending_reset=0)
        state['controls']['805']=7
        extra=dict(has_sample=True,capture_present=True,capture_transpose=0,controls_equal_capture=False,
            capture_sample_equal=True,capture_region_equal=True,capture_slices_equal=True,root_hint='')
        flags={k:True for k in ('schema_equal','sample_equal','provenance_equal','capture_equal','controls_equal',
            'region_equal','slices_equal','initial_restart_equal','initial_beat_equal','seed_action_equal',
            'reset_controls_equal','reset_region_equal','reset_slices_equal','reset_seed_action_equal')}
        def inspect(_p,_r,file):
            saved=json.loads(file.read_text());return file.read_bytes(),saved['state'],saved['extra']
        with patch.object(batch,'inspect_native',side_effect=inspect),patch.object(batch,'compare_states',return_value=flags):
            for stage in batch.STAGES:
                obs=self.observation(path,p,root,stage)
                if stage=='collected':
                    move=self.observation(path,p,root,'hide-source');movefile=root/'hide.json';movefile.write_text(json.dumps(move))
                    # Simulate interruption after rename but before DONE receipt.
                    real_write=batch.write_json
                    def interrupt(file,value):
                        if Path(file).name=='hide-source.json':raise OSError('simulated interrupted completion')
                        return real_write(file,value)
                    with patch.object(batch,'write_json',side_effect=interrupt):
                        with self.assertRaisesRegex(OSError,'interrupted'):batch.move_owned(path,'hide-source',movefile)
                    self.assertFalse((root/p['source']).exists())
                    self.assertIn('Resume hide-source',batch.status(path)['next_action'])
                    batch.move_owned(path,'hide-source')
                    media=project/'Samples/MARBLS/test.wav';media.parent.mkdir(parents=True)
                    shutil.copyfile(root/p['unavailable_source'],media)
                    state.update(reference_kind=2,reference='Samples/MARBLS/test.wav',
                        reference_sha256=batch.sha256(media),reference_bytes=media.stat().st_size)
                    extra['root_hint']=str(project)
                if stage=='moved':
                    move=self.observation(path,p,root,'move-project');movefile=root/'move.json';movefile.write_text(json.dumps(move))
                    def interrupt_project(file,value):
                        if Path(file).name=='move-project.json':raise OSError('simulated interrupted completion')
                        return real_write(file,value)
                    with patch.object(batch,'write_json',side_effect=interrupt_project):
                        with self.assertRaisesRegex(OSError,'interrupted'):batch.move_owned(path,'move-project',movefile)
                    self.assertIn('Resume move-project',batch.status(path)['next_action'])
                    batch.move_owned(path,'move-project')
                    self.assertFalse(project.exists());project=batch.project_path(p,root,True)
                    obs['sample_status']='Missing Sample'
                if stage=='relinked':extra['root_hint']=str(project);obs['folder_relink_performed']=True
                if stage.startswith('reset'):state['controls']['805']=0;extra['controls_equal_capture']=True
                saved=root/obs['saved_set'];saved.write_text(json.dumps(dict(state=state,extra=extra)))
                obs['saved_set_sha256']=batch.sha256(saved);of=root/(stage+'.observation.json');of.write_text(json.dumps(obs))
                if stage=='recovered':
                    bad=dict(flags,capture_equal=False)
                    with patch.object(batch,'compare_states',return_value=bad):
                        with self.assertRaisesRegex(ValueError,'captured state differs'):
                            batch.check_stage(p,root,stage,obs)
                batch.record_stage(path,stage,of)
                self.assertIn(stage,batch.status(path)['completed'])
                with self.assertRaisesRegex(ValueError,'already complete'):batch.record_stage(path,stage,of)
            self.assertEqual(batch.status(path)['status'],'MEASURED_PASS_LISTENING_PENDING')
            evidence=root/'evidence/listener.txt';evidence.write_text('SYNTHETIC listener result; not a native pass')
            listening=dict(plan_sha256=batch.sha256(path),status='PASS',listener='TEST',notes='Synthetic only',
                recorded_at='TEST',evidence='evidence/listener.txt',evidence_sha256=batch.sha256(evidence))
            listenfile=root/'listening.json';listenfile.write_text(json.dumps(listening))
            self.assertEqual(batch.record_listening(path,listenfile)['status'],'TRIAL_PASS')
            # Editing a previously verified export invalidates resume.
            wave(root/'exports/recovered.wav',delta=.01)
            with self.assertRaisesRegex(ValueError,'changed export'):batch.status(path)


if __name__=='__main__': unittest.main()

#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""External bundle host controls: bounded input, exact timeline, fail-closed output."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

probe,bundle=map(lambda x:Path(x).resolve(),sys.argv[1:])
count=0

def run(*args, ok=True):
    global count
    result=subprocess.run([str(probe),*map(str,args)],capture_output=True,text=True,timeout=30)
    assert (result.returncode==0)==ok,(args,result.stdout,result.stderr)
    count+=1
    return json.loads(result.stdout) if ok else None

with tempfile.TemporaryDirectory(prefix='marbls-bundle-transport-') as temp:
    root=Path(temp);state=root/'empty.bin';run('--empty-state',bundle,state)
    before=state.read_bytes();run('--empty-state',bundle,state,ok=False);assert state.read_bytes()==before
    for block,stop in [(1,0),(7,17),(128,128),(512,257),(65536,257)]:
        out=root/f'{block}.wav';meta=run(bundle,state,257,stop,block,out)
        assert meta['playing_frames']==stop and meta['stopped_frames']==257-stop
        assert meta['frames']==257 and meta['stop_frame']==stop and meta['block_frames']==block
        expected=(stop+block-1)//block+(257-stop+block-1)//block
        assert meta['callbacks']==expected
        assert meta['peak']==meta['post_release_peak']==0
        assert meta['first_nonzero_frame']==meta['last_nonzero_frame']==-1
        assert meta['latency_samples']==8 and meta['reported_tail_samples']==0
        raw=out.read_bytes();assert len(raw)==44+257*8 and raw[:4]==b'RIFF'
        assert struct.unpack_from('<I',raw,4)==(len(raw)-8,)
        assert struct.unpack_from('<HHIIHH',raw,20)==(3,2,48000,384000,8,32)
        assert raw[36:40]==b'data' and struct.unpack_from('<I',raw,40)==(257*8,)
        assert not any(raw[44:])
    final=root/'final.bin'
    meta=run(bundle,state,257,129,64,root/'capture.wav',48000,final)
    assert meta['callbacks']==5
    snapshot=final.read_bytes()
    assert snapshot and snapshot!=before
    run(bundle,final,1,0,1,root/'reload.wav')
    run(bundle,state,257,129,64,root/'collision.wav',48000,final,ok=False)
    assert final.read_bytes()==snapshot and not (root/'collision.wav').exists()
    run(bundle,state,257,129,64,root/'alias.wav',48000,root/'alias.wav',ok=False)
    assert not (root/'alias.wav').exists()
    for rate in [44100,48000,88200,96000,176400,192000]:
        for block in [64,128,512]:
            out=root/f'rate-{rate}-{block}.wav'
            meta=run(bundle,state,257,129,block,out,rate)
            assert meta['rate']==rate and meta['frames']==257
            assert meta['playing_frames']==129 and meta['stopped_frames']==128
            assert meta['callbacks']==(129+block-1)//block+(128+block-1)//block
            raw=out.read_bytes()
            assert struct.unpack_from('<II',raw,24)==(rate,rate*8)
            assert meta['peak']==0 and not any(raw[44:])
    for rate in ['0','44099','48001','192001','-1','48000x','4294967296']:
        out=root/'bad-rate.wav'
        run(bundle,state,257,128,64,out,rate,ok=False)
        assert not out.exists()
    for total,stop,block in [('0','0','1'),('257','258','1'),('257','0','0'),('257','0','65537'),
                              ('57600001','0','512'),('-1','0','512'),('257x','0','512'),('4294967296','0','512')]:
        out=root/'invalid.wav';run(bundle,state,total,stop,block,out,ok=False);assert not out.exists()
    bad=root/'bad.bin';bad.write_bytes(b'bad state')
    for source in [bad,root/'missing.bin']:
        out=root/'bad-state.wav';run(bundle,source,257,128,64,out,ok=False);assert not out.exists()
    out=root/'preserved.wav';out.write_bytes(b'preserve');run(bundle,state,257,128,64,out,ok=False);assert out.read_bytes()==b'preserve'
    link=root/'link.wav';link.symlink_to(out);run(bundle,state,257,128,64,link,ok=False);assert out.read_bytes()==b'preserve'
    run(root/'missing.vst3',state,257,128,64,root/'missing.wav',ok=False);assert not (root/'missing.wav').exists()
print(f'PASS {count} bundle transport probe cases')

subprocess.run([sys.executable, '-B', Path(__file__).with_name('SdkStressTests.py'),
                probe, bundle], check=True)

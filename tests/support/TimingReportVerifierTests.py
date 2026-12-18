# SPDX-License-Identifier: AGPL-3.0-only
import importlib.util
from pathlib import Path
import unittest
import json
import subprocess
import sys
import tempfile
spec = importlib.util.spec_from_file_location('verifier', Path(__file__).resolve().parents[2] / 'scripts/verify-timing-report.py')
v = importlib.util.module_from_spec(spec)
spec.loader.exec_module(v)

class Reports(unittest.TestCase):
    def report(self):
        return dict(begun=3, completed=3, observed=3, lost=0, invalid=0,
                    maximum=10, histogram=[0, 0, 0, 0, 3]+[0]*60,
                    missedDeadlines=0, samplesComplete=True, deadlinePassed=True,
                    numerator=125, denominator=3)
    def test_complete(self):
        v.verify(self.report())
    def test_stable_pair(self):
        result = v.verify(self.report(), self.report())
        self.assertTrue(result['stable_pair'])
        self.assertFalse(result['native_acceptance'])
    def test_changing_pair(self):
        for change in ('count', 'maximum', 'timebase'):
            first, second = self.report(), self.report()
            if change == 'count':
                second.update(begun=4, completed=4, observed=4)
                second['histogram'][4] = 4
            elif change == 'maximum':
                second['maximum'] = 11
            else:
                second['numerator'] = 126
            v.verify(second)  # Individually valid does not mean stable.
            with self.assertRaises(ValueError):
                v.verify(first, second)
    def test_invalid_second_snapshot(self):
        second = self.report()
        second['lost'] = 1
        with self.assertRaises(ValueError):
            v.verify(self.report(), second)
    def test_pair_cli(self):
        with tempfile.TemporaryDirectory() as folder:
            first, second = Path(folder)/'first.json', Path(folder)/'second.json'
            first.write_text(json.dumps(self.report()))
            second.write_text(first.read_text())
            command = [sys.executable, str(Path(v.__file__)), str(first),
                       '--stable-with', str(second)]
            result = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertTrue(json.loads(result.stdout)['stable_pair'])
            for content in ('null', '{}', '{', json.dumps(dict(self.report(), maximum=11))):
                second.write_text(content)
                result = subprocess.run(command, capture_output=True, text=True)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('FAIL:', result.stderr)
            second.unlink()
            self.assertNotEqual(subprocess.run(command, capture_output=True).returncode, 0)
    def test_bad_counts(self):
        for key in ['begun', 'completed', 'observed', 'lost', 'invalid', 'missedDeadlines']:
            with self.subTest(key=key):
                r=self.report();r[key]+=1
                with self.assertRaises(ValueError):v.verify(r)
    def test_histogram(self):
        for hist in [[0]*65, [3], [True]+[0]*64, [3]+[0]*64]:
            r=self.report();r['histogram']=hist
            with self.assertRaises(ValueError):v.verify(r)
    def test_invalid_fields(self):
        for key,value in [('maximum',-1),('observed',True),('numerator',0),('denominator',0),('maximum',1.0),('samplesComplete',False),('deadlinePassed',False)]:
            r=self.report();r[key]=value
            with self.assertRaises(ValueError):v.verify(r)
    def test_empty(self):
        r=self.report();r.update(begun=0,completed=0,observed=0,maximum=0,histogram=[0]*65)
        with self.assertRaises(ValueError):v.verify(r)
    def test_missing(self):
        for key in self.report():
            r=self.report();del r[key]
            with self.assertRaises(ValueError):v.verify(r)

if __name__=='__main__':unittest.main()

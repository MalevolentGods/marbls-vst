#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
import copy
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("resource_verifier", Path(__file__).resolve().parents[2] / "scripts/verify-resource-capture.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

class Reports(unittest.TestCase):
    def report(self):
        sample = dict.fromkeys(("elapsed_ns", "accounted_bytes", "assets", "request", "service_elapsed_ns", "stage", "operation", "error", "hashed_bytes", "decoded_frames", "telemetry_sequence", "voices", "midi_voices", "clock_backlog"), 0)
        sample.update(elapsed_ns=7, playing=False, fault=False)
        return dict(schema=1, kind="mmucs-resource-capture", native_acceptance=False, capacity=16384, nominal_interval_ns=5000000, count=1, lost=0, maximum_gap_ns=7, samples=[sample])

    def journal(self, overlap=True):
        def event(request, kind, op):
            return dict(elapsed_ns=1, request=request, kind=kind, operation=op, generation_slot=0, generation_epoch=1)
        events = [event(1, 0, 4), event(1, 1, 4), event(2, 0, 0), event(1, 2, 4)]
        if not overlap: events[2], events[3] = events[3], events[2]
        return dict(schema=1, instance=1, capacity=4096, lost=0, held_at_start=0, held_at_stop=0, events=events)

    def test_media_overlap_and_sequential_control(self):
        self.assertEqual(len(module.verify_media(self.journal())['conservative_admission_overlaps']), 1)
        self.assertEqual(module.verify_media(self.journal(False))['conservative_admission_overlaps'], [])

    def test_incomplete_or_corrupt_media_rejected(self):
        for key, value in [('lost', 1), ('held_at_start', 1), ('held_at_stop', 1), ('instance', 0), ('schema', True)]:
            journal = self.journal(); journal[key] = value
            with self.subTest(key=key), self.assertRaises(ValueError): module.verify_media(journal)
        for index in range(4):
            journal = self.journal(); del journal['events'][index]
            if index == 2: continue # Removing replacement leaves a valid no-overlap journal.
            with self.subTest(index=index), self.assertRaises(ValueError): module.verify_media(journal)

    def test_automatic_driver_requires_actual_overlap(self):
        report = self.journal(); report['automatic_replacement_request'] = 2
        self.assertEqual(module.verify_media(report)['automatic_replacement_request'], 2)
        report = self.journal(False); report['automatic_replacement_request'] = 2
        with self.assertRaises(ValueError): module.verify_media(report)

    def test_valid(self):
        result = module.verify(self.report())
        self.assertFalse(result["native_acceptance"])
        self.assertEqual(result["maximum_gap_ns"], 7)

    def test_corrupt_reports(self):
        for key, value in (("schema", True), ("native_acceptance", True), ("count", 2), ("lost", 1), ("maximum_gap_ns", 0), ("capacity", 1), ("samples", [])):
            with self.subTest(key=key):
                report = self.report()
                report[key] = value
                with self.assertRaises(ValueError): module.verify(report)
        for report in (None, [], True):
            with self.assertRaises(ValueError): module.verify(report)

    def test_corrupt_samples(self):
        for key, value in (("elapsed_ns", -1), ("accounted_bytes", True), ("assets", 3), ("voices", 25), ("stage", 16), ("operation", 7), ("playing", 0)):
            with self.subTest(key=key):
                report = self.report()
                report["samples"][0][key] = value
                with self.assertRaises(ValueError): module.verify(report)
        report = self.report()
        report["samples"].append(copy.deepcopy(report["samples"][0]))
        report["count"] = 2
        report["samples"][1]["elapsed_ns"] = 6
        with self.assertRaises(ValueError): module.verify(report)

if __name__ == "__main__": unittest.main()

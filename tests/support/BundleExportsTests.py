# SPDX-License-Identifier: AGPL-3.0-only
"""Keep JUCE and other implementation symbols private to the macOS VST3."""
import subprocess
import sys

expected = {"_bundleEntry", "_bundleExit", "_GetPluginFactory"}
exports = set(subprocess.check_output(
    ["/usr/bin/nm", "-gUj", sys.argv[1]], text=True
).splitlines())
if exports != expected:
    extra = exports - expected
    raise SystemExit(f"Missing exports {sorted(expected - exports)}, "
                     f"{len(extra)} unexpected exports including {sorted(extra)[:5]}")

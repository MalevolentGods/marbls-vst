# SPDX-License-Identifier: AGPL-3.0-only
"""Run the macOS SDK recall test with isolated JUCE and Foundation paths."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory(dir=Path.cwd()) as directory:
    home = str(Path(directory).resolve())
    subprocess.run([sys.argv[1], home], check=True,
                   env=dict(os.environ, HOME=home, CFFIXED_USER_HOME=home))

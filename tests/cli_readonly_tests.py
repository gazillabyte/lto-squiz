# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
"""Exercise the simplified CLI and reject unsafe YAML before device access."""
import pathlib
import re
import subprocess
import sys
import tempfile

binary = sys.argv[1]
help_result = subprocess.run([binary, "--help"], capture_output=True, text=True, timeout=10)
assert help_result.returncode == 0, help_result.stderr
assert "-c" in help_result.stdout
assert "--verbose" in help_result.stdout and "-v" in help_result.stdout
for flag in ("-v", "--verbose"):
    result = subprocess.run([binary, flag, "--version"], capture_output=True, text=True, timeout=10)
    assert result.returncode == 0 and "LTO-Squiz" in result.stdout, result.stderr
assert "--slots" not in help_result.stdout and "--execute" not in help_result.stdout
no_terminal = subprocess.run([binary], capture_output=True, text=True, timeout=10)
assert no_terminal.returncode == 1 and "interactive terminal" in no_terminal.stderr, no_terminal.stderr
for argument in ("--load", "--slots", "scan", "library", "--help-all"):
    result = subprocess.run([binary, argument], capture_output=True, text=True, timeout=10)
    assert result.returncode == 2, (argument, result.stderr)
with tempfile.TemporaryDirectory() as directory:
    config = pathlib.Path(directory) / "test.yaml"
    config.write_text("version: 1\ndrives:\n  - device: nonexistent-test-device\nread_ony: false\n", encoding="utf-8")
    result = subprocess.run([binary, "-c", str(config)], capture_output=True, text=True, timeout=10)
    assert result.returncode == 1 and "Unknown configuration setting" in result.stderr, result.stderr
    config.write_text("version: 1\nread_only: false\ndrives:\n  - device: nonexistent-test-device\n", encoding="utf-8")
    result = subprocess.run([binary, "-c", str(config)], capture_output=True, text=True, timeout=10)
    assert result.returncode == 1 and "not implement" not in result.stderr, result.stderr
    assert result.stderr.splitlines()[0].startswith("LTO-Squiz "), result.stderr
    assert re.search(r"\[\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2} [+-]\d{2}:\d{2}\] \[info\]", result.stderr), result.stderr
    assert "[debug]" not in result.stderr, result.stderr
    config.write_text("version: 1\nlog_file: scanner.log\ndrives:\n  - device: nonexistent-test-device\n", encoding="utf-8")
    result = subprocess.run([binary, "--verbose", "-c", str(config)], capture_output=True, text=True, timeout=10)
    assert result.returncode == 1 and "[debug] Opening drive" in result.stderr, result.stderr
    log = (pathlib.Path(directory) / "scanner.log").read_text(encoding="utf-8")
    assert log.startswith("LTO-Squiz ") and "[debug] Opening drive" in log, log
    assert re.search(r"\d{2}:\d{2}:\d{2} [+-]\d{2}:\d{2}", log), log
print("Simplified CLI and YAML validation passed.")

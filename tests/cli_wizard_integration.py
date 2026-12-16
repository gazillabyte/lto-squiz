# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
"""Drive real ncurses screens in a PTY with synthetic SCSI hardware only."""
import fcntl
import os
import pathlib
import pty
import select
import struct
import subprocess
import sys
import tempfile
import termios
import time
import pyte

binary = str(pathlib.Path(sys.argv[1]).resolve())


class Wizard:
    def __init__(self, directory, two_drives=False):
        self.master, slave = pty.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 28, 100, 0, 0))
        env = {**os.environ, "TERM": "xterm-256color"}
        if two_drives:
            env["SQUIZ_TEST_TWO_DRIVES"] = "1"
        self.process = subprocess.Popen([binary], cwd=directory, stdin=slave, stdout=slave,
                                        stderr=slave, env=env)
        os.close(slave)
        self.screen = pyte.Screen(100, 28)
        self.stream = pyte.ByteStream(self.screen)

    def wait(self, text):
        deadline = time.monotonic() + 10
        while text not in "\n".join(self.screen.display):
            if time.monotonic() > deadline:
                raise AssertionError((text, "\n".join(self.screen.display)))
            if select.select([self.master], [], [], 0.1)[0]:
                self.stream.feed(os.read(self.master, 65536))

    def answer(self, title, data=b"\r"):
        self.wait(title)
        keys = {
            "Library selected automatically": "changer",
            "Tape drive selected automatically": "drives[].device",
            "Drive bay selected automatically": "drives[].element, drives[].confirmed_mapping",
            "Select tape drives": "drives[].device",
            "Match tape drive to library bay": "drives[].element, drives[].confirmed_mapping",
            "May Squiz unload": "allow_startup_unload",
            "May Squiz fully": "allow_full_load",
            "Barcode filter": "barcode_filter",
            "JSON report directory": "output_dir",
            "Log file": "log_file",
            "Is it OK if we update": "read_only",
            "Continue after": "continue_on_error",
            "HTTPS upload URL": "http.url",
            "Unassigned tapes URL": "http.unassigned_url",
            "HTTP user ID": "http.user",
            "HTTP password environment variable": "http.password_env",
            "CA certificate bundle": "http.ca_bundle",
        }
        for prefix, key in keys.items():
            if title.startswith(prefix):
                self.wait("YAML key: " + key)
                break
        os.write(self.master, data)

    def verify_review_keys(self):
        self.wait("Review configuration")
        self.wait("[version]")
        text = "\n".join(self.screen.display)
        os.write(self.master, b"\x1b[6~")  # Page Down reaches the remaining review rows.
        self.wait("[http.ca_bundle]")
        text += "\n" + "\n".join(self.screen.display)
        for key in ("version", "changer", "transport_element", "drives[0].device",
                    "drives[0].element", "drives[0].confirmed_mapping", "cm_update.barcode",
                    "allow_full_load", "read_only", "move_media", "allow_startup_unload",
                    "barcode_filter", "output_dir", "log_file", "timeout", "continue_on_error",
                    "http.url", "http.unassigned_url", "http.user", "http.password_env", "http.ca_bundle"):
            assert "[" + key + "]" in text, (key, text)
        assert "[read_only]: " in text and "Squiz CM writes" in text

    def close(self):
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait(timeout=5)
        os.close(self.master)


with tempfile.TemporaryDirectory() as directory:
    for update in (False, True):
        wizard = Wizard(directory)
        try:
            wizard.answer("Library selected automatically")
            wizard.answer("Tape drive selected automatically")
            wizard.answer("Drive bay selected automatically")
            wizard.answer("May Squiz unload an already-loaded tape?", b"\x1bOB\r" if update else b"\r")
            wizard.answer("May Squiz fully load/thread tapes", b"\x1bOB\r" if not update else b"\r")
            # Existing default is editable, not appended to a blank hidden input.
            wizard.answer("Barcode filter", b"\x15!(CLN*)*\r")
            wizard.answer("JSON report directory")
            wizard.answer("Log file")
            wizard.answer("Is it OK if we update", b"\x1bOB\r" if update else b"\r")
            wizard.answer("Continue after recovered scan errors?")
            wizard.answer("HTTPS upload URL")
            if update:
                wizard.answer("Unassigned tapes URL", b"https://example.invalid/list\r")
                wizard.answer("HTTP user ID", b"synthetic\r")
                wizard.answer("HTTP password environment variable")
                wizard.answer("CA certificate bundle")
            else:
                wizard.answer("Unassigned tapes URL")
            wizard.verify_review_keys()
            wizard.answer("Review configuration")
            filename = "update.yaml" if update else "readonly.yaml"
            wizard.answer("Where should the YAML", b"\x15" + filename.encode() + b"\r")
            wizard.answer("Configuration saved")
            assert wizard.process.wait(timeout=5) == 0
            content = (pathlib.Path(directory) / filename).read_text()
            assert "allow_full_load: " + ("false" if update else "true") in content
            assert "read_only: " + ("false" if update else "true") in content
            assert "move_media: true" in content
            assert "allow_startup_unload: " + ("true" if update else "false") in content
            assert "!(CLN*)*" in content
            assert "element: 257" in content
            assert "cm_update:" not in content
            assert "unassigned_url:" in content
            assert ("https://example.invalid/list" in content) == update
        finally:
            wizard.close()
    wizard = Wizard(directory)
    try:
        wizard.answer("Library selected automatically", b"\x1b")
        assert wizard.process.wait(timeout=5) == 0
        assert len(list(pathlib.Path(directory).glob("*.yaml"))) == 2
    finally:
        wizard.close()
    wizard = Wizard(directory, two_drives=True)
    try:
        wizard.answer("Library selected automatically")
        wizard.answer("Select tape drives", b"\x1bOB \r")
        wizard.answer("Match tape drive to library bay")
        wizard.answer("synthetic-drive-2")
        wizard.answer("May Squiz unload an already-loaded tape?")
        wizard.answer("May Squiz fully load/thread tapes")
        wizard.answer("Barcode filter")
        wizard.answer("JSON report directory")
        wizard.answer("Log file")
        wizard.answer("Is it OK if we update")
        wizard.answer("Continue after recovered scan errors?")
        wizard.answer("HTTPS upload URL")
        wizard.answer("Unassigned tapes URL")
        wizard.verify_review_keys()
        wizard.answer("Review configuration")
        wizard.answer("Where should the YAML", b"\x15multiple.yaml\r")
        wizard.answer("Configuration saved")
        assert wizard.process.wait(timeout=5) == 0
        content = (pathlib.Path(directory) / "multiple.yaml").read_text()
        assert "synthetic-drive-2" in content and "element: 258" in content
    finally:
        wizard.close()
print("Curses automatic selection, editing, CM consent, review/save and cancellation passed.")

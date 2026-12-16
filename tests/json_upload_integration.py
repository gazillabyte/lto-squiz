# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
"""Real localhost HTTPS tests; certificates and keys are generated temporarily."""
import base64
import http.server
import json
import os
from pathlib import Path
import ssl
import subprocess
import sys
import tempfile
import threading


def main():
    probe = sys.argv[1]
    supplied_cert = len(sys.argv) == 4
    openssl = None if supplied_cert else sys.argv[2]
    requests = []

    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_GET(self):
            requests.append((self.path, dict(self.headers), b""))
            tape = {"uuid": "12345678-1234-4000-8000-123456789abc", "manufacturer": "Test", "manufacturedate": "20241101"}
            data = {"success": True, "tapes": [tape]}
            if self.path == "/list":
                tape["cmid"] = "00ABC123"
                tape["ltogeneration"] = 6
                data["nextcursor"] = "next/+&="
            elif self.path == "/list?cursor=next%2F%2B%26%3D":
                tape.update(cmid="ABCD0012", uuid="22345678-1234-4000-8000-123456789abc", barcode="0001")
            elif self.path == "/empty":
                data["tapes"] = []
            elif self.path == "/nocmid":
                pass
            elif self.path == "/badcmid":
                tape["cmid"] = "XYZ12345"
            elif self.path == "/invalid":
                tape["uuid"] = "bad"
            elif self.path == "/denied":
                data["success"] = False
            elif self.path == "/duplicate":
                tape["cmid"] = "00ABC123"
                data["tapes"].append(tape)
            elif self.path == "/redirect":
                self.send_response(302)
                self.send_header("Location", "/list")
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            else:
                data = {}
            payload = json.dumps(data).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)

        def do_POST(self):
            body = self.rfile.read(int(self.headers["Content-Length"]))
            requests.append((self.path, dict(self.headers), body))
            parts = self.path.strip("/").split("/")
            status = int(parts[0])
            scenario = parts[1] if len(parts) > 1 else "normal"
            receipt = {"success": 200 <= status < 300, "outcome": "accepted" if status < 300 else "rejected",
                       "message": "Synthetic caf\u00e9 receipt", "notes": ["Synthetic note"]}
            if scenario == "rejected": receipt["success"] = False
            if scenario == "claimed": receipt["success"] = True
            if scenario == "badflag": receipt["success"] = "yes"
            if scenario == "badnotes": receipt["notes"] = [1]
            if scenario == "unknown": receipt["extension"] = {"ignored": True}
            if scenario == "control": receipt["message"] = "Safe\x1b[31m text\r\n"
            if scenario == "diagnostic": receipt = {"error": "invalid_report", "private": "private-value"}
            if scenario == "echo": receipt.update(message="test-user test-password", notes=["test-password"])
            payload = json.dumps(receipt).encode("utf-8")
            if scenario == "malformed": payload = b"<html>not JSON</html>"
            if scenario == "oversize": payload = b"x" * 65537
            if scenario == "empty" or status == 204: payload = b""
            self.send_response(status)
            if status == 302:
                self.send_header("Location", "/200")
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            try:
                self.wfile.write(payload)
            except OSError:
                pass  # A bounded-response client may close before the test body ends.

    with tempfile.TemporaryDirectory(prefix="lto-squiz-https-") as folder:
        cert, key = (Path(sys.argv[2]), Path(sys.argv[3])) if supplied_cert else (Path(folder)/"cert.pem", Path(folder)/"key.pem")
        if not supplied_cert:
            subprocess.run([openssl, "req", "-x509", "-nodes", "-newkey", "rsa:2048",
                            "-keyout", str(key), "-out", str(cert), "-days", "1",
                            "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost"],
                           check=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.minimum_version = ssl.TLSVersion.TLSv1_2
        context.load_cert_chain(cert, key)
        server.socket = context.wrap_socket(server.socket, server_side=True)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        env = dict(os.environ, NO_PROXY="localhost,127.0.0.1", no_proxy="localhost,127.0.0.1")

        def run(status, ca=str(cert), mode="normal"):
            url = f"https://localhost:{server.server_port}/{status}"
            result = subprocess.run([probe, url, ca, mode], env=env, capture_output=True,
                                    text=True, encoding="utf-8", check=True, timeout=20)
            return json.loads(result.stdout)

        try:
            listing = run("list", mode="inventory")
            assert listing["success"] and len(listing["tapes"]) == 2, listing
            assert listing["tapes"][0][1:] == ["00ABC123","Test","20241101","","6"] and listing["tapes"][1][-2:]==["0001",""]
            assert len(requests)==2
            for _, hdr, body in requests:
                assert hdr["Authorization"] == "Basic "+base64.b64encode(b"test-user:test-password").decode()
                assert "Idempotency-Key" not in hdr and not body
            assert run("empty",mode="inventory")=={"success":True,"tapes":[]}
            for path in ("invalid","nocmid","badcmid","denied","duplicate","redirect","missing"):
                before=len(requests)
                assert not run(path,mode="inventory")["success"] and len(requests)==before+1
            if "SQUIZ_TEST_CLI" in env:
                # A missing synthetic drive exercises post-scan lookup after cleanup
                # and verifies that the original scan exit code survives the lookup.
                config = Path(folder)/"test.yaml"
                for route in ("list", "empty", "denied", ""):
                    url = f"https://localhost:{server.server_port}/{route}" if route else ""
                    config.write_text(f"""version: 1
read_only: true
move_media: false
drives:
  - device: nonexistent-test-drive
http:
  unassigned_url: '{url}'
  user: test-user
  password_env: TEST_LIST_SECRET
  ca_bundle: '{cert.as_posix()}'
""", encoding="utf-8")
                    before = len(requests)
                    result = subprocess.run([env["SQUIZ_TEST_CLI"], "-c", str(config)], cwd=folder,
                                            env=dict(env, TEST_LIST_SECRET="test-password"),
                                            capture_output=True, text=True, timeout=15)
                    assert result.returncode == 1, result
                    assert len(requests)-before == (2 if route=="list" else int(bool(route)))
                    if route:
                        assert result.stderr.index("[error]") < result.stderr.index("Unassigned tapes HTTP status")
                    if route=="list":
                        lines = result.stdout.splitlines()
                        assert lines[0]=="Unassigned tapes: 2" and len(lines)==5, lines
                        assert all(field in lines[1] for field in ("CM-ID","Tape UUID","Manufacturer","Manufactured","LTO Generation","Barcode"))
                        generation = lines[1].index("LTO Generation")
                        barcode = lines[1].index("Barcode")
                        assert lines[3][generation:barcode] == "LTO-6".ljust(16)
                        assert lines[4][generation:barcode] == "-".ljust(16)
                        assert lines[3].startswith("00ABC123  ") and lines[4].startswith("ABCD0012  ")
                        assert lines[3].endswith("  -") and lines[4].endswith("  0001")
                        assert all("2024-11-01" in row and "Test" in row for row in lines[3:])
                        assert lines[1].index("Barcode")==lines[4].index("0001",36)
                    elif route=="empty":
                        assert result.stdout.strip()=="Unassigned tapes: 0"
                    else:
                        assert not result.stdout
                        assert ("lookup failed" in result.stderr)==bool(route)
            for status in (200, 204, 302, 401, 500):
                before = len(requests)
                result = run(status)
                assert result["status"] == status, result
                assert len(requests) == before+1, "Redirect followed or request retried"
                path, headers, body = requests[-1]
                headers = {k.lower(): v for k, v in headers.items()}
                assert path == f"/{status}"
                assert headers["content-type"] == "application/json"
                assert headers["accept"] == "application/json"
                assert headers["x-file-name"] == "01020304.squiz"
                assert headers["authorization"] == "Basic "+base64.b64encode(b"test-user:test-password").decode()
                document = json.loads(body.decode("utf-8"))
                assert document["metadata"]["scanner"] == "Synthetic caf\u00e9 reader"
                assert headers["idempotency-key"] == document["metadata"]["eventid"]
                assert document["tape"]["cm"]["chipid"] == "01020304"
                assert "creator" not in document
                assert b"test-password" not in body
            accepted = run(200)
            assert accepted["success"] and accepted["accepted"] and accepted["message"] == "Synthetic caf\u00e9 receipt"
            assert accepted["notes"] == ["Synthetic note"]
            assert run("200/unknown")["success"], "Unknown response fields should be tolerated"
            assert not run("200/rejected")["success"], "Logical rejection was accepted"
            assert not run(422)["success"], "HTTP rejection was accepted"
            assert not run("422/claimed")["success"], "HTTP error overruled by a success body"
            for scenario in ("badflag", "badnotes", "malformed", "empty", "oversize"):
                response = run("200/"+scenario)
                assert not response["success"] and response["error"], response
            diagnostic = run("422/diagnostic")
            assert not diagnostic["success"] and "invalid_report" in diagnostic["log"] and "private-value" not in diagnostic["log"]
            assert "not followed" in run(301)["log"]
            assert "test-password" not in run("200/echo")["log"] and "test-user" not in run("200/echo")["log"]
            logged = json.loads(accepted["log"].split("HTTP response ",1)[1])
            assert logged["success"] and logged["accepted"] and logged["status"] == 200
            assert logged["notes"] == accepted["notes"] and logged["message"] == accepted["message"]
            assert not run(204)["success"], "Missing JSON acknowledgement was accepted"
            clean = run("200/control")
            assert clean["success"] and "\x1b" not in clean["message"] and "\r" not in clean["message"]
            assert run(200, ca="-")["status"] == 0, "Untrusted certificate accepted"
            assert run(200, mode="cancel")["status"] == 0, "Cancellation ignored"
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=5)
    print("HTTPS POST, UTF-8, Basic auth, headers, redirect/no-retry, TLS and cancellation checks passed.")


if __name__ == "__main__":
    main()

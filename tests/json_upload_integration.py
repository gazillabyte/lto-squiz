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

#!/usr/bin/env python3
"""Runs a command while a real, empty Jellyfin server is up in a container.

    run.py DATA_DIR -- command...

The server listens on 127.0.0.1 only and is destroyed afterwards. Its address is
written to DATA_DIR/tmp/api-test.cfg. With JELLYPS3_APP=1, the application's settings
are prepared too; with JELLYPS3_APP=session it starts signed in. Accounts: tester / "pass \\"é word", and nopass without a password.
"""
import json
import os
import pathlib
import re
import subprocess
import sys
import time
import urllib.error
import urllib.request
import zlib

PASSWORD = 'pass "é\\ word'
root = pathlib.Path(__file__).resolve().parents[2]
data = pathlib.Path(sys.argv[1])
command = sys.argv[sys.argv.index("--") + 1:]
image = re.search(r"^JELLYFIN_IMAGE=(.+)$", (root / "scripts/versions.env").read_text(), re.M).group(1)


def podman(*args):
    return subprocess.run(["podman", *args], check=True, capture_output=True, text=True).stdout.strip()


box = podman("run", "-d", "--rm", "-p", "127.0.0.1::8096", "--tmpfs", "/config", "--tmpfs", "/cache", image)
try:
    base = "http://" + podman("port", box, "8096").splitlines()[0]

    def call(method, path, body=None, token=None):
        auth = 'MediaBrowser Client="setup", Device="setup", DeviceId="setup", Version="1"'
        if token:
            auth += f', Token="{token}"'
        r = urllib.request.Request(base + path, method=method,
                                   data=None if body is None else json.dumps(body).encode(),
                                   headers={"Content-Type": "application/json", "Authorization": auth})
        with urllib.request.urlopen(r, timeout=10) as f:
            text = f.read()
        return json.loads(text) if text else None

    for _ in range(120):
        try:
            call("GET", "/Startup/User")
            break
        except (OSError, ValueError):  # not listening, or still starting
            time.sleep(0.5)
    else:
        sys.exit("Jellyfin did not start:\n" + podman("logs", "--tail", "20", box))
    call("POST", "/Startup/User", {"Name": "tester", "Password": PASSWORD})
    call("POST", "/Startup/Complete")
    admin = call("POST", "/Users/AuthenticateByName", {"Username": "tester", "Pw": PASSWORD})["AccessToken"]
    call("POST", "/Users/New", {"Name": "nopass"}, admin)

    (data / "tmp").mkdir(parents=True, exist_ok=True)
    (data / "tmp/api-test.cfg").write_text(base)
    if os.environ.get("JELLYPS3_APP"):
        (data / "config").mkdir(exist_ok=True)
        (data / "config/session.cfg").unlink(missing_ok=True)
        settings = f"language=fr\nserver={base}\n".encode()
        (data / "config/settings.cfg").write_bytes(settings + b"#crc=%08x\n" % zlib.crc32(settings))
        if os.environ["JELLYPS3_APP"] == "session":
            me = call("GET", "/Users/Me", token=admin)
            text = f"server={base}\ntoken={admin}\nuser_id={me['Id']}\nuser_name=tester\n".encode()
            (data / "config/session.cfg").write_bytes(text + b"#crc=%08x\n" % zlib.crc32(text))
    status = subprocess.run(command).returncode
finally:
    subprocess.run(["podman", "kill", box], capture_output=True)
sys.exit(status)

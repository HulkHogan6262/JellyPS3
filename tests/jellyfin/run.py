#!/usr/bin/env python3
"""Runs a command while a real, empty Jellyfin server is up in a container.

    run.py DATA_DIR -- command...

The server listens on 127.0.0.1 only and is destroyed afterwards. Its address is
written to DATA_DIR/tmp/api-test.cfg. With JELLYPS3_APP=1, the application's settings
are prepared too; with JELLYPS3_APP=session it starts signed in. Three generated films of 20 s: "Direct"
(H.264, AAC at a low rate, which reaches the player long after the pictures) can be sent as it is, "Convert" (HEVC 10 bits, E-AC3 5.1) cannot, and "Short" has sound for its first 5 s only.
Accounts: tester / "pass \\"é word", and nopass without a password.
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


box = podman("run", "-d", "--rm", "-p", "127.0.0.1::8096", "--tmpfs", "/config", "--tmpfs", "/cache", "--tmpfs", "/media", image)
try:
    source = ["-v", "error", "-f", "lavfi", "-i", "testsrc2=size=1920x1080:rate=24,drawbox=x=iw/3:y=ih/3:w=iw/3:"
              "h=ih/3:color=white:t=fill:enable='lt(mod(t,1),0.08)'", "-f", "lavfi", "-i",
              "sine=frequency=440:beep_factor=4:sample_rate=48000", "-t", "20"]
    films = {"Direct": ["-pix_fmt", "yuv420p", "-c:v", "libx264", "-preset", "veryfast", "-level", "4.1",
                        "-refs", "4", "-b:v", "8M", "-c:a", "aac", "-ac", "2", "-b:a", "64k"],
             "Short": ["-pix_fmt", "yuv420p", "-c:v", "libx264", "-preset", "veryfast", "-level", "4.1",
                       "-refs", "4", "-b:v", "4M", "-af", "atrim=end=5", "-c:a", "aac", "-ac", "2"],
             "Convert": ["-pix_fmt", "yuv420p10le", "-c:v", "libx265", "-preset", "ultrafast", "-b:v", "6M",
                         "-c:a", "eac3", "-ac", "6"]}
    encoders = []
    for name, options in films.items():
        podman("exec", box, "mkdir", "-p", f"/media/{name} (2001)")
        encoders.append(subprocess.Popen(["podman", "exec", box, "/usr/lib/jellyfin-ffmpeg/ffmpeg", *source, *options,
                                          f"/media/{name} (2001)/{name} (2001).mkv"], stderr=subprocess.DEVNULL))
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
    if any(e.wait() for e in encoders):
        sys.exit("cannot generate the films")
    call("POST", "/Library/VirtualFolders?name=Films&collectionType=movies&refreshLibrary=true&paths=/media",
         {"LibraryOptions": {"EnableInternetProviders": False, "PathInfos": [{"Path": "/media"}],
                             # Or it finds real films with similar names on the Internet.
                             "TypeOptions": [{"Type": "Movie", "MetadataFetchers": [], "ImageFetchers": []}]}}, admin)
    for i in range(120):
        if i % 10 == 9:  # a request made during the scan of the first start is lost
            call("POST", "/Library/Refresh", token=admin)
        found = call("GET", "/Items?recursive=true&includeItemTypes=Movie&fields=MediaSources", token=admin)["Items"]
        if len(found) == len(films) and all(f.get("RunTimeTicks") for f in found):
            break
        time.sleep(0.5)
    else:
        sys.exit(f"the films were not found: {json.dumps(found)}\n" + podman("logs", "--tail", "60", box))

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
    os.environ["JELLYFIN_BOX"], os.environ["JELLYFIN_URL"], os.environ["JELLYFIN_TOKEN"] = box, base, admin
    status = subprocess.run(command).returncode
finally:
    subprocess.run(["podman", "kill", box], capture_output=True)
    if os.environ.get("JELLYPS3_APP"):  # or the next tests in this RPCS3 find the session
        for name in ("settings.cfg", "session.cfg"):
            (data / "config" / name).unlink(missing_ok=True)
sys.exit(status)

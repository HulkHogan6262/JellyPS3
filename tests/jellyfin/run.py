#!/usr/bin/env python3
"""Runs a command while a real, empty Jellyfin server is up in a container.

    run.py DATA_DIR -- command...

The server listens on 127.0.0.1 only and is destroyed afterwards. Its address is
written to DATA_DIR/tmp/api-test.cfg. With JELLYPS3_APP=1, the application's settings
are prepared too; with JELLYPS3_APP=session it starts signed in. A series of two seasons (3 + 1 episodes), and four generated films, "Long" (7 min, small) to resume and three of 20 s: "Direct"
(H.264 at 16 Mbit/s, AAC at a low rate, which reaches the player long after the pictures) can be sent as it is, "Convert" (HEVC 10 bits, E-AC3 5.1) cannot, and "Short" has sound for its first 5 s only,
and picture subtitles (PGS, then the same as DVDSUB) from 4 to 8 s and from 12 to 16 s.
Accounts: tester / "pass \\"é word", and nopass without a password.
"""
import json
import os
import pathlib
import re
import socket
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request
import zlib

from pgs import sup

PASSWORD = 'pass "é\\ word'
root = pathlib.Path(__file__).resolve().parents[2]
data = pathlib.Path(sys.argv[1])
command = sys.argv[sys.argv.index("--") + 1:]
image = re.search(r"^JELLYFIN_IMAGE=(.+)$", (root / "scripts/versions.env").read_text(), re.M).group(1)


class Relay:
    """Stands between the application and Jellyfin. A connection to `control` that sends "off" cuts everything
    and refuses what comes next, as a server that restarts; "on" brings it back, "slow"
    lets 8 Mbit/s through.
    It also answers for /MediaSegments/, which a server without a plugin leaves empty, from `segments`:
    {item: [(type, start, end)]}, in seconds."""

    def __init__(self, target):
        self.target, self.open, self.on = target, [], True
        self.lock = threading.Lock()
        self.segments = {}
        self.slow = False
        self.control = socket.create_server(("127.0.0.1", 0))
        self.server = socket.create_server(("127.0.0.1", 0))
        self.port = self.server.getsockname()[1]
        threading.Thread(target=self.listen, args=(self.server,), daemon=True).start()
        threading.Thread(target=self.obey, daemon=True).start()

    def listen(self, server):
        while True:
            try:
                client, _ = server.accept()
                upstream = socket.create_connection(self.target)
            except OSError:
                return
            with self.lock:
                self.open += [client, upstream]
            for a, b in ((client, upstream), (upstream, client)):
                threading.Thread(target=self.copy, args=(a, b), daemon=True).start()

    def copy(self, a, b):
        try:
            while piece := a.recv(65536):
                asked = re.match(rb"GET /MediaSegments/([0-9a-f]+)", piece)  # a request is one small piece
                if asked:
                    items = [{"Id": "0" * 32, "ItemId": asked[1].decode(), "Type": t, "StartTicks": int(s * 1e7), "EndTicks": int(e * 1e7)}
                             for t, s, e in self.segments.get(asked[1].decode(), [])]
                    body = json.dumps({"Items": items, "TotalRecordCount": len(items), "StartIndex": 0}).encode()
                    a.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: %d\r\n\r\n" % len(body) + body)
                    continue
                b.sendall(piece)
                if self.slow:
                    time.sleep(len(piece) / 1e6)
        except OSError:
            pass
        for s in (a, b):
            try:
                s.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    def obey(self):
        while True:
            c, _ = self.control.accept()
            word = c.recv(200).split()[1].strip(b"/")  # "GET /off HTTP/1.1"
            self.slow = word == b"slow"
            if word == b"off" and self.on:
                self.on = False
                self.server.shutdown(socket.SHUT_RDWR)  # wakes accept()
                self.server.close()
                with self.lock:
                    for s in self.open:
                        try:
                            s.shutdown(socket.SHUT_RDWR)
                        except OSError:
                            pass
                    self.open = []
            elif word == b"on" and not self.on:
                self.server = socket.create_server(("127.0.0.1", self.port))
                self.on = True
                threading.Thread(target=self.listen, args=(self.server,), daemon=True).start()
            c.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
            c.close()


def podman(*args):
    return subprocess.run(["podman", *args], check=True, capture_output=True, text=True).stdout.strip()


box = podman("run", "-d", "--rm", "-p", "127.0.0.1::8096", "--tmpfs", "/config", "--tmpfs", "/cache", "--tmpfs", "/media", image)
try:
    source = ["-v", "error", "-f", "lavfi", "-i", "testsrc2=size=1920x1080:rate=24,drawbox=x=iw/3:y=ih/3:w=iw/3:"
              "h=ih/3:color=white:t=fill:enable='lt(mod(t,1),0.08)'", "-f", "lavfi", "-i",
              "sine=frequency=440:beep_factor=4:sample_rate=48000", "-t", "20"]
    small = [a.replace("1920x1080", "640x360") for a in source]
    films = {"Direct": ["-pix_fmt", "yuv420p", "-c:v", "libx264", "-preset", "veryfast", "-level", "4.1",
                        "-refs", "4", "-b:v", "16M", "-c:a", "aac", "-ac", "2", "-b:a", "64k"],
             "Short": ["-pix_fmt", "yuv420p", "-c:v", "libx264", "-preset", "veryfast", "-level", "4.1",
                       "-refs", "4", "-b:v", "4M", "-af", "atrim=end=5", "-c:a", "aac", "-ac", "2"],
             "Convert": ["-pix_fmt", "yuv420p10le", "-c:v", "libx265", "-preset", "ultrafast", "-b:v", "6M",
                         "-c:a", "eac3", "-ac", "6"],
             "Long": ["-t", "420", "-vf", "scale=640:360", "-pix_fmt", "yuv420p", "-c:v", "libx264", "-preset", "ultrafast",
                      "-b:v", "300k", "-c:a", "aac", "-ac", "2", "-b:a", "64k"]}
    encoders = []
    for name, options in films.items():
        podman("exec", box, "mkdir", "-p", f"/media/films/{name} (2001)")
        encoders.append(subprocess.Popen(["podman", "exec", box, "/usr/lib/jellyfin-ffmpeg/ffmpeg", *(small if name == "Long" else source), *options,
                                          f"/media/films/{name} (2001)/{name} (2001).mkv"], stderr=subprocess.DEVNULL))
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
    # 600 x 150 at the bottom, orange: see api_picture_subtitles.
    subprocess.run(["podman", "exec", "-i", box, "sh", "-c", "cat > /tmp/picture.sup"], check=True,
                   input=sup([(4, 8), (12, 16)], (660, 850, 600, 150), (180, 200, 40)))
    # A poster for one film and for a series of one episode; more films to look at the interface.
    script = """set -e
        nfo() { printf '<?xml version="1.0" encoding="utf-8"?><movie><title>%s</title><year>2001</year><plot>%s</plot><genre>Drame</genre></movie>' "$2" "$3" > "$1"; }
        nfo "/media/films/Convert (2001)/Convert (2001).nfo" "Convert (2001)" "Résumé du film."
        printf '<movie><title>Short (2001)</title><year>1990</year><premiered>1990-05-01</premiered><rating>8.5</rating><genre>Comédie</genre></movie>' > "/media/films/Short (2001)/Short (2001).nfo"
        printf '<movie><title>Direct (2001)</title><year>2001</year><rating>4.5</rating><genre>Drame</genre></movie>' > "/media/films/Direct (2001)/Direct (2001).nfo"
        /usr/lib/jellyfin-ffmpeg/ffmpeg -v error -f lavfi -i "mandelbrot=s=1280x720" -frames:v 1 "/media/films/Direct (2001)/backdrop.jpg"
        poster() { /usr/lib/jellyfin-ffmpeg/ffmpeg -v error -f lavfi -i "gradients=s=600x900:c0=$2:c1=$3:x0=0:y0=0:x1=600:y1=900:n=2" -frames:v 1 "$1/poster.jpg"; }
        short="/media/films/Short (2001)/Short (2001).mkv"
        /usr/lib/jellyfin-ffmpeg/ffmpeg -v error -i "$short" -fix_sub_duration -itsoffset 4 -i /tmp/picture.sup -map 0 -map 1 -map 1 -c copy -c:s:1 dvdsub -metadata:s:s:0 language=fre -metadata:s:s:1 language=eng -disposition:s 0 /tmp/short.mkv
        mv /tmp/short.mkv "$short"
        poster "/media/films/Direct (2001)" red yellow
        mkdir -p "/media/shows/Serie/Season 01" "/media/shows/Serie/Season 02"
        for e in S01E01 S01E02 S01E03 S02E01; do ln "$short" "/media/shows/Serie/Season ${e:1:2}/Serie $e.mkv"; done
        poster /media/shows/Serie blue lime
        for d in "/media/films/Long (2001)" /media/shows/Serie; do
          /usr/lib/jellyfin-ffmpeg/ffmpeg -v error -f lavfi -i "testsrc2=s=1280x720" -frames:v 1 "$d/landscape.jpg"
        done
        # ffmpeg starts every file at zero, hence the offset of the subtitles above, whose first is at 4 s.
        # Long has two languages, and subtitles that tell the time.
        cues() { for i in $(seq 0 2 418); do printf '%d\\n00:%02d:%02d,000 --> 00:%02d:%02d,500\\n%s\\n\\n' $((i / 2 + 1)) $((i / 60)) $((i % 60)) $(((i + 1) / 60)) $(((i + 1) % 60)) "$1"; done; }
        cues "<i>Déjà</i> là, l'été & le cœur
deuxième ligne" > /tmp/fr.srt
        cues "Привет, как дела" > /tmp/ru.srt
        long="/media/films/Long (2001)/Long (2001).mkv"
        /usr/lib/jellyfin-ffmpeg/ffmpeg -v error -i "$long" -f lavfi -i sine=880:r=48000:d=420 -i /tmp/fr.srt -i /tmp/ru.srt -map 0:v -map 0:a -map 1 -map 2 -map 3 -c copy -c:a:1 aac -b:a:1 64k -c:s srt \\
          -metadata:s:a:0 language=eng -metadata:s:a:1 language=fre -metadata:s:s:0 language=fre -metadata:s:s:1 language=rus -disposition:s 0 /tmp/long.mkv
        mv /tmp/long.mkv "$long"
        for i in $(seq 10 $1); do
          d="/media/films/Film $i, un titre assez long (19$i)"; mkdir "$d"; ln "$short" "$d/Film $i, un titre assez long (19$i).mkv"
          poster "$d" 0x$(printf %02x $((i * 4)))40a0 0x20$(printf %02x $((255 - i * 4)))60
        done"""
    more = 60 if os.environ.get("JELLYPS3_APP") else 0
    podman("exec", box, "bash", "-c", script, "bash", str(more))
    expected = len(films) + 4 + max(0, more - 9)
    for name, kind, path in (("Films", "movies", "/media/films"), ("Series", "tvshows", "/media/shows")):
        call("POST", f"/Library/VirtualFolders?name={name}&collectionType={kind}&refreshLibrary=true&paths={path}",
         {"LibraryOptions": {"EnableInternetProviders": False, "EnableTrickplayImageExtraction": kind == "movies", "PathInfos": [{"Path": path}],
                             # Or it finds real films with similar names on the Internet.
                             "TypeOptions": [{"Type": t, "MetadataFetchers": [], "ImageFetchers": []}
                                             for t in ("Movie", "Series", "Season", "Episode")]}}, admin)
    for i in range(120):
        if i % 10 == 9:  # a request made during the scan of the first start is lost
            call("POST", "/Library/Refresh", token=admin)
        found = call("GET", "/Items?recursive=true&includeItemTypes=Movie,Episode&fields=MediaSources", token=admin)["Items"]
        if len(found) == expected and all(f.get("RunTimeTicks") for f in found):
            break
        time.sleep(0.5)
    else:
        sys.exit(f"the films were not found: {json.dumps(found)}\n" + podman("logs", "--tail", "60", box))

    # The small pictures shown while seeking, 10 s apart; the server makes them in a task of its own.
    settings = call("GET", "/System/Configuration", token=admin)
    settings["TrickplayOptions"].update(EnableKeyFrameOnlyExtraction=True, ProcessThreads=4, ProcessPriority="Normal")
    call("POST", "/System/Configuration", settings, admin)
    task = next(t["Id"] for t in call("GET", "/ScheduledTasks", token=admin) if "Trickplay" in t["Key"])
    call("POST", f"/ScheduledTasks/Running/{task}", token=admin)
    long = next(f["Id"] for f in found if f["Name"].startswith("Long"))
    for _ in range(120):
        if call("GET", f"/Items/{long}", token=admin).get("Trickplay"):
            break
        time.sleep(0.5)
    else:
        sys.exit("the server made no small pictures")

    (data / "tmp").mkdir(parents=True, exist_ok=True)
    (data / "tmp/api-test.cfg").write_text(base)
    host, port = base.removeprefix("http://").split(":")
    relay = Relay((host, int(port)))
    for f in found:
        if f["Type"] == "Episode" and f.get("ParentIndexNumber") == 1 and f.get("IndexNumber") == 1:
            relay.segments[f["Id"]] = [("Outro", 13, 20), ("Intro", 2, 9)]
        if f["Name"].startswith("Long"):
            relay.segments[f["Id"]] = [("Intro", 170, 230), ("Outro", 300, 418)]
    (data / "tmp/api-relay.cfg").write_text(f"{relay.port} {relay.control.getsockname()[1]}")
    os.environ["RELAY_CONTROL"] = f"http://127.0.0.1:{relay.control.getsockname()[1]}"
    if os.environ.get("JELLYPS3_APP"):
        (data / "config").mkdir(exist_ok=True)
        (data / "config/session.cfg").unlink(missing_ok=True)
        through = f"http://127.0.0.1:{relay.port}"  # so that a script can cut it, with RELAY_CONTROL
        settings = f"language=fr\nserver={through}\n".encode()
        (data / "config/settings.cfg").write_bytes(settings + b"#crc=%08x\n" % zlib.crc32(settings))
        me = call("GET", "/Users/Me", token=admin)
        if os.environ["JELLYPS3_APP"] == "session":
            text = f"server={through}\ntoken={admin}\nuser_id={me['Id']}\nuser_name=tester\n".encode()
            (data / "config/session.cfg").write_bytes(text + b"#crc=%08x\n" % zlib.crc32(text))
        # Something to resume, on the home page.
        for film, percent in (("Long", 40), ("Direct", 40), ("Convert", 75)):
            item = next(f for f in found if f["Name"].startswith(film))
            call("POST", f"/UserItems/{item['Id']}/UserData?userId={me['Id']}",
                 {"PlaybackPositionTicks": item["RunTimeTicks"] * percent // 100, "PlayedPercentage": percent}, admin)
        episode = call("GET", f"/Items?recursive=true&includeItemTypes=Episode&sortBy=SortName&limit=1&userId={me['Id']}", token=admin)["Items"][0]
        call("POST", f"/UserPlayedItems/{episode['Id']}?userId={me['Id']}", token=admin)  # there is a next one to watch
    if os.environ.get("TEST_PART"):
        (data / "tmp/tests.txt").write_text(os.environ["TEST_PART"])
    os.environ["JELLYFIN_BOX"], os.environ["JELLYFIN_URL"], os.environ["JELLYFIN_TOKEN"] = box, base, admin
    status = subprocess.run(command).returncode
finally:
    subprocess.run(["podman", "kill", box], capture_output=True)
    (data / "tmp/tests.txt").unlink(missing_ok=True)  # or the other tests run by halves
    if os.environ.get("JELLYPS3_APP"):  # or the next tests in this RPCS3 find the session
        for name in ("settings.cfg", "session.cfg"):
            (data / "config" / name).unlink(missing_ok=True)
sys.exit(status)

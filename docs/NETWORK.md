# Network and TLS

libcurl 8.24 (HTTP/1.1, unmodified sources) on mbedTLS 4.1 LTS, linked statically. The
firmware's own TLS library is not used: it stops at old protocol versions.

## Rules the client enforces

| Rule | Where |
|---|---|
| TLS 1.2 or 1.3 only | `http_client.cpp`; older versions do not exist in mbedTLS 4 |
| Chain, dates and host name always verified, no switch to turn it off | `http_client.cpp` |
| RSA keys of at least 2048 bits, SHA-2 signatures | mbedTLS profile set by curl |
| No random source, no HTTPS | `src/tls/mbedtls_platform.cpp` |
| Plain HTTP only if the user typed `http://` or chose an address shown as not encrypted, and only to a private address, checked on the real address after name resolution | `on_connected` |
| https never redirects to http; other protocols are not compiled in | `curl_config.h` |
| `Authorization` is dropped when a redirect changes host, port or scheme | curl, checked by a test |
| A request with a body never follows a redirect: it may hold a password | `perform` |
| Logs contain scheme, host and path, never the query | `url_for_log` |

Each one has a test in `tests/net` or `tests/test_utils.cpp`, run on the PC with sanitizers and
as a PS3 program in RPCS3.

"Private address" includes 100.64.0.0/10, used by NetBird and Tailscale.

## Finding local servers

`network/discovery` asks "Who is JellyfinServer?" to 255.255.255.255 on UDP port 7359, as Jellyfin's own
applications do, only while the first-launch screens are shown. Anyone on the local network can
answer, with any name: answers only fill a list that shows the address, nothing is contacted before
the user chooses, and the usual rules then apply. A server in a container without the host's network, or
on another subnet, does not hear the question: its address must be typed.

## What a server may send

A server, or whoever stands in the middle of plain HTTP, may send anything. Answers have a size limit, and then: at most
300,000 JSON values, 500 items in a list, 4000 bytes in a text, 40 passes in a JPEG. Sound is decoded one frame at a
time. A home page is kept on the disk only once it has been shown to fit in memory, or it would stop the program at
each start.

## Session

- The token goes only in the `Authorization` header, never in a URL, and only to the server that
  issued it. Entering another address signs out on the console.
- The password is sent once, never stored or logged, and the application's own buffers are
  overwritten after use. The system keyboard and curl may keep copies in memory that it cannot reach.
- `config/session.cfg` holds the token **in plain text**: the console offers no protected storage to
  homebrew. Anyone who can read the disk, by FTP for example, can use the account until the session
  is revoked. Sign out, or remove the device in Jellyfin's dashboard, before lending the console.
- Signing out always erases the token here. If the server cannot be reached it is not told, and the
  device stays listed in the dashboard.
- At start-up a refused token is erased; an unreachable server is not a reason to erase it.
- The Quick Connect secret is part of a query string, as the API requires; queries are never logged.
- Over `http://`, password and token cross the local network unencrypted.

## Orders from other devices

A WebSocket to `/socket`, over the same TLS rules as every request and with the token in the `Authorization` header, brings
what other devices ask for (`core/remote_link`, `jellyfin/remote`). It runs on the network thread without making it wait:
moved forward every 100 ms between actions, and from the stream's callback during a film. What the console accepts is
declared before each connection, because a server that restarts forgets it. A `KeepAlive` goes out before half of the
time set by the server has passed; a server silent for all of it is taken for dead. Connections are tried again after 2, 4, 8... 60 s.
An order can only start an item by its identifier (32 hexadecimal digits), act on the film being watched, or show a text.
Messages above 256 KB are skipped.

## Cipher order

ChaCha20-Poly1305 is offered first. On a real PS3 it decrypts 43.6 MB/s, against 1.7 MB/s for
AES-GCM with 128 or 256-bit keys: 25 times faster. A server that imposes AES limits the
console to about 14 Mbit/s, with the processor fully busy.
All of mbedTLS's ciphers remain offered, and a server may impose its own order.

## Certificates

`assets/certificates/cacert.pem` is Mozilla's list, as published by curl. It is installed as
`USRDIR/cacert.pem`. To update it, change `CACERT_DATE` and `CACERT_SHA256` in
`scripts/versions.env`, run `scripts/update-ca.sh`, and release a new package.

**Server with your own authority or a self-signed certificate:** copy the authority's
certificate (PEM) to `/dev_hdd0/game/JFPS30001/USRDIR/config/ca.pem`, by FTP for example, and restart
JellyPS3. The Network tab then shows "+ yours". The certificate must carry the name or
address you type in its subjectAltName.

**Wrong date:** certificates have dates, so a console whose clock was reset cannot connect. Before
December 2026 (the date of the list), JellyPS3 says so instead of blaming the server.

## Limits

- IPv4 only (see [FEASIBILITY.md](FEASIBILITY.md)).
- All requests run on one thread: mbedTLS is built without locks and PSL1GHT's
  `gethostbyname` uses static storage. Parallel transfers will use curl's multi interface on that thread.
- Name resolution cannot be interrupted; its duration is decided by the firmware.
- No compression, HTTP/2 or proxy.
- The proxy set in the console's network settings is ignored.

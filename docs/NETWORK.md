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
| Plain HTTP only if the user typed `http://`, and only to a private address, checked on the real address after name resolution | `on_connected` |
| https never redirects to http; other protocols are not compiled in | `curl_config.h` |
| `Authorization` is dropped when a redirect changes host, port or scheme | curl, checked by a test |
| A request with a body never follows a redirect: it may hold a password | `perform` |
| Logs contain scheme, host and path, never the query | `url_for_log` |

Each one has a test in `tests/net` or `tests/test_utils.cpp`, run on the PC with sanitizers and
as a PS3 program in RPCS3.

"Private address" includes 100.64.0.0/10, used by NetBird and Tailscale.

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

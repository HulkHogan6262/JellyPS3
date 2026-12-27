# Architecture

```
platform/ps3/main.cpp      platform/desktop/main.cpp
        |  PadState, time          |
        v                          v
              core/App  ----> DrawList ----> RsxRenderer | SoftRenderer
              |   |  \-> ui/Browser (home, libraries, series, film page, search)
              |   |  \-> ui/Setup (first launch, sign-in)
     Config <-+   |   +-> Input
                  v
              JobQueue (disk thread)    -> storage, settings, log
              JobQueue (network thread) -> Online -> JellyfinApi -> HttpClient -> curl -> mbedTLS
```

- **`platform/platform.h`** is the only door to the system for portable code. Code outside
  `src/platform/ps3` never includes a PSL1GHT header.
- **One frame:** read the pad, `App::update`, `App::draw` fills a `DrawList`, the renderer
  submits it, `flip` waits for vsync.
- **Rendering:** layout space is always 1280x720. Everything is a textured quad from one
  atlas (glyphs, a white patch, a disc for round corners), so a frame is one draw call.
  Glyphs are rasterised at start-up at the exact output size.
- **Threads:** the main thread never waits for the disk after start-up. Jobs run in order on
  `JobQueue`; its capacity is fixed and `push` fails when it is full.
- **Network:** see [NETWORK.md](NETWORK.md). The client lives and dies on the network thread. At exit a
  flag cancels the request in progress.
- **`Online`** owns that thread and the session. It runs one action at a time; the interface reads
  an `OnlineState` snapshot, copied under a lock once per frame. `JellyfinApi` is blocking and stateless.
- **Video:** `VideoDecoder` (platform) takes access units cut by `h264_access_unit` and writes YUV 4:2:0
  pictures into buffers supplied by a `VideoOutput`, on the decoder's own thread.
- **Playback:** `Player` reads and decodes on its thread: `TsDemuxer` -> `VideoDecoder` -> `FrameQueue`
  (8 pictures in video memory, 25 MB). The main thread asks for the picture due at each refresh; a full
  queue makes the decoder wait. A replaced picture stays untouched for two refreshes, because the RSX
  may still be reading it. `video.fcg` converts to RGB (BT.709, studio levels only for now).
- **Sound:** the player's thread decodes to 48 kHz stereo into `AudioQueue` (2 s). `AudioOutput`, on a
  high-priority thread, takes 256 samples every 5.3 ms. The queue is the clock of the playback: it says
  what is being heard, and stands still if sound is missing. Without sound, the system clock is used.
- **Interface:** `Browser` holds a stack of screens. The one on top says what it lacks (`needs`), and
  one `MediaQuery` at a time goes to `Online`; the answer comes back as a `MediaPage`, given to the screen
  that asked for it. Opening or closing a screen cancels the request in progress. It draws and decides;
  playing, typing and settings are wishes it returns to `App`.
- **First launch:** `Setup` stands in for `Browser` while nobody is signed in: language, server, account. Like
  it, it returns wishes to `App`; it starts `Online` actions itself, one at a time, and leaves a screen only
  on their result. `Online::discover` finds local servers and is cancelled by the next action.
- **Weight of a film:** the server sends pictures as they are when they are under the rate that is asked for, and
  converts to that same rate otherwise. The rate is therefore only raised above 10 Mbit/s for a film whose
  details say that it needs no conversion. Two waits, or one picture in twenty dropped, lower it for that film.
- **Segments and next episode:** `/MediaSegments` and the next episode are asked for on the connection of the
  reports, after the first picture, so that they never delay a start. Skipping is a seek. `App::Film` holds
  what is offered; the countdown follows the film, so a pause stops it too.
- **Server away:** a film that had started is asked for again from its place, after 0, 2, 4... 10 s, for five
  minutes; three refusals by a server that does answer end it. A 401 is confirmed with `/Users/Me` before the
  session is forgotten, since a proxy or one refused item must not sign anyone out.
- **Large libraries:** the server gives the total, and items come by pages of 100 around the selection.
  Six pages at most stay in memory, whatever the size of the library.
- **Home page:** up to 8 libraries of recent additions, each its own request. The raw answers are kept in
  `cache/metadata/home.json`, for the user and server named on its first line, and shown at start-up.
- **Scrolling areas** are cut by `DrawList::clip`, on the CPU: the frame remains one vertex buffer.
- **Images:** `ImageLoader`, on its own thread, takes them from video memory (39 MB: 96 posters, 24 wide
  pictures, 4 large posters, 3 backgrounds; each size has its own room), else
  from `DiskCache`, else from the server through the network thread. The interface asks for what it
  shows at each frame and never waits. User actions interrupt a poster being received. An image drawn
  in the last three frames is never overwritten: the RSX may still be reading it.
- **No image cache in main memory:** decoded images live in video memory, which is the larger of the
  two, and reading a 20 KB file again costs less than decoding it.
- **Small pictures while seeking:** the server puts a hundred in one JPEG of 3200 x 1800. The network thread fetches it
  beside the film (`Online::poll_sheets`), and `Sheets` decodes it on a thread of a lower priority than all the others,
  since that takes the console a while. Two sheets stay decoded in video memory (61 MB), and `DrawList::image_part` draws
  one picture out of them. The sheet of the place being watched is prepared in advance.
- **Favourites and watched:** `Browser::mark` changes what is on screen at once and queues a `MediaQuery::kMark`, sent
  before any other request. A refusal undoes it. The home page is then asked again.
- **Disk cache:** one file per image, named after the item and its image tag, with a checksum. Files are
  not flushed one by one; the directory, not the index, says what exists. The index only keeps the order of use.
- **Two threads per playback:** one reads the stream and decodes the sound up to 2 s ahead, the other
  decodes the pictures from `UnitQueue`. With a single one, sound that comes after its pictures in the
  stream (up to 19 pictures later was measured) could not be reached while the picture queue was full.
- **Mix to stereo:** on the console. The server doubles the volume when it mixes 5.1 down, which clips.
- **Seeking:** a new stream is asked from the new place (`startTimeTicks`). When the server copies the
  pictures it can only start at the key picture before, up to several seconds early; with
  `copyTimestamps` the time stamps tell where (film time plus 1.4 s, ffmpeg's constant). The player
  decodes what comes before the place asked without showing it.
- **Subtitles:** text ones are fetched whole by `HttpClient::start/poll`, moved forward from the stream's
  callback like the reports, and drawn by `App`. A failed request is repeated, as a proxy may give up before
  the server has read the film. The others are burnt in by the server (`subtitleMethod=Encode`).
- **Position reports:** sent by the network thread from the stream's own callback, on a second
  connection, since no other thread may use mbedTLS. Three seconds at most, less than what is buffered.
- **Playback from the server:** the network thread writes to `ByteQueue` (16 MB), the player's thread
  reads from it. A full queue slows the download down. The network thread does nothing else meanwhile.
  To stop: cancel the queue first, as both threads may be waiting on it.
- **Remote control:** `RemoteLink` (network thread) turns the server's messages into `RemoteCommand`s, which `App::obey`
  takes once per frame. An order does what the matching button does. A film chosen elsewhere is known by its identifier
  only: its name and length come with the tracks, from the details that `run_play` asks for anyway.
- **Text input:** `App` asks through `take_text_request`; the platform shows its keyboard and answers
  with `text_entered`.
- **Data shared with jobs:** `StorageReport` belongs to the job until `storage_state_` says it is
  done; settings are serialised by the main thread and handed over as a string.

## Decisions

| Decision | Reason |
|---|---|
| C++14, no exceptions or RTTI | Supported by both compilers in use (ppu-gcc 7.2 and 13.2); smaller binary |
| GPL-3.0-or-later | Allows FFmpeg in any configuration and code from Movian |
| Fonts embedded in the executable | Titles need glyphs at any time, and errors must be displayable without the disk |
| `A8R8G8B8` render target | RPCS3 misorders blending inside a draw call with `X8R8G8B8` |
| Same curl and mbedTLS on the PC as on the PS3 | Network tests under sanitizers exercise the code that ships |
| cJSON, nesting limited to 64 | One small C file; the network thread has a 256 KB stack |
| Session apart from the settings | Deleting it signs out; settings can be shared without a secret |
| FFmpeg for sound | One library for AAC, AC3, MP3, FLAC, and later for MKV and MP4; builds with both compilers |
| Text settings file with a CRC | Readable, and damage is detected instead of half applied |
| Software renderer on desktop | Reference picture for the RSX output, no GPU needed for screenshots |

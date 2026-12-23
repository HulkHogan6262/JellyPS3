// What the server's libraries are made of, as the interface shows it.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

enum ImageKind { kImagePoster, kImageStill, kImageLarge, kImageBackdrop, kImageKinds };

enum ImageOrigin { kSourcePrimary, kSourceBackdrop, kSourceThumb };

struct ImageRef {
  std::string item, tag;  // the tag changes with the image: a cached file never gets old
  ImageKind kind = kImagePoster;
  ImageOrigin source = kSourcePrimary;
  ImageRef() {}
  ImageRef(const std::string& i, const std::string& t, ImageKind k = kImagePoster, ImageOrigin s = kSourcePrimary)
      : item(i), tag(t), kind(k), source(s) {}
  ImageRef as(ImageKind k) const { return ImageRef(item, tag, k, source); }  // same picture, another size
  bool valid() const { return !item.empty() && !tag.empty(); }
  bool operator==(const ImageRef& o) const { return kind == o.kind && item == o.item && tag == o.tag; }
};

enum MediaType { kMediaOther, kMediaLibrary, kMediaMovie, kMediaSeries, kMediaSeason, kMediaEpisode, kMediaVideo, kMediaFolder };

struct Track {
  int index;          // in the file, as the server counts
  std::string title;
  bool text;          // subtitles the console can draw; the others are pictures
};

struct MediaItem {
  MediaType type = kMediaOther;
  std::string id, name;
  std::string collection;              // of a library: "movies", "tvshows"... empty: mixed
  std::string series, series_id;       // of a season or an episode
  int number = -1, season = -1;
  int year = 0;
  uint32_t seconds = 0, position = 0;  // length, and where another client stopped
  bool played = false;
  int unplayed = 0;                    // episodes left, of a series or a season
  ImageRef poster, still, backdrop;    // an episode's poster is the one of its series
  ImageRef wide;                       // 16:9, for the home page; may be missing
  // Only in the answer to details(), except the first one, which episodes have too.
  std::string overview;
  std::string rating, age, genres, video, audio;
  std::vector<Track> audios, subtitles;
  int audio_index = -1, subtitle_index = -1;  // the server's choice for this user; -1: none
  bool direct = false;                        // the console decodes the pictures as they are, if they are not too heavy:
  uint32_t rate = 0;                          // bits per second, 0: unknown

  bool playable() const { return type == kMediaMovie || type == kMediaEpisode || type == kMediaVideo; }
};

// A part of a film that can be skipped, as found by a plugin of the server such as Intro Skipper.
struct Segment {
  enum Type { kIntro, kRecap, kCommercial, kPreview, kOutro } type;
  uint32_t start, end;  // ms
};

// One list of the server.
struct MediaList {
  enum Kind { kViews, kResume, kNextUp, kLatest, kLibrary, kSearch, kSeasons, kEpisodes } kind;
  std::string id;     // library, folder or series
  std::string extra;  // kLibrary: its collection type; kSearch: the text; kEpisodes: the season
  int start, limit;
  MediaList(Kind k, const std::string& i = "", const std::string& e = "", int s = 0, int l = 100)
      : kind(k), id(i), extra(e), start(s), limit(l) {}
};

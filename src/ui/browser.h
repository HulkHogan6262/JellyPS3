// The server's content on screen: home, libraries, series, film page, search.
// Screens are stacked; the one on top says what it needs and Online fetches it,
// one request at a time.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "cache/image_loader.h"
#include "core/online.h"
#include "renderer/draw_list.h"
#include "ui/i18n.h"

class Browser {
 public:
  enum Wish { kNothing, kPlay, kSearch, kSettings };  // what only the application can do

  Browser() { reset(); }
  void reset();  // another server or user
  Wish update(uint32_t hit, uint32_t nav, const OnlineState& net, Online* online);
  void search(const std::string& text);
  const std::string& play_id() const { return play_id_; }
  const std::string& play_name() const { return play_name_; }
  uint32_t play_start() const { return play_start_; }    // seconds
  uint32_t play_length() const { return play_length_; }  // 0: unknown
  void play_next(const MediaItem& item);  // after the one that was playing
  // Another device chose it. Only known by its identifier, until the server's answer.
  void play_remote(const std::string& id, uint32_t start);
  void play_known(const MediaItem& item);
  // The playback stopped there: shown at once, then asked again to the server.
  void watched(uint32_t position);

  struct Context {
    Language lang;
    const OnlineState* net;
    ImageLoader* images;
    std::string error;  // a playback that went wrong
    bool can_play, can_type;
    std::string (*error_text)(Language, const ApiResult&);
  };
  void draw(DrawList* l, const Context& c);

  int depth() const { return int(stack_.size()); }
  MediaQuery::Kind kind() const { return stack_.back().query.kind; }
  bool failed() const { return stack_.back().failed; }
  bool ready() const { return stack_.back().loaded; }
  // For tests.
  const MediaItem* current() const { return selected(stack_.back()); }
  const MediaList& list() const { return stack_.back().query.list; }
  int total() const { return stack_.back().total; }
  bool genres_known() const { return stack_.back().genres_known; }
  bool telling() const { return !marks_.empty(); }
  bool refused() const { return !mark_error_.ok(); }
  bool has_shelf(MediaList::Kind kind) const {
    for (const Shelf& s : stack_.front().shelves)
      if (s.kind == kind) return true;
    return false;
  }

  static const int kPage = 100;  // items per request

 private:
  struct Screen {
    MediaQuery query;
    std::string title;
    bool loaded = false, failed = false;
    bool stale = false;  // shown, but to be asked again
    ApiResult result;
    std::vector<Shelf> shelves;  // home; the first one is the libraries
    std::vector<int> columns;    // home: selected item of each shelf
    std::vector<float> scroll_x;
    int row = 0;
    // A library or a season. Only the pages around the selection stay in memory.
    std::map<int, std::vector<MediaItem>> pages;
    int total = -1, selected = 0;  // -1: not known yet
    MediaItem item;                // series, details
    std::vector<MediaItem> seasons;
    int season = 0;
    std::string season_id;  // the one to open on
    float scroll_y = 0, scroll_season = 0;
    // How a library is sorted: the panel, and what it proposes.
    bool choosing = false, genres_known = false;
    int choice = 1;
    std::vector<MediaItem> genres;

    const MediaItem* at(int index) const;
  };
  Screen& top() { return stack_.back(); }
  void push(const MediaQuery& query, const std::string& title, Online* online);
  void pop(Online* online);
  void open(const MediaItem& item, Online* online);
  void play(const MediaItem& item, bool from_start);
  void receive(MediaPage* page);
  static MediaList list_of(const Screen& s);
  static bool paged(const Screen& s) { return s.query.kind == MediaQuery::kList || s.query.kind == MediaQuery::kSeries; }
  static bool needs(const Screen& s, MediaQuery* query);
  static const MediaItem* selected(const Screen& s);
  void choose_season(int index);
  // Shown at once, told to the server as soon as the network is free, undone if it refuses.
  void mark(const MediaItem& item, JellyfinApi::Mark what, bool on);
  void show_mark(const std::string& id, JellyfinApi::Mark what, bool on);
  static bool sortable(const Screen& s) { return s.query.kind == MediaQuery::kList && s.query.list.kind == MediaList::kLibrary; }
  struct Choice {
    enum Kind { kTitle, kSort, kUnwatched, kFavorites, kGenre } kind;
    int value;  // MediaList::Sort, or place in `genres`, -1: all
    StringId text;
  };
  static std::vector<Choice> choices(const Screen& s);
  void update_choices(uint32_t hit, uint32_t nav, Online* online);
  void draw_choices(DrawList* l);
  std::string choices_text(const Screen& s) const;
  void reload();

  const char* t(StringId id) const { return tr(c_->lang, id); }
  std::string name_of(const MediaItem& i) const;    // "Series • S1 E2 • Title"
  std::string detail_of(const MediaItem& i) const;  // "2001 • 1 h 52"
  std::string number_of(const MediaItem& i) const;
  std::string shelf_title(const Shelf& s) const;
  void approach(float* value, float target) const;
  void draw_home(DrawList* l);
  void draw_grid(DrawList* l);
  void draw_series(DrawList* l);
  void draw_details(DrawList* l);
  void draw_status(DrawList* l, float x, float y);  // loading, error, nothing
  void draw_error(DrawList* l);
  void draw_caption(DrawList* l, const MediaItem& i, float x, float y, float w, bool focused);
  void draw_backdrop(DrawList* l, const MediaItem& i, float width, float alpha);
  void draw_card(DrawList* l, const MediaItem* i, float x, float y, float w, float h, bool focused);
  void draw_favorite(DrawList* l, const MediaItem& i, float x, float y);
  void draw_marks(DrawList* l, const MediaItem& i, float x, float y, float w, float h);
  void draw_name(DrawList* l, const std::string& s, float x, float y, float w, int lines);

  std::vector<Screen> stack_;
  MediaQuery asked_;  // running; kNone when nothing is
  std::string pending_search_;
  std::vector<MediaQuery> marks_;  // not known to the server yet
  ApiResult mark_error_;           // shown until the next button
  std::map<std::string, MediaList> sorted_;  // by library, until the application is left
  std::string play_id_, play_name_;
  uint32_t play_start_ = 0, play_length_ = 0;
  uint64_t failed_us_ = 0;    // when the screen on top failed
  bool unsupported_ = false;  // what the user tried to open
  const Context* c_ = nullptr;  // during draw()
  uint64_t last_us_ = 0;
  float dt_ = 0;
  std::string backdrop_;
  uint64_t backdrop_since_ = 0, backdrop_shown_ = 0;
};

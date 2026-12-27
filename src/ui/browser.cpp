#include "ui/browser.h"

#include <algorithm>
#include <cmath>

#include "core/version.h"
#include "input/input.h"
#include "platform/platform.h"
#include "ui/theme.h"
#include "utils/text.h"

namespace {
const char kDot[] = "  \xE2\x80\xA2  ";
const size_t kMaxPages = 6, kMaxDepth = 12;
const float kBottomY = 636;  // the content stops here, above the hints

// Posters are 2:3, like their images.
const int kColumns = 8;
const float kPosterW = 122, kPosterH = 183, kStepY = 198, kGridY = 146;
const float kStepX = (kLayoutW - 2 * kMarginX - kPosterW) / (kColumns - 1);

const float kWideW = 256, kWideH = 144, kShelfTitle = 36, kShelfGap = 16, kShelvesY = 202, kCaptionH = 58;

const float kListX = 352, kEpisodeStep = 114, kEpisodesY = 168, kStillW = 160, kStillH = 90;

bool is_wide(const Shelf& s) { return s.kind != MediaList::kLatest && s.kind != MediaList::kFavorites; }
// A library's picture carries its name.
bool has_caption(const Shelf& s) { return s.kind == MediaList::kResume || s.kind == MediaList::kNextUp; }
float shelf_height(const Shelf& s) {
  return kShelfTitle + (is_wide(s) ? kWideH : kPosterH) + (has_caption(s) ? kCaptionH : 0) + kShelfGap;
}

// Music, books, photos and live television have no player here.
bool is_supported(const MediaItem& library) {
  const std::string& c = library.collection;
  return c.empty() || c == "movies" || c == "tvshows" || c == "homevideos" || c == "musicvideos" || c == "boxsets";
}

std::string duration(uint32_t seconds) {
  const unsigned m = (seconds + 30) / 60;
  if (m >= 60) return format("%u h %02u", m / 60, m % 60);
  return m ? format("%u min", m) : format("%u s", unsigned(seconds));
}

Color background_at(float y) {
  const float k = y / kLayoutH;
  const Color c = {kTop.r + (kBottom.r - kTop.r) * k, kTop.g + (kBottom.g - kTop.g) * k, kTop.b + (kBottom.b - kTop.b) * k, 1};
  return c;
}

const StringId kSortNames[MediaList::kSorts] = {kStrSortName, kStrSortAdded, kStrSortRating, kStrSortRelease, kStrSortRandom};

int clamp(int v, int low, int high) { return v < low ? low : v > high ? high : v; }
}  // namespace

const MediaItem* Browser::Screen::at(int index) const {
  const auto p = pages.find(index / kPage);
  if (index < 0 || p == pages.end() || size_t(index % kPage) >= p->second.size()) return nullptr;
  return &p->second[index % kPage];
}

void Browser::reset() {
  stack_.assign(1, Screen());
  stack_[0].query.kind = MediaQuery::kHome;
  asked_ = MediaQuery();
  pending_search_.clear();
  marks_.clear();
  mark_error_ = ApiResult();
  sorted_.clear();
  unsupported_ = false;
}

void Browser::push(const MediaQuery& query, const std::string& title, Online* online) {
  if (stack_.size() >= kMaxDepth) stack_.erase(stack_.begin() + 1);
  Screen s;
  s.query = query;
  s.title = title;
  stack_.push_back(s);
  // What an earlier screen was loading waits for its return.
  if (asked_.kind != MediaQuery::kNone) online->cancel();
}

void Browser::pop(Online* online) {
  if (stack_.size() < 2) return;
  stack_.pop_back();
  if (asked_.kind != MediaQuery::kNone) online->cancel();
}

void Browser::search(const std::string& text) {
  pending_search_ = text;
  // Trimmed: the console's keyboard can add a space.
  while (!pending_search_.empty() && pending_search_.back() == ' ') pending_search_.erase(pending_search_.size() - 1);
}

void Browser::open(const MediaItem& i, Online* online) {
  MediaQuery q;
  std::string title = i.name;
  unsupported_ = false;
  if (i.type == kMediaLibrary || i.type == kMediaFolder) {
    q.kind = MediaQuery::kList;
    q.list = MediaList(MediaList::kLibrary, i.id, i.type == kMediaFolder ? "folder" : i.collection, 0, kPage);
    const auto known = sorted_.find(i.id);
    if (known != sorted_.end()) q.list = known->second;
  } else if (i.type == kMediaSeries || (i.type == kMediaSeason && !i.series_id.empty())) {
    q.kind = MediaQuery::kSeries;
    q.id = i.type == kMediaSeries ? i.id : i.series_id;
    if (i.type == kMediaSeason) title = i.series;
  } else if (i.playable()) {
    q.kind = MediaQuery::kDetails;
    q.id = i.id;
  } else {
    unsupported_ = true;
    return;
  }
  const MediaItem item = i;  // push() may move it
  push(q, title, online);
  if (item.type == kMediaSeason) top().season_id = item.id;
  else top().item = item;  // shown while the rest arrives
}

void Browser::show_mark(const std::string& id, JellyfinApi::Mark what, bool on) {
  const auto update = [&](MediaItem* i) {
    if (i->id != id) return;
    if (what == JellyfinApi::kFavorite) i->favorite = on;
    else i->played = on, i->position = 0;  // as the server does
  };
  for (Screen& s : stack_) {
    update(&s.item);
    for (Shelf& shelf : s.shelves)
      for (MediaItem& i : shelf.items) update(&i);
    for (auto& page : s.pages)
      for (MediaItem& i : page.second) update(&i);
  }
}

void Browser::mark(const MediaItem& item, JellyfinApi::Mark what, bool on) {
  if (item.id.empty()) return;
  MediaQuery q;
  q.kind = MediaQuery::kMark;
  q.id = item.id;
  q.mark = what;
  q.on = on;
  // Only the last word counts, but the one being told must be heard to its end.
  for (size_t i = marks_.size(); i-- > 0;)
    if (marks_[i].id == q.id && marks_[i].mark == what && !(marks_[i] == asked_)) marks_.erase(marks_.begin() + i);
  marks_.push_back(q);
  show_mark(q.id, what, on);  // `item` may be one of those it changes
}

void Browser::play(const MediaItem& i, bool from_start) {
  // Told after the playback, it would forget where that one stopped.
  for (size_t k = marks_.size(); k-- > 0;)
    if (marks_[k].id == i.id && marks_[k].mark == JellyfinApi::kWatched) marks_.erase(marks_.begin() + k);
  play_start_ = from_start ? 0 : i.position;
  play_length_ = i.seconds;
  play_id_ = i.id;
  play_name_ = i.type == kMediaEpisode && !i.series.empty() ? i.series + kDot + i.name : i.name;
}

void Browser::play_next(const MediaItem& item) {
  Screen& s = top();
  if (s.query.kind == MediaQuery::kDetails && s.query.id == play_id_) {  // its page follows
    s.query.id = item.id;
    s.item = item;
    s.title = item.name;
    s.stale = true;
  }
  play(item, false);
}

void Browser::play_remote(const std::string& id, uint32_t start) {
  play_id_ = id;
  play_name_.clear();
  play_start_ = start;
  play_length_ = 0;
}

void Browser::play_known(const MediaItem& item) {
  if (item.id != play_id_) return;
  const uint32_t start = play_start_;
  play(item, true);
  play_start_ = start;
}

void Browser::watched(uint32_t position) {
  const auto update = [&](MediaItem* i) {
    if (i->id != play_id_ || !play_length_) return;
    // The limits of a Jellyfin server left at its defaults; its own answer follows.
    const bool all = uint64_t(position) * 100 >= uint64_t(play_length_) * 90;
    if (all) i->played = true;
    i->position = all || play_length_ < 300 || uint64_t(position) * 100 < uint64_t(play_length_) * 5 ? 0 : position;
  };
  for (Screen& s : stack_) {
    update(&s.item);
    for (Shelf& shelf : s.shelves)
      for (MediaItem& i : shelf.items) update(&i);
    for (auto& page : s.pages)
      for (MediaItem& i : page.second) update(&i);
    if (s.query.kind != MediaQuery::kList) s.stale = true;
  }
}

MediaList Browser::list_of(const Screen& s) {
  if (s.query.kind != MediaQuery::kSeries) return s.query.list;
  return MediaList(MediaList::kEpisodes, s.query.id, s.seasons.empty() ? "" : s.seasons[s.season].id, 0, kPage);
}

// What is missing on this screen, the most urgent first.
bool Browser::needs(const Screen& s, MediaQuery* q) {
  if (s.failed) return false;
  if (s.query.kind != MediaQuery::kList && (!s.loaded || s.stale)) {
    *q = s.query;
    return true;
  }
  if (!paged(s) || (s.query.kind == MediaQuery::kSeries && s.seasons.empty())) return false;
  const int around[] = {s.selected, s.selected + 3 * kColumns, s.selected - 2 * kColumns};
  for (int i : around) {
    if (i < 0 || (s.total >= 0 && i >= s.total) || s.pages.count(i / kPage)) continue;
    q->kind = MediaQuery::kList;
    q->list = list_of(s);
    q->list.start = i / kPage * kPage;
    return true;
  }
  // Also to name the genre of a library that was left sorted.
  if ((s.choosing || !s.query.list.genre.empty()) && !s.genres_known && (s.query.list.extra == "movies" || s.query.list.extra == "tvshows")) {
    q->kind = MediaQuery::kList;
    q->list = MediaList(MediaList::kGenres, s.query.list.id, s.query.list.extra, 0, 300);
    return true;
  }
  return false;
}

void Browser::receive(MediaPage* p) {
  if (!p->kept) asked_ = MediaQuery();
  if (p->result.error == kApiHttp && p->result.http == kHttpCancelled) return;  // asked again when needed
  if (p->query.kind == MediaQuery::kMark) {
    for (size_t i = 0; i < marks_.size(); i++)
      if (marks_[i] == p->query) {
        marks_.erase(marks_.begin() + i);
        break;
      }
    if (!p->result.ok()) {
      mark_error_ = p->result;
      show_mark(p->query.id, p->query.mark, !p->query.on);
    }
    for (Screen& s : stack_)
      if (s.query.kind != MediaQuery::kList) s.stale = true;  // the shelves and the numbers of episodes left change too
    return;
  }
  if (p->query.kind == MediaQuery::kList && p->query.list.kind == MediaList::kGenres) {
    for (Screen& s : stack_)
      if (sortable(s) && s.query.list.id == p->query.list.id) {
        s.genres_known = true;
        s.genres = p->items;  // none if it failed: the rest of the panel does without
      }
    return;
  }
  for (Screen& s : stack_) {
    if (s.query.kind != MediaQuery::kList && s.query == p->query) {
      if (p->kept && !s.shelves.empty()) return;  // older than what is shown
      s.failed = !p->result.ok();
      s.result = p->result;
      if (!p->kept) s.stale = false;
      if (s.failed) return;
      s.loaded = !p->kept;
      s.item = p->item;
      if (s.query.kind == MediaQuery::kHome) {
        Shelf libraries = {MediaList::kViews, "", {}};
        for (const MediaItem& i : p->items)
          if (is_supported(i)) libraries.items.push_back(i);
        s.shelves.swap(p->shelves);
        s.shelves.insert(s.shelves.begin(), libraries);
        s.columns.resize(s.shelves.size());
        s.scroll_x.resize(s.shelves.size());
        for (size_t i = 0; i < s.shelves.size(); i++) s.columns[i] = clamp(s.columns[i], 0, std::max(0, int(s.shelves[i].items.size()) - 1));
        s.row = clamp(s.row, 0, int(s.shelves.size()) - 1);
      } else if (s.query.kind == MediaQuery::kSeries) {
        s.title = s.item.name;
        s.seasons.swap(p->items);
        s.season = -1;
        // The season asked for, else the first with something left to watch, specials aside.
        for (size_t i = 0; i < s.seasons.size() && s.season < 0; i++)
          if (s.seasons[i].id == s.season_id) s.season = int(i);
        for (size_t i = 0; i < s.seasons.size() && s.season < 0; i++)
          if (s.seasons[i].number != 0 && s.seasons[i].unplayed) s.season = int(i);
        s.season = std::max(s.season, 0);
        if (!s.seasons.empty()) s.season_id = s.seasons[s.season].id;  // the same one after a refresh
      }
      return;
    }
    if (paged(s) && p->query.kind == MediaQuery::kList) {
      MediaQuery mine;
      mine.kind = MediaQuery::kList;
      mine.list = list_of(s);
      mine.list.start = p->query.list.start;
      if (!(mine == p->query)) continue;
      s.failed = !p->result.ok();
      s.result = p->result;
      if (s.failed) return;
      if (s.query.kind == MediaQuery::kList) s.loaded = true;
      // Each page of a draw would be another draw: there is only one.
      s.total = p->query.list.sort == MediaList::kAtRandom ? int(p->items.size()) : p->total;
      s.selected = clamp(s.selected, 0, std::max(0, s.total - 1));
      s.pages[p->query.list.start / kPage].swap(p->items);
      while (s.pages.size() > kMaxPages) {
        const int here = s.selected / kPage;
        const auto first = s.pages.begin(), last = --s.pages.end();
        s.pages.erase(here - first->first > last->first - here ? first : last);
      }
      return;
    }
  }
}

void Browser::choose_season(int index) {
  Screen& s = top();
  if (index < 0 || index >= int(s.seasons.size()) || index == s.season) return;
  s.season = index;
  s.season_id = s.seasons[index].id;
  s.pages.clear();
  s.total = -1;
  s.selected = 0;
  s.scroll_y = 0;
  s.failed = false;
}

void Browser::reload() {
  Screen& s = top();
  s.loaded = s.failed = false;
  s.pages.clear();
  s.total = -1;
}

std::vector<Browser::Choice> Browser::choices(const Screen& s) {
  std::vector<Choice> rows;
  rows.push_back({Choice::kTitle, 0, kStrSortTitle});
  for (int i = 0; i < MediaList::kSorts; i++) rows.push_back({Choice::kSort, i, kSortNames[i]});
  rows.push_back({Choice::kTitle, 0, kStrShowTitle});
  rows.push_back({Choice::kUnwatched, 0, kStrShowUnwatched});
  rows.push_back({Choice::kFavorites, 0, kStrShowFavorites});
  if (s.genres.empty()) return rows;
  rows.push_back({Choice::kTitle, 0, kStrGenreTitle});
  for (int i = -1; i < int(s.genres.size()); i++) rows.push_back({Choice::kGenre, i, kStrGenreAll});
  return rows;
}

void Browser::update_choices(uint32_t hit, uint32_t nav, Online* online) {
  Screen& s = top();
  const std::vector<Choice> rows = choices(s);
  const int n = int(rows.size()), step = (nav & kDown ? 1 : 0) - (nav & kUp ? 1 : 0);
  int to = s.choice + step;
  while (step && to >= 0 && to < n && rows[to].kind == Choice::kTitle) to += step;
  if (to >= 0 && to < n) s.choice = to;
  if (hit & (kCircle | kSelect)) {
    s.choosing = false;
    return;
  }
  if (!(hit & kCross) || s.choice >= n) return;
  const Choice& c = rows[s.choice];
  MediaList l = s.query.list;
  if (c.kind == Choice::kSort) l.sort = MediaList::Sort(c.value);
  if (c.kind == Choice::kUnwatched) l.unwatched = !l.unwatched;
  if (c.kind == Choice::kFavorites) l.favorites = !l.favorites;
  if (c.kind == Choice::kGenre) l.genre = c.value < 0 ? "" : s.genres[c.value].id;
  if (l.same(s.query.list) && l.sort != MediaList::kAtRandom) return;  // another draw is worth asking for
  s.query.list = l;
  sorted_.erase(l.id);
  sorted_.insert(std::make_pair(l.id, l));
  reload();
  s.selected = 0;
  s.scroll_y = 0;
  if (asked_.kind != MediaQuery::kNone) online->cancel();
}

const MediaItem* Browser::selected(const Screen& s) {
  if (s.query.kind == MediaQuery::kDetails) return &s.item;
  if (s.query.kind != MediaQuery::kHome) return s.at(s.selected);
  if (s.shelves.empty() || s.shelves[s.row].items.empty()) return nullptr;
  return &s.shelves[s.row].items[s.columns[s.row]];
}

Browser::Wish Browser::update(uint32_t hit, uint32_t nav, const OnlineState& net, Online* online) {
  if (!net.signed_in) {
    if (depth() > 1 || !top().shelves.empty() || top().loaded || top().failed) reset();
    return kNothing;
  }
  MediaPage page;
  bool received = false;
  while (online->take_page(&page)) receive(&page), received = true;
  if (received)  // asked before the button was pressed, perhaps
    for (const MediaQuery& m : marks_) show_mark(m.id, m.mark, m.on);
  // The server is only absent: it, or the network, may come back while nobody touches anything.
  const ApiResult& why = top().result;
  if (!top().failed || why.error != kApiHttp || why.http == kHttpCertificate || why.http == kHttpClock || why.http == kHttpInsecure) {
    failed_us_ = 0;
  } else if (!failed_us_) {
    failed_us_ = platform::time_us();
  } else if (platform::time_us() - failed_us_ > 15000000) {
    top().failed = false;
    failed_us_ = 0;
  }
  if (hit & kStart) return kSettings;
  if (!pending_search_.empty()) {
    MediaQuery q;
    q.kind = MediaQuery::kList;
    q.list = MediaList(MediaList::kSearch, "", pending_search_, 0, kPage);
    if (top().query.kind == MediaQuery::kList && top().query.list.kind == MediaList::kSearch) pop(online);
    push(q, pending_search_, online);
    pending_search_.clear();
  }

  if (hit | nav) {
    unsupported_ = false;
    mark_error_ = ApiResult();
  }
  if (top().choosing) {
    update_choices(hit, nav, online);
    hit = nav = 0;
  }
  Screen& s = top();
  const MediaQuery::Kind kind = s.query.kind;
  if (kind == MediaQuery::kHome && !s.shelves.empty()) {
    if (nav & kDown) s.row = std::min(s.row + 1, int(s.shelves.size()) - 1);
    if (nav & kUp) s.row = std::max(s.row - 1, 0);
    int& column = s.columns[s.row];
    const int last = std::max(0, int(s.shelves[s.row].items.size()) - 1);
    column = clamp(column + (nav & kRight ? 1 : 0) - (nav & kLeft ? 1 : 0), 0, last);
  } else if (kind == MediaQuery::kList && s.total > 0) {
    const int last = s.total - 1;
    if (nav & kRight) s.selected = std::min(s.selected + 1, last);
    if (nav & kLeft) s.selected = std::max(s.selected - 1, 0);
    int rows = (nav & kDown ? 1 : 0) - (nav & kUp ? 1 : 0) + (hit & kR1 ? 2 : 0) - (hit & kL1 ? 2 : 0) +
               (hit & kR2 ? 10 : 0) - (hit & kL2 ? 10 : 0);
    rows = clamp(rows, -(s.selected / kColumns), last / kColumns - s.selected / kColumns);
    s.selected = std::min(s.selected + rows * kColumns, last);
  } else if (kind == MediaQuery::kSeries && s.loaded) {
    choose_season(s.season + (((nav & kRight) | (hit & kR1)) ? 1 : 0) - (((nav & kLeft) | (hit & kL1)) ? 1 : 0));
    const int step = (nav & kDown ? 1 : 0) - (nav & kUp ? 1 : 0) + (hit & kR2 ? 10 : 0) - (hit & kL2 ? 10 : 0);
    s.selected = clamp(s.selected + step, 0, std::max(0, s.total - 1));
  }

  const MediaItem* i = selected(s);
  if (hit & kCircle) pop(online);
  else if ((hit & kTriangle) && (kind == MediaQuery::kHome || kind == MediaQuery::kList)) return kSearch;
  else if ((hit & kSelect) && sortable(s)) s.choosing = true;
  else if ((hit & kTriangle) && (kind == MediaQuery::kDetails || kind == MediaQuery::kSeries) && s.loaded) mark(s.item, JellyfinApi::kFavorite, !s.item.favorite);
  else if ((hit & kSelect) && (kind == MediaQuery::kDetails || kind == MediaQuery::kSeries) && s.loaded && i && i->playable()) mark(*i, JellyfinApi::kWatched, !i->played);
  else if ((hit & kSquare) && s.failed) s.failed = false;  // try again what is missing
  else if ((hit & kSquare) && kind == MediaQuery::kSeries && i) open(*i, online);
  else if ((hit & kSquare) && kind == MediaQuery::kDetails && i->position && i->playable()) {
    play(*i, true);
    return kPlay;
  }
  else if ((hit & kSquare) && (kind == MediaQuery::kHome || kind == MediaQuery::kList) && asked_.kind == MediaQuery::kNone) reload();
  else if ((hit & kCross) && i) {
    if ((kind == MediaQuery::kDetails || kind == MediaQuery::kSeries) && i->playable()) {
      play(*i, false);
      return kPlay;
    }
    if (kind != MediaQuery::kDetails) open(*i, online);
  }

  MediaQuery q;
  if (asked_.kind == MediaQuery::kNone && net.activity == kActNone && !marks_.empty() && online->browse(marks_[0])) asked_ = marks_[0];
  if (asked_.kind == MediaQuery::kNone && net.activity == kActNone && marks_.empty() && needs(top(), &q) && online->browse(q)) asked_ = q;
  return kNothing;
}

// --- Drawing ---------------------------------------------------------------

std::string Browser::number_of(const MediaItem& i) const {
  std::string s;
  if (i.season >= 0) s = format("S%d", i.season);
  if (i.number >= 0) s += format(s.empty() ? "E%d" : " E%d", i.number);
  return s;
}

std::string Browser::name_of(const MediaItem& i) const {
  if (i.type == kMediaSeason) return i.series.empty() ? i.name : i.series + kDot + i.name;
  if (i.type != kMediaEpisode) return i.name;
  std::string s = i.series.empty() ? "" : i.series + kDot;
  const std::string n = number_of(i);
  if (!n.empty()) s += n + kDot;
  return s + i.name;
}

std::string Browser::detail_of(const MediaItem& i) const {
  std::string s;
  const auto add = [&](const std::string& part) {
    if (!part.empty()) s += (s.empty() ? "" : kDot) + part;
  };
  if (i.year) add(format("%d", i.year));
  if (i.playable() && i.seconds) add(duration(i.seconds));
  if (!i.rating.empty()) add(i.rating + " / 10");
  add(i.age);
  if ((i.type == kMediaSeries || i.type == kMediaSeason) && i.unplayed) add(format("%d %s", i.unplayed, t(kStrToWatch)));
  if (i.played) add(t(kStrWatched));
  return s;
}

std::string Browser::shelf_title(const Shelf& s) const {
  switch (s.kind) {
    case MediaList::kResume: return t(kStrShelfResume);
    case MediaList::kNextUp: return t(kStrShelfNextUp);
    case MediaList::kFavorites: return t(kStrShelfFavorites);
    case MediaList::kLatest: return std::string(t(kStrShelfLatest)) + kDot + s.library;
    default: return t(kStrShelfLibraries);
  }
}

void Browser::approach(float* value, float target) const {
  *value += (target - *value) * (1 - expf(-dt_ * 14));
  if (fabsf(target - *value) < 0.5f) *value = target;  // text stays sharp
}

void Browser::draw_name(DrawList* l, const std::string& s, float x, float y, float w, int lines) {
  for (const std::string& line : l->wrap(kFontSmall, s, w, lines)) {
    l->text(kFontSmall, x + w / 2, y, line, kMuted, kAlignCenter);
    y += 28;
  }
}

void Browser::draw_favorite(DrawList* l, const MediaItem& i, float x, float y) {
  if (!i.favorite) return;
  l->disc(x + 18, y + 18, 13, rgb(0x0B0A14, 0.8f));
  draw_heart(l, x + 18, y + 18, 8, rgb(0xFF5C8A));
}

void Browser::draw_marks(DrawList* l, const MediaItem& i, float x, float y, float w, float h) {
  if (i.unplayed && (i.type == kMediaSeries || i.type == kMediaSeason)) {
    const std::string n = format("%d", i.unplayed);
    const float width = std::max(28.0f, l->text_width(kFontSmall, n) + 16);
    l->round_rect(x + w - width - 5, y + 5, width, 28, 14, kAccent);
    l->text(kFontSmall, x + w - 5 - width / 2, y + 5, n, kText, kAlignCenter);
  } else if (i.played) {
    l->disc(x + w - 16, y + 16, 11, rgb(0x0B0A14, 0.8f));
    l->disc(x + w - 16, y + 16, 7, kGood);
  }
  draw_favorite(l, i, x, y);
  if (i.position && i.seconds) {
    const float room = w - 16, done = std::min(1.0f, float(i.position) / i.seconds);
    l->rect(x + 8, y + h - 12, room, 5, rgb(0x0B0A14, 0.8f));
    l->rect(x + 8, y + h - 12, room * done, 5, kViolet);
  }
}

void Browser::draw_card(DrawList* l, const MediaItem* i, float x, float y, float w, float h, bool focused) {
  if (focused) l->round_rect(x - 5, y - 5, w + 10, h + 10, 11, kViolet);
  const bool wide = w > h;
  ImageRef image;
  if (i) image = !wide ? i->poster : i->type == kMediaLibrary ? i->poster.as(kImageStill) : i->wide;
  const uint8_t* pixels = c_->images->get(image);
  l->round_rect(x, y, w, h, 7, focused ? rgb(0x0B0A14) : kEmpty);
  if (!i) return;
  if (pixels) {
    const ImageLoader::Size& size = ImageLoader::kSizes[image.kind];
    l->image(pixels, size.width, size.height, x, y, w, h);
  } else if (!wide || i->type == kMediaLibrary || image.valid()) {
    draw_name(l, i->name, x + 8, y + 12, w - 16, wide ? 3 : 5);
  } else if (const uint8_t* poster = c_->images->get(i->poster)) {  // no wide image; the name is below
    const float pw = h * 2 / 3;
    l->image(poster, ImageLoader::kSizes[kImagePoster].width, ImageLoader::kSizes[kImagePoster].height, x + (w - pw) / 2, y, pw, h);
  }
  draw_marks(l, *i, x, y, w, h);
}

// Fades into the background on its left and at its bottom.
void Browser::draw_caption(DrawList* l, const MediaItem& i, float x, float y, float w, bool focused) {
  const bool episode = i.type == kMediaEpisode && !i.series.empty();
  l->text(kFontSmall, x, y, l->fit(kFontSmall, episode ? i.series : i.name, w), focused ? kText : kMuted);
  const std::string number = number_of(i);
  const std::string second = episode ? (number.empty() ? "" : number + kDot) + i.name : i.year ? format("%d", i.year) : "";
  l->text(kFontSmall, x, y + 24, l->fit(kFontSmall, second, w), kMuted);
}

void Browser::draw_backdrop(DrawList* l, const MediaItem& i, float width, float alpha) {
  const uint64_t now = last_us_;
  const std::string key = i.backdrop.item + i.backdrop.tag;
  if (key != backdrop_) {
    backdrop_ = key;
    backdrop_since_ = now;
    backdrop_shown_ = 0;
  }
  // Not for each item the selection only passes over.
  if (!i.backdrop.valid() || now - backdrop_since_ < 350000) return;
  const uint8_t* pixels = c_->images->get(i.backdrop);
  if (!pixels) return;
  if (!backdrop_shown_) backdrop_shown_ = now;
  const float height = width * 9 / 16, x = kLayoutW - width;
  const ImageLoader::Size& size = ImageLoader::kSizes[kImageBackdrop];
  l->image(pixels, size.width, size.height, x, 0, width, height, alpha * std::min(1.0f, (now - backdrop_shown_) / 300000.0f));
  // In bands, for the background is itself a gradient.
  const int kBands = 6;
  for (int b = 0; b < kBands; b++) {
    const float y = height * b / kBands, h = height / kBands;
    const Color c = background_at(y + h / 2);
    l->gradient_h(x, y, width * 0.6f, h, c, c.fade(0));
  }
  const Color c = background_at(height);
  l->gradient_v(x, height * 0.45f, width, height * 0.55f, c.fade(0), c);
}

void Browser::draw_error(DrawList* l) {
  std::string s = c_->error;
  if (s.empty() && unsupported_) s = t(kStrUnsupported);
  if (s.empty() && !mark_error_.ok()) s = c_->error_text(c_->lang, mark_error_);
  if (s.empty() && top().failed) s = c_->error_text(c_->lang, top().result);
  if (s.empty()) return;
  s = l->fit(kFontBody, s, 900);
  const float w = l->text_width(kFontBody, s) + 48;
  l->round_rect((kLayoutW - w) / 2, 586, w, 48, 10, rgb(0x3A1626));
  l->text(kFontBody, kLayoutW / 2, 593, s, kBad, kAlignCenter);
}

void Browser::draw_status(DrawList* l, float x, float y) {
  if (top().failed) return;
  const bool loading = !top().loaded || (paged(top()) && top().total < 0 && !(top().query.kind == MediaQuery::kSeries && top().seasons.empty()));
  const bool search = top().query.kind == MediaQuery::kList && top().query.list.kind == MediaList::kSearch;
  l->text(kFontBody, x, y, t(loading ? kStrPlayWait : search ? kStrNoResult : kStrNothing), kMuted);
}

void Browser::draw_home(DrawList* l) {
  Screen& s = top();
  const MediaItem* i = selected(s);
  if (i) draw_backdrop(l, *i, 720, 0.6f);
  const float w = l->text(kFontTitle, kMarginX, 36, JELLYPS3_NAME, kText);
  l->gradient_h(kMarginX, 80, w, 4, kViolet, kBlue);
  l->text(kFontBody, kLayoutW - kMarginX, 40, l->fit(kFontBody, c_->net->user_name, 400), kMuted, kAlignRight);
  if (i) {
    l->text(kFontTitle, kMarginX, 104, l->fit(kFontTitle, name_of(*i), kLayoutW - 2 * kMarginX), kText);
    l->text(kFontBody, kMarginX, 152, detail_of(*i), kMuted);
  } else {
    draw_status(l, kMarginX, 104);
  }

  float target = 0;
  for (int r = 0; r < s.row; r++) target += shelf_height(s.shelves[r]);
  approach(&s.scroll_y, target);
  l->clip(0, kShelvesY - 8, kLayoutW, kBottomY);
  float y = kShelvesY - s.scroll_y;
  for (int r = 0; r < int(s.shelves.size()) && y < kBottomY; r++) {
    const Shelf& shelf = s.shelves[r];
    const float cw = is_wide(shelf) ? kWideW : kPosterW, ch = is_wide(shelf) ? kWideH : kPosterH, step = cw + 20;
    const float height = shelf_height(shelf);
    const int n = int(shelf.items.size());
    const float view = kLayoutW - 2 * kMarginX;
    float x = std::max(0.0f, std::min(s.columns[r] * step - (view - cw) / 2, n * step - 20 - view));
    approach(&s.scroll_x[r], x);
    if (y + height > kShelvesY - 8) {
      l->text(kFontBody, kMarginX, y - 2, l->fit(kFontBody, shelf_title(shelf), view), r == s.row ? kText : kMuted);
      for (int k = 0; k < n; k++) {
        x = kMarginX + k * step - s.scroll_x[r];
        if (x + cw <= 0 || x >= kLayoutW) continue;
        const bool focused = r == s.row && k == s.columns[r];
        draw_card(l, &shelf.items[k], x, y + kShelfTitle, cw, ch, focused);
        if (has_caption(shelf)) draw_caption(l, shelf.items[k], x, y + kShelfTitle + ch + 6, cw, focused);
      }
    }
    y += height;
  }
  l->no_clip();
  draw_error(l);
  const Hint hints[] = {{t(kStrBtnCross), t(kStrHintOpen), i != nullptr},
                        {t(kStrBtnTriangle), t(kStrHintSearch), c_->can_type},
                        {t(kStrBtnSquare), t(s.failed ? kStrHintRetry : kStrHintRefresh), true},
                        {"START", t(kStrHintSettings), true}};
  draw_hints(l, hints, 4);
}

std::string Browser::choices_text(const Screen& s) const {
  const MediaList& m = s.query.list;
  std::string out;
  const auto add = [&](const std::string& part) { out += (out.empty() ? "" : kDot) + part; };
  if (m.sort != MediaList::kByName) add(t(kSortNames[m.sort]));
  if (m.unwatched) add(t(kStrShowUnwatched));
  if (m.favorites) add(t(kStrShowFavorites));
  for (const MediaItem& g : s.genres)
    if (g.id == m.genre) add(g.name);
  return out;
}

void Browser::draw_choices(DrawList* l) {
  const Screen& s = top();
  const MediaList& m = s.query.list;
  std::vector<PanelRow> rows;
  for (const Choice& c : choices(s)) {
    PanelRow r = {t(c.text), c.kind == Choice::kTitle, false};
    if (c.kind == Choice::kSort) r.chosen = c.value == m.sort;
    if (c.kind == Choice::kUnwatched) r.chosen = m.unwatched;
    if (c.kind == Choice::kFavorites) r.chosen = m.favorites;
    if (c.kind == Choice::kGenre) {
      r.chosen = c.value < 0 ? m.genre.empty() : s.genres[c.value].id == m.genre;
      if (c.value >= 0) r.text = s.genres[c.value].name;
    }
    rows.push_back(r);
  }
  const Hint hints[] = {{t(kStrBtnCross), t(kStrHintChoose), true}, {t(kStrBtnCircle), t(kStrHintClose), true}};
  draw_panel(l, rows, s.choice, hints, 2);
}

void Browser::draw_grid(DrawList* l) {
  Screen& s = top();
  const bool search = s.query.list.kind == MediaList::kSearch;
  const std::string title = search ? std::string(t(kStrSearchFor)) + " " + s.title : s.title;
  const float tw = l->text(kFontTitle, kMarginX, 36, l->fit(kFontTitle, title, 860), kText);
  l->text(kFontSmall, kMarginX + tw + 24, 48, l->fit(kFontSmall, choices_text(s), std::max(0.0f, 940 - tw)), kViolet);
  const MediaItem* i = selected(s);
  if (s.total > 0) l->text(kFontBody, kLayoutW - kMarginX, 40, format("%d / %d", s.selected + 1, s.total), kMuted, kAlignRight);
  if (i) {
    const std::string detail = detail_of(*i);
    const float right = l->text_width(kFontSmall, detail);
    l->text(kFontBody, kMarginX, 90, l->fit(kFontBody, name_of(*i), kLayoutW - 2 * kMarginX - right - 40), kText);
    l->text(kFontSmall, kLayoutW - kMarginX, 95, detail, kMuted, kAlignRight);
  } else {
    if (s.total <= 0) draw_status(l, kMarginX, 90);
  }

  const int row = s.selected / kColumns;
  // A jump across a large library must not draw, or load, everything in between.
  const float target = std::max(0, row - 1) * kStepY;
  s.scroll_y = std::max(target - 3 * kStepY, std::min(s.scroll_y, target + 3 * kStepY));
  approach(&s.scroll_y, target);
  l->clip(0, kGridY - 10, kLayoutW, kBottomY);
  // The selected row first: its images are the most urgent.
  const int first = int(s.scroll_y / kStepY), order[] = {row, first, first + 1, first + 2, first + 3};
  for (int k = 0; k < 5; k++) {
    const int r = order[k];
    if (r < 0 || (k && r == row)) continue;
    const float y = kGridY + r * kStepY - s.scroll_y;
    if (y >= kBottomY || y + kPosterH < kGridY - 10) continue;
    for (int c = 0; c < kColumns && r * kColumns + c < s.total; c++)
      draw_card(l, s.at(r * kColumns + c), kMarginX + c * kStepX, y, kPosterW, kPosterH, r * kColumns + c == s.selected);
  }
  l->no_clip();
  // The rows around, so that moving shows them at once.
  for (int k = (row + 2) * kColumns; k < (row + 4) * kColumns; k++)
    if (const MediaItem* m = s.at(k)) c_->images->get(m->poster);
  for (int k = std::max(0, (row - 2) * kColumns); k < row * kColumns; k++)
    if (const MediaItem* m = s.at(k)) c_->images->get(m->poster);
  draw_error(l);
  const Hint hints[] = {{t(kStrBtnCross), t(kStrHintOpen), i != nullptr},
                        {t(kStrBtnCircle), t(kStrHintBack), true},
                        {t(kStrBtnTriangle), t(kStrHintSearch), c_->can_type},
                        {t(kStrBtnSquare), t(s.failed ? kStrHintRetry : kStrHintRefresh), true},
                        {"SELECT", t(kStrHintSort), sortable(s)},
                        {"L1 / R1", t(kStrHintPage), s.total > 3 * kColumns}};
  if (s.choosing) draw_choices(l);
  else draw_hints(l, hints, 6);
}

void Browser::draw_series(DrawList* l) {
  Screen& s = top();
  const float pw = 240, ph = 360, py = 112;
  l->text(kFontTitle, kMarginX, 36, l->fit(kFontTitle, s.title, kLayoutW - 2 * kMarginX), kText);
  const uint8_t* poster = c_->images->get(s.item.poster.as(kImageLarge));
  l->round_rect(kMarginX, py, pw, ph, 10, kEmpty);
  if (poster) l->image(poster, ImageLoader::kSizes[kImageLarge].width, ImageLoader::kSizes[kImageLarge].height, kMarginX, py, pw, ph);
  draw_favorite(l, s.item, kMarginX, py);
  float y = py + ph + 10;
  std::string detail = detail_of(s.item);
  if (!detail.empty()) l->text(kFontSmall, kMarginX, y, l->fit(kFontSmall, detail, pw), kText);
  y += 28;
  for (const std::string& line : l->wrap(kFontSmall, s.item.overview, pw, 4)) {
    l->text(kFontSmall, kMarginX, y, line, kMuted);
    y += 26;
  }

  const float right = kLayoutW - kMarginX, view = right - kListX;
  if (!s.seasons.empty()) {
    float all = 0, before = 0, own = 0;
    for (int i = 0; i < int(s.seasons.size()); i++) {
      const float w = l->text_width(kFontBody, s.seasons[i].name) + 40;
      if (i == s.season) before = all, own = w;
      all += w + 8;
    }
    approach(&s.scroll_season, std::max(0.0f, std::min(before - (view - own) / 2, all - 8 - view)));
    l->clip(kListX, 108, right, 156);
    float x = kListX - s.scroll_season;
    for (int i = 0; i < int(s.seasons.size()); i++) {
      const float w = l->text_width(kFontBody, s.seasons[i].name) + 40;
      if (x + w > kListX && x < right) {
        l->round_rect(x, 110, w, 42, 21, i == s.season ? kAccent : kPanel);
        l->text(kFontBody, x + 20, 114, s.seasons[i].name, i == s.season ? kText : kMuted);
      }
      x += w + 8;
    }
    l->no_clip();
  }

  if (s.total <= 0) draw_status(l, kListX, kEpisodesY + 10);
  const float target = std::max(0, std::min(s.selected - 1, s.total - 4)) * kEpisodeStep;
  s.scroll_y = std::max(target - 4 * kEpisodeStep, std::min(s.scroll_y, target + 4 * kEpisodeStep));
  approach(&s.scroll_y, target);
  l->clip(kListX - 10, kEpisodesY - 6, right + 10, kBottomY);
  for (int k = int(s.scroll_y / kEpisodeStep); k < s.total; k++) {
    y = kEpisodesY + k * kEpisodeStep - s.scroll_y;
    if (y >= kBottomY) break;
    const MediaItem* e = s.at(k);
    if (k == s.selected) l->round_rect(kListX - 6, y - 6, view + 12, kStillH + 12, 12, rgb(0x3A2A72));
    l->round_rect(kListX, y, kStillW, kStillH, 6, kEmpty);
    if (!e) continue;
    if (const uint8_t* still = c_->images->get(e->still))
      l->image(still, ImageLoader::kSizes[kImageStill].width, ImageLoader::kSizes[kImageStill].height, kListX, y, kStillW, kStillH);
    else
      l->text(kFontTitle, kListX + kStillW / 2, y + 22, e->number >= 0 ? format("%d", e->number) : "-", kMuted, kAlignCenter);
    draw_marks(l, *e, kListX, y, kStillW, kStillH);
    const float x = kListX + kStillW + 18;
    const std::string length = e->seconds ? duration(e->seconds) : "";
    const float room = right - x - 14 - l->text_width(kFontSmall, length) - 20;
    const std::string name = e->number >= 0 ? format("%d. ", e->number) + e->name : e->name;
    l->text(kFontBody, x, y - 2, l->fit(kFontBody, name, room), kText);
    l->text(kFontSmall, right - 14, y + 3, length, kMuted, kAlignRight);
    float ty = y + 34;
    for (const std::string& line : l->wrap(kFontSmall, e->overview, right - x - 14, 2)) {
      l->text(kFontSmall, x, ty, line, kMuted);
      ty += 26;
    }
  }
  l->no_clip();
  draw_error(l);
  const bool any = s.total > 0;
  const Hint hints[] = {{t(kStrBtnCross), t(any && s.at(s.selected) && s.at(s.selected)->position ? kStrHintResume : kStrHintPlay), any && c_->can_play},
                        {t(kStrBtnSquare), t(s.failed ? kStrHintRetry : kStrHintDetails), any || s.failed},
                        {t(kStrBtnCircle), t(kStrHintBack), true},
                        {t(kStrBtnTriangle), t(kStrHintFavorite), s.loaded},
                        {"SELECT", t(any && s.at(s.selected) && s.at(s.selected)->played ? kStrHintUnwatched : kStrWatched), any},
                        {"L1 / R1", t(kStrHintSeason), s.seasons.size() > 1}};
  draw_hints(l, hints, 6);
}

void Browser::draw_details(DrawList* l) {
  Screen& s = top();
  const MediaItem& i = s.item;
  draw_backdrop(l, i, 960, 0.75f);
  const float pw = 264, ph = 396, py = 84, x = kMarginX + pw + 40, right = kLayoutW - kMarginX;
  const uint8_t* pixels = c_->images->get(i.poster.as(kImageLarge));
  ImageKind kind = kImageLarge;
  if (!pixels) {  // the small one is often there already
    pixels = c_->images->get(i.poster);
    kind = kImagePoster;
  }
  l->round_rect(kMarginX, py, pw, ph, 12, kEmpty);
  if (pixels) l->image(pixels, ImageLoader::kSizes[kind].width, ImageLoader::kSizes[kind].height, kMarginX, py, pw, ph);
  draw_marks(l, i, kMarginX, py, pw, ph);

  float y = py - 6;
  if (i.type == kMediaEpisode) {
    const std::string n = number_of(i);
    l->text(kFontBody, x, y, l->fit(kFontBody, i.series + (n.empty() ? "" : kDot + n), right - x), rgb(0xC3A6FF));
    y += 36;
  }
  for (const std::string& line : l->wrap(kFontTitle, i.name.empty() ? s.title : i.name, right - x, 2)) {
    l->text(kFontTitle, x, y, line, kText);
    y += 44;
  }
  y += 4;
  l->text(kFontBody, x, y, l->fit(kFontBody, detail_of(i), right - x), kText);
  y += 40;
  std::string technical = i.video;
  if (!i.audio.empty()) technical += (technical.empty() ? "" : kDot) + i.audio;
  const std::string* small[] = {&i.genres, &technical};
  for (const std::string* line : small) {
    if (line->empty()) continue;
    l->text(kFontSmall, x, y, l->fit(kFontSmall, *line, right - x), kMuted);
    y += 30;
  }
  y += 14;
  const float button = 520;
  if (!s.loaded) draw_status(l, x, y);
  else
    for (const std::string& line : l->wrap(kFontSmall, i.overview, std::min(right - x, 820.0f), int((button - 12 - y) / 28))) {
      l->text(kFontSmall, x, y, line, kText);
      y += 28;
    }
  if (c_->can_play) {
    const std::string label = i.position ? std::string(t(kStrResumeAt)) + " " + clock_text(i.position) : t(kStrHintPlay);
    const float w = std::max(200.0f, l->text_width(kFontBody, label) + 64);
    l->round_rect(x, button, w, 52, 26, kAccent);
    l->text(kFontBody, x + w / 2, button + 9, label, kText, kAlignCenter);
  }
  draw_error(l);
  const Hint hints[] = {{t(kStrBtnCross), t(i.position ? kStrHintResume : kStrHintPlay), c_->can_play},
                        {t(kStrBtnSquare), t(kStrPlayFromStart), c_->can_play && i.position && !s.failed},
                        {t(kStrBtnCircle), t(kStrHintBack), true},
                        {t(kStrBtnTriangle), t(kStrHintFavorite), s.loaded},
                        {"SELECT", t(i.played ? kStrHintUnwatched : kStrWatched), s.loaded},
                        {t(kStrBtnSquare), t(kStrHintRetry), s.failed}};
  draw_hints(l, hints, 6);
}

void Browser::draw(DrawList* l, const Context& c) {
  c_ = &c;
  const uint64_t now = platform::time_us();
  dt_ = last_us_ ? (now - last_us_) / 1e6f : 1;
  last_us_ = now;
  draw_background(l);
  if (kind() == MediaQuery::kHome) draw_home(l);
  else if (kind() == MediaQuery::kList) draw_grid(l);
  else if (kind() == MediaQuery::kSeries) draw_series(l);
  else draw_details(l);
  c_ = nullptr;
}

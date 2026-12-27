#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

#include "cache/disk_cache.h"
#include "cache/image_decode.h"
#include "cache/image_loader.h"
#include "cache/sheets.h"
#include "core/storage.h"
#include "test.h"
#include "utils/file.h"
#include "utils/text.h"

namespace {
// 24x18, left half red, right half blue.
const uint8_t kJpeg[] = {
    0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 0x4A, 0x46, 0x49, 0x46, 0x00, 0x01, 0x02, 0x00, 0x00, 0x01, 0x00, 0x01,
    0x00, 0x00, 0xFF, 0xFE, 0x00, 0x0F, 0x4C, 0x61, 0x76, 0x63, 0x36, 0x33, 0x2E, 0x31, 0x2E, 0x31, 0x30, 0x33,
    0x00, 0xFF, 0xDB, 0x00, 0x43, 0x00, 0x08, 0x06, 0x06, 0x07, 0x06, 0x07, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08,
    0x09, 0x09, 0x09, 0x0A, 0x0A, 0x0A, 0x09, 0x09, 0x09, 0x09, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0C, 0x0C,
    0x0C, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0A, 0x0C, 0x0C, 0x0C, 0x0C, 0x0D, 0x0E, 0x0D, 0x0D, 0x0D, 0x0C,
    0x0D, 0x0E, 0x0E, 0x0F, 0x0F, 0x0F, 0x12, 0x12, 0x11, 0x11, 0x15, 0x15, 0x15, 0x19, 0x19, 0x1F, 0xFF, 0xC4,
    0x00, 0x59, 0x00, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x05, 0x00, 0x06, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x07, 0x08, 0x01, 0x10, 0x01, 0x00, 0x03, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05, 0x43, 0xC2, 0x83, 0x11, 0x00, 0x01, 0x05, 0x01, 0x01, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xB4, 0x36, 0x05, 0x84, 0x03, 0x07, 0x06, 0xFF,
    0xC0, 0x00, 0x11, 0x08, 0x00, 0x12, 0x00, 0x18, 0x03, 0x01, 0x22, 0x00, 0x02, 0x11, 0x00, 0x03, 0x11, 0x00,
    0xFF, 0xDA, 0x00, 0x0C, 0x03, 0x01, 0x00, 0x02, 0x11, 0x03, 0x11, 0x00, 0x3F, 0x00, 0xC5, 0x88, 0x9C, 0xA3,
    0xA6, 0x0B, 0x88, 0x9C, 0xA3, 0xA6, 0x19, 0xCD, 0x9D, 0xB1, 0x96, 0x91, 0x6E, 0x2D, 0x7B, 0xF6, 0xC4, 0x8D,
    0x65, 0x78, 0x83, 0xA4, 0x94, 0x00, 0x20, 0x6B, 0xC4, 0x4E, 0x51, 0xD3, 0x05, 0xC4, 0x4E, 0x51, 0xD3, 0x09,
    0xFF, 0x00, 0x9B, 0x3B, 0x63, 0x2D, 0x22, 0xDC, 0x6F, 0xF7, 0xED, 0x89, 0x1A, 0xCA, 0xF1, 0x07, 0x49, 0x28,
    0x00, 0x40, 0xFF, 0xD9};
std::string jpeg() { return std::string(reinterpret_cast<const char*>(kJpeg), sizeof kJpeg); }

std::string dir() { return data_path("tmp/test-cache/"); }
std::string index() { return data_path("tmp/test-cache.idx"); }
void prepare(DiskCache* c, uint64_t limit) {
  storage_create_dirs();
  platform::make_dir(data_path("tmp/test-cache").c_str());
  c->open(dir(), index(), limit);
  c->clear();
}

class FakeServer : public ImageSource {
 public:
  std::atomic<int> calls{0};
  std::atomic<int> busy{0};
  ImageResult fetch_image(const ImageRef& i, int, int, std::string* out) override {
    if (busy > 0) {
      busy--;
      return kImageBusy;
    }
    calls++;
    if (i.item == "none") return kImageNone;
    *out = i.item == "broken" ? "not a picture" : jpeg();
    return kImageOk;
  }
};

const uint8_t* wait_for(ImageLoader* l, const ImageRef& i, int ms = 3000) {
  for (int k = 0; k < ms / 5; k++) {
    l->begin_frame();
    const uint8_t* p = l->get(i);
    l->end_frame();
    if (p) return p;
    platform::sleep_us(5000);
  }
  return nullptr;
}
}  // namespace

TEST(disk_cache_keeps_files) {
  std::string out;
  {
    DiskCache c;
    prepare(&c, 1 << 20);
    CHECK(c.put("a-1", "first") && c.put("b", std::string(5000, 'x')) && c.put("a-1", "second"));
    CHECK(!c.put("../evil", "x") && !c.put("", "x") && !c.put("a/b", "x"));
    CHECK(c.get("a-1", &out) && out == "second" && !c.get("c", &out));
    CHECK(c.files() == 2 && c.kilobytes() == 5);
    c.save();
    CHECK(c.put("late", "not in the index"));
  }
  // What a power cut leaves: a cut file, a damaged one, and one without content.
  CHECK(write_file_atomic(dir() + "cut", "JPC1"));
  std::string file;
  CHECK(read_file(dir() + "b", &file, 10000));
  file[100] ^= 1;
  CHECK(write_file_atomic(dir() + "b", file) && write_file_atomic(dir() + "empty", ""));
  DiskCache c;
  c.open(dir(), index(), 1 << 20);
  CHECK(c.files() == 5);
  CHECK(c.get("a-1", &out) && out == "second" && c.get("late", &out) && out == "not in the index");
  CHECK(!c.get("b", &out) && !c.get("cut", &out) && !c.get("empty", &out) && out.empty());
  CHECK(c.files() == 2 && !file_exists(dir() + "b"));
  c.clear();
  CHECK(c.files() == 0 && c.kilobytes() == 0 && !file_exists(dir() + "a-1"));
}

TEST(disk_cache_drops_the_oldest) {
  std::string out;
  {
    DiskCache c;
    prepare(&c, 100 * 1024);
    for (int i = 0; i < 9; i++) CHECK(c.put(format("f%d", i), std::string(10 * 1024, char(i))));
    CHECK(c.get("f0", &out));  // now the most recent
    CHECK(c.put("f9", std::string(10 * 1024, 'x')));
    CHECK(c.kilobytes() <= 100 && c.get("f0", &out) && c.get("f9", &out) && !c.get("f1", &out));
    c.save();
  }
  // The order survives a restart, and a smaller limit applies at once.
  DiskCache c;
  c.open(dir(), index(), 25 * 1024);
  CHECK(c.files() == 2 && c.get("f0", &out) && c.get("f9", &out));
  CHECK(!c.put("huge", std::string(26 * 1024, 'x')));
  c.clear();
}

TEST(image_decoding) {
  std::vector<uint8_t> p;
  CHECK(decode_image(jpeg(), 12, 18, true, &p) && p.size() == 12 * 18 * 4);  // cut to its middle
  const uint8_t *left = &p[(9 * 12 + 1) * 4], *right = &p[(9 * 12 + 10) * 4];
  CHECK(left[0] == 255 && left[1] > 200 && left[2] < 60 && left[3] < 60);
  CHECK(right[0] == 255 && right[1] < 60 && right[2] < 60 && right[3] > 200);
  CHECK(decode_image(jpeg(), 192, 288, true, &p) && p[0] == 0 && p[96 * 4] == 255);  // round corner
  CHECK(!decode_image("", 12, 18, true, &p) && !decode_image("hello", 12, 18, true, &p));
  for (size_t n = 0; n < sizeof kJpeg; n += 7) decode_image(jpeg().substr(0, n), 12, 18, true, &p);  // no crash
  const size_t scan = jpeg().find("\xFF\xDA");  // thousands of passes over the picture
  std::string slow = jpeg();
  for (int i = 0; i < 1000; i++) slow.insert(scan, "\xFF\xDA");
  CHECK(scan != std::string::npos && !decode_image(slow, 12, 18, true, &p));
  std::string damaged = jpeg();
  for (size_t i = 2; i < damaged.size(); i++) {
    const char old = damaged[i];
    damaged[i] = char(old ^ 0x55);
    decode_image(damaged, 12, 18, true, &p);
    damaged[i] = old;
  }
}

TEST(image_loader) {
  DiskCache cache;
  prepare(&cache, 1 << 20);
  std::vector<uint8_t> memory(ImageLoader::memory_size());
  FakeServer server;
  const ImageRef a = {"a", "1"}, none = {"none", "1"}, broken = {"broken", "1"};
  {
    ImageLoader l;
    CHECK(l.start(memory.data(), &cache, dir(), index(), 1 << 20, &server));
    server.busy = 1;  // asked again a little later
    const uint8_t* p = wait_for(&l, a);
    CHECK(p && p[(144 * 192 + 20) * 4 + 1] > 200);
    CHECK(server.calls == 1 && wait_for(&l, a) == p && server.calls == 1);
    CHECK(!wait_for(&l, none, 200) && !wait_for(&l, broken, 200));
    CHECK(server.calls == 3);  // not insisted
    CHECK(l.get({"", ""}) == nullptr);
    // More images than room, one after the other, then more at once than room.
    for (int i = 0; i < 5; i++) CHECK(wait_for(&l, {format("n%d", i), "1", kImageLarge}));
    int most = 0;
    for (int k = 0; k < 100; k++) {
      l.begin_frame();
      int ready = 0;
      for (int i = 0; i < 6; i++) ready += l.get({format("n%d", i), "1", kImageLarge}) != nullptr;
      l.end_frame();
      most = std::max(most, ready);
      platform::sleep_us(3000);
    }
    CHECK(most == ImageLoader::kSizes[kImageLarge].count);
    CHECK(l.get(a) == p);  // the other sizes have their own room
    l.stop();
    CHECK(l.stats().failed == 2);
  }
  const int before = server.calls;
  DiskCache again;
  ImageLoader l;  // after a restart: from the disk
  CHECK(l.start(memory.data(), &again, dir(), index(), 1 << 20, &server));
  CHECK(wait_for(&l, a) && server.calls == before);
  l.stop();
  CHECK(l.stats().from_disk == 1 && l.stats().from_source == 0);
  again.clear();
}

TEST(sheet_decoding) {
  std::vector<uint8_t> out(64 * 64 * 4, 7);
  int stride = 0, w = 0, h = 0;
  CHECK(decode_sheet(jpeg(), out.size(), out.data(), &stride, &w, &h));
  CHECK(w > 0 && h > 0 && stride >= w && stride % 16 == 0 && out[0] == 255);
  CHECK(!decode_sheet(jpeg(), size_t(stride) * h * 4 - 1, out.data(), &stride, &w, &h));  // no room
  CHECK(!decode_sheet("", out.size(), out.data(), &stride, &w, &h));
  const size_t scan = jpeg().find("\xFF\xDA");
  std::string slow = jpeg();
  for (int i = 0; i < 20; i++) slow += jpeg().substr(scan);
  CHECK(!decode_sheet(slow, out.size(), out.data(), &stride, &w, &h));
}

TEST(sheets_of_small_pictures) {
  std::vector<uint8_t> memory(Sheets::memory_size());
  Sheets s;
  CHECK(!s.start(nullptr) && !s.available());
  CHECK(s.start(memory.data()) && s.available());
  Sheets::Picture p;
  const auto give = [&](const std::string& film, int index, std::string text) {
    s.give(film, index, &text);
    CHECK(s.busy());
    for (int i = 0; i < 1000 && s.busy(); i++) {
      s.begin_frame();
      platform::sleep_us(1000);
    }
    CHECK(!s.busy());
  };
  give("a", 0, jpeg());
  CHECK(s.has("a", 0) && !s.has("a", 1) && !s.has("b", 0) && s.get("a", 0, &p) && p.pixels && p.width > 0);
  give("a", 1, jpeg());
  CHECK(s.has("a", 0) && s.has("a", 1) && !s.failed());
  // The one not shown for the longest leaves its place, and what is on screen keeps it.
  for (int i = 0; i < 5; i++) {
    s.begin_frame();
    CHECK(s.get("a", 0, &p));
  }
  give("a", 2, jpeg());
  CHECK(s.has("a", 0) && !s.has("a", 1) && s.has("a", 2));
  give("a", 3, "not a picture");
  CHECK(s.failed() && !s.failed() && !s.has("a", 3));
}

// While both are on screen no place is free: the new one waits for them.
TEST(sheets_wait_for_the_display) {
  std::vector<uint8_t> memory(Sheets::memory_size());
  Sheets s;
  CHECK(s.start(memory.data()));
  Sheets::Picture p;
  for (int k = 0; k < 2; k++) {
    std::string text = jpeg();
    s.give("a", k, &text);
    for (int i = 0; i < 1000 && s.busy(); i++) s.begin_frame(), platform::sleep_us(1000);
  }
  std::string text = jpeg();
  s.get("a", 0, &p);
  s.get("a", 1, &p);
  s.give("a", 2, &text);
  for (int i = 0; i < 50; i++) {
    s.begin_frame();
    CHECK(s.get("a", 0, &p) && s.get("a", 1, &p) && s.busy());
  }
  for (int i = 0; i < 1000 && s.busy(); i++) s.begin_frame(), platform::sleep_us(1000);
  CHECK(s.has("a", 2));
}

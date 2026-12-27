#include <unistd.h>

#include <cstring>

#include "config/config.h"
#include "core/job_queue.h"
#include "core/storage.h"
#include "test.h"
#include "network/discovery.h"
#include "ui/i18n.h"
#include "jellyfin/api.h"
#include "network/url.h"
#include "utils/endian.h"
#include "utils/file.h"
#include "utils/log.h"
#include "utils/text.h"
#include "jellyfin/remote.h"

TEST(endian_is_explicit) {
  const uint8_t b[4] = {0x12, 0x34, 0x56, 0x78};
  CHECK(load_be32(b) == 0x12345678);
  CHECK(load_le32(b) == 0x78563412);
  uint8_t o[4];
  store_be32(o, 0x12345678);
  CHECK(memcmp(o, b, 4) == 0);
  store_le32(o, 0x78563412);
  CHECK(memcmp(o, b, 4) == 0);
  const uint32_t one = 1;
  uint8_t first;
  memcpy(&first, &one, 1);
#ifdef __PPU__
  CHECK(first == 0);  // proves this run really is big-endian
#else
  CHECK(first == 1);
#endif
}

TEST(crc32_reference_value) { CHECK(crc32("123456789", 9) == 0xCBF43926); }

TEST(utf8_valid_and_malformed) {
  const char* s = "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";
  CHECK(utf8_next(&s) == 'a');
  CHECK(utf8_next(&s) == 0xE9);
  CHECK(utf8_next(&s) == 0x20AC);
  CHECK(utf8_next(&s) == 0x1F600);
  CHECK(utf8_next(&s) == 0);
  CHECK(*s == 0);
  const char* bad[] = {"\xC3", "\xE2\x82", "\xFF", "\xC0\x80", "\xED\xA0\x80", "\xF8\x88"};
  for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
    const char* p = bad[i];
    CHECK(utf8_next(&p) == 0xFFFD);
    size_t n = 1;
    while (utf8_next(&p)) n++;
    CHECK(n <= strlen(bad[i]));
  }
}

TEST(byte_sizes) {
  CHECK(format_bytes(512, false) == "512 B");
  CHECK(format_bytes(1536, false) == "1.5 KB");
  CHECK(format_bytes(1536, true) == "1,5 Ko");
  CHECK(format_bytes(uint64_t(200) << 30, true) == "200 Go");
}

TEST(strings_exist_in_both_languages) {
  for (int l = 0; l < kLanguageCount; l++)
    for (int i = 0; i < kStrCount; i++) CHECK(*tr(Language(l), StringId(i)) != 0);
}

TEST(config_round_trip) {
  Config a, b;
  a.set("server", "https://media.example.org/jellyfin");
  a.set("odd", "line\nwith \\ and = signs\\n");
  a.set("empty", "");
  a.set_int("n", -42);
  CHECK(b.parse(a.serialize()));
  CHECK(b.get("server") == a.get("server"));
  CHECK(b.get("odd") == a.get("odd"));
  CHECK(b.get("empty", "x") == "");
  CHECK(b.get_int("n", 0) == -42);
  CHECK(b.get_int("server", 7) == 7);
  CHECK(b.get_int("absent", 7) == 7);
}

TEST(config_rejects_damage) {
  Config a, b;
  a.set("k", "value");
  b.set("k", "kept");
  std::string s = a.serialize();
  std::string flipped = s;
  flipped[2] ^= 1;
  CHECK(!b.parse(flipped));
  for (size_t n = 0; n + 2 < s.size(); n++) CHECK(!b.parse(s.substr(0, n)));
  CHECK(b.get("k") == "kept");
}

TEST(file_atomic_replace_and_recovery) {
  const std::string p = data_path("tmp/t.txt");
  std::string s;
  CHECK(write_file_atomic(p, "one"));
  CHECK(write_file_atomic(p, "two"));
  CHECK(read_file(p, &s, 100) && s == "two");
  CHECK(!file_exists(p + ".new"));
  CHECK(!read_file(p, &s, 2));  // larger than allowed

  // Cut while writing the new file: the old one wins.
  FILE* f = fopen((p + ".new").c_str(), "wb");
  CHECK(f != nullptr);
  if (f) { fputs("par", f); fclose(f); }
  recover_file(p);
  CHECK(read_file(p, &s, 100) && s == "two");
  CHECK(!file_exists(p + ".new"));

  // Cut between the removal and the rename: the new one wins.
  CHECK(rename(p.c_str(), (p + ".new").c_str()) == 0);
  recover_file(p);
  CHECK(read_file(p, &s, 100) && s == "two");
  unlink(p.c_str());
}

TEST(storage_check_passes) {
  StorageReport r;
  storage_check(&r);
  CHECK(r.dirs_ok);
  CHECK(r.write_ok);
  CHECK(r.read_ok);
  CHECK(r.atomic_ok);
  CHECK(r.free_bytes > 0);
}

TEST(log_rotates) {
  const std::string p = data_path("tmp/log.txt");
  log_open(p, 200);
  for (int i = 0; i < 8; i++) {
    LOGI("a line long enough to fill the file quickly, number %d", i);
    log_flush();
  }
  std::string s;
  CHECK(read_file(p, &s, 200));
  CHECK(s.find("number 7") != std::string::npos);
  CHECK(file_exists(p + ".1") && file_exists(p + ".2") && !file_exists(p + ".3"));
  log_open("", 0);
  unlink(p.c_str());
  unlink((p + ".1").c_str());
  unlink((p + ".2").c_str());
}

static void append(void* arg) {
  std::string* s = static_cast<std::string*>(arg);
  *s += char('a' + s->size());
}
TEST(job_queue_runs_everything_in_order) {
  std::string out;
  {
    JobQueue q;
    CHECK(!q.push(append, &out));  // not started
    CHECK(q.start("test"));
    for (int i = 0; i < 20; i++) CHECK(q.push(append, &out));
    q.stop();
    CHECK(!q.push(append, &out));
  }
  CHECK(out == "abcdefghijklmnopqrst");
}

TEST(random_source_works) {
  uint8_t a[5000], b[5000];
  CHECK(platform::random_bytes(a, sizeof a));
  CHECK(platform::random_bytes(b, sizeof b));
  CHECK(memcmp(a, b, sizeof a) != 0);
  int seen[256] = {0}, distinct = 0;
  for (size_t i = 0; i < sizeof a; i++) distinct += seen[a[i]]++ == 0;
  CHECK(distinct > 240);
}

TEST(server_url_is_normalized) {
  std::string u;
  CHECK(normalize_server_url(" Jelly.Example.org/media/ ", &u) && u == "https://jelly.example.org/media");
  CHECK(normalize_server_url("HTTP://192.168.1.10:8096", &u) && u == "http://192.168.1.10:8096");
  CHECK(normalize_server_url("https://a", &u) && u == "https://a");
  const char* bad[] = {"", " ", "https://", "ftp://a", "file:///etc", "https://user:pw@a", "a b", "a?x=1",
                       "a/#f", "a:0", "a:99999", "a:80x", "-a", "https://https://a", "a/\r\nX: 1", "[::1]"};
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) CHECK(!normalize_server_url(bad[i], &u));
}

TEST(url_for_log_hides_secrets) {
  CHECK(url_for_log("https://a/b?ApiKey=SECRET") == "https://a/b");
  CHECK(url_for_log("https://a/b#SECRET") == "https://a/b");
  CHECK(url_for_log("https://me:SECRET@a:1/b@c") == "https://a:1/b@c");
}

TEST(local_addresses) {
  const char* yes[] = {"10.0.0.1", "127.0.0.1", "172.16.0.1", "172.31.255.255", "192.168.1.1", "169.254.1.1", "100.64.0.1"};
  const char* no[] = {"8.8.8.8", "172.32.0.1", "172.15.0.1", "192.169.0.1", "100.128.0.1", "", "10.0.0", "10.0.0.1.evil", "10.0.0.256"};
  for (size_t i = 0; i < sizeof yes / sizeof *yes; i++) CHECK(is_local_ipv4(yes[i]));
  for (size_t i = 0; i < sizeof no / sizeof *no; i++) CHECK(!is_local_ipv4(no[i]));
}

TEST(utf16_round_trip) {
  const std::string s = "h\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x8E\xAC";
  const std::vector<uint16_t> w = utf8_to_utf16(s);
  CHECK(w.size() == 7 && w[1] == 0xE9 && w[3] == 0x20AC && w[5] == 0xD83C && w[6] == 0xDFAC);
  CHECK(utf16_to_utf8(w) == s);
  std::vector<uint16_t> bad(1, 0xD83C);  // half a pair
  CHECK(utf16_to_utf8(bad) == "\xEF\xBF\xBD");
}

TEST(json_quote_escapes) {
  CHECK(json_quote("a\"b\\c\n\x01\xC3\xA9") == "\"a\\\"b\\\\c\\u000a\\u0001\xC3\xA9\"");
}

TEST(wipe_empties) {
  std::string s = "secret";
  wipe(&s);
  CHECK(s.empty());
  wipe(&s);
}

// Answers made to exhaust the memory, or the time of each picture.
TEST(json_is_bounded) {
  std::vector<MediaItem> v;
  int total;
  std::string many = "[";
  for (int i = 0; i < 20000; i++) many += "{\"Id\":\"a\"},";
  CHECK(JellyfinApi::parse_items(many + "{\"Id\":\"a\"}]", &v, &total) && v.size() == 500);
  std::string name = "x";
  for (int i = 0; i < 5000; i++) name += "\xC3\xA9";
  CHECK(JellyfinApi::parse_items("[{\"Id\":\"a\",\"Name\":\"" + name + "\"}]", &v, &total) && v.size() == 1 && v[0].name.size() == 3999);
  std::string values = "[0";
  for (int i = 0; i < 400000; i++) values += ",0";
  CHECK(!JellyfinApi::parse_items(values + "]", &v, &total) && v.empty());
}

TEST(discovery_answers) {
  FoundServer s;
  CHECK(read_discovery_answer("{\"Address\":\"http://192.168.1.85:8096\",\"Id\":\"912d\",\"Name\":\"Salon\",\"EndpointAddress\":null}", &s));
  CHECK(s.url == "http://192.168.1.85:8096" && s.id == "912d" && s.name == "Salon");
  const char* bad[] = {"", "{}", "[]", "Who is JellyfinServer?", "{\"Address\":3}", "{\"Address\":\"192.168.1.85:8096\"}",
                       "{\"Address\":\"file:///etc\"}", "{\"Address\":\"http://user@host\"}", "{\"Address\":\"http://a b\"}"};
  for (const char* b : bad) CHECK(!read_discovery_answer(b, &s));
  CHECK(read_discovery_answer("{\"Address\":\"https://a.org/\",\"Name\":\"\\n\"}", &s) && s.name == "Jellyfin" && s.url == "https://a.org");
  std::string name;
  for (int i = 0; i < 100; i++) name += "\xC3\xA9";
  CHECK(read_discovery_answer("{\"Address\":\"https://a.org\",\"Name\":\"x" + name + "\"}", &s) && s.name.size() == 59);
  CHECK(!read_discovery_answer("{\"Address\":\"http://192.168.1.66/" + std::string(200, 'a') + "\"}", &s));  // the end would be hidden
  CHECK(read_discovery_answer("{\"Address\":\"https://a.org\"}", &s));
  std::vector<FoundServer> list;
  CHECK(add_server(s, &list) && !add_server(s, &list));
  for (int i = 0; i < 20; i++) {
    s.url = "https://a.org/" + std::string(1, char('a' + i));
    add_server(s, &list);
  }
  CHECK(list.size() == 8);
}

TEST(remote_orders) {
  RemoteCommand c;
  int alive = 0;
  const auto parse = [&](const std::string& type, const std::string& data) {
    return parse_remote("{\"MessageId\":\"x\",\"MessageType\":\"" + type + "\",\"Data\":" + data + "}", &c, &alive);
  };
  const std::string id = "0123456789abcdef0123456789abcdef";
  CHECK(!parse("ForceKeepAlive", "45") && alive == 45);
  CHECK(!parse("ForceKeepAlive", "0") && !parse("ForceKeepAlive", "\"9\"") && alive == 45);
  CHECK(parse("Playstate", "{\"Command\":\"Pause\"}") && c.kind == RemoteCommand::kPause);
  CHECK(parse("Playstate", "{\"Command\":\"Seek\",\"SeekPositionTicks\":1200000000}") && c.kind == RemoteCommand::kSeek && c.ms == 120000);
  CHECK(parse("Playstate", "{\"Command\":\"Seek\",\"SeekPositionTicks\":-1e300}") && c.ms == 0);
  CHECK(!parse("Playstate", "{\"Command\":\"Explode\"}") && !parse("Playstate", "[]") && !parse("LibraryChanged", "{}"));
  CHECK(parse("Play", "{\"PlayCommand\":\"PlayNow\",\"ItemIds\":[\"a\",\"01234567-89AB-cdef-0123-456789abcdef\"],\"StartIndex\":1,"
                      "\"StartPositionTicks\":50000000,\"AudioStreamIndex\":2,\"SubtitleStreamIndex\":-1}"));
  CHECK(c.kind == RemoteCommand::kPlay && c.item == id && c.ms == 5000 && c.audio == 2 && c.subtitle == -1);
  CHECK(parse("Play", "{\"PlayCommand\":\"PlayNow\",\"ItemIds\":[\"" + id + "\"],\"SubtitleStreamIndex\":null}"));
  CHECK(c.ms == 0 && c.audio == RemoteCommand::kUnsaid && c.subtitle == RemoteCommand::kUnsaid);
  // Nothing but an identifier may go into an address.
  CHECK(!parse("Play", "{\"PlayCommand\":\"PlayNow\",\"ItemIds\":[\"../../Users?a=0123456789abcdef0123\"]}"));
  CHECK(!parse("Play", "{\"PlayCommand\":\"PlayNow\",\"ItemIds\":[\"" + id + "\"],\"StartIndex\":7}"));
  CHECK(!parse("Play", "{\"PlayCommand\":\"PlayLast\",\"ItemIds\":[\"" + id + "\"]}"));
  CHECK(parse("GeneralCommand", "{\"Name\":\"DisplayMessage\",\"Arguments\":{\"Header\":\"H\",\"Text\":\"T\",\"TimeoutMs\":\"5000\"}}"));
  CHECK(c.kind == RemoteCommand::kMessage && c.title == "H" && c.text == "T" && c.ms == 5000);
  CHECK(!parse("GeneralCommand", "{\"Name\":\"DisplayMessage\",\"Arguments\":{}}"));
  CHECK(parse("GeneralCommand", "{\"Name\":\"SetSubtitleStreamIndex\",\"Arguments\":{\"Index\":\"-1\"}}") && c.kind == RemoteCommand::kSubtitle && c.subtitle == -1);
  CHECK(!parse("GeneralCommand", "{\"Name\":\"SetAudioStreamIndex\",\"Arguments\":{\"Index\":\"-1\"}}"));
  CHECK(!parse("GeneralCommand", "{\"Name\":\"SetAudioStreamIndex\",\"Arguments\":{\"Index\":\"nan\"}}"));
  CHECK(!parse_remote("", &c, &alive) && !parse_remote("[1", &c, &alive) && !parse_remote("[]", &c, &alive));
}

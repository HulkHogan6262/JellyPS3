#include "jellyfin/subtitles.h"
#include "test.h"

static std::string cleaned(const std::string& raw) {
  Cue c;
  return clean_cue(raw, &c) ? c.text : "-";
}

TEST(subtitles_without_markup) {
  CHECK(cleaned("<i>a</i> <font color=\"#fff\">b</font>") == "a b");
  CHECK(cleaned("{\\i1}a{\\i0}\\Nb\\hc") == "a\nb c");
  CHECK(cleaned("1 < 2 & 3 &amp; 4 <3") == "1 < 2 & 3 & 4 <3");
  CHECK(cleaned("{\\p1}m 0 0 l 10 10{\\p0}") == "-" && cleaned("{\\an8}{\\pos(1,2)}") == "-" && cleaned(" \n ") == "-");
  CHECK(cleaned("a {\\i1") == "a" && cleaned("{note} a") == "{note} a" && cleaned("") == "-");
  Cue c;
  CHECK(clean_cue("{\\an8}x", &c) && c.top && clean_cue("{\\an2}x", &c) && !c.top);
  CHECK(cleaned(std::string(100000, 'x')).size() == 500);
}

TEST(subtitles_from_the_server) {
  std::vector<Cue> v;
  CHECK(parse_subtitles("{\"TrackEvents\":[{\"Text\":\"b\",\"StartPositionTicks\":20000000,\"EndPositionTicks\":30000000},"
                        "{\"Text\":\"a\",\"StartPositionTicks\":10000000,\"EndPositionTicks\":15000000},"
                        "{\"Text\":\"x\",\"StartPositionTicks\":5,\"EndPositionTicks\":1},{\"Text\":\"x\",\"StartPositionTicks\":-5,\"EndPositionTicks\":10000},"
                        "{\"Text\":\"x\",\"StartPositionTicks\":1,\"EndPositionTicks\":1e300},{\"Text\":3},7]}", &v));
  CHECK(v.size() == 2 && v[0].text == "a" && v[0].start == 1000 && v[0].end == 1500 && v[1].start == 2000);
  CHECK(!parse_subtitles("", &v) && !parse_subtitles("{}", &v) && !parse_subtitles("[1", &v) && v.empty());
  CHECK(parse_subtitles("{\"TrackEvents\":[]}", &v) && v.empty() && drawable_part(v) == 1);
}

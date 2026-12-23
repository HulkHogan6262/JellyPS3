#include "ui/setup.h"

#include <algorithm>
#include <cmath>

#include "core/version.h"
#include "input/input.h"
#include "network/url.h"
#include "ui/theme.h"
#include "utils/text.h"

void Setup::start(bool first) {
  first_ = first;
  address_.clear();
  if (first) {
    go(kWelcome);
  } else {
    go(kCheck);  // the server first: signing in would fail with a less useful message
    check_ = kAsk;
  }
}

void Setup::signed_in(bool here) { go(here && first_ ? kReady : kOver); }

void Setup::go(Step step) {
  step_ = step;
  row_ = 0;
  found_ = 0;
  moved_ = false;
  search_ = step == kServer;
  check_ = kNone;
}

void Setup::use(const std::string& address) {
  address_ = address;
  refused_ = false;
  go(kCheck);
  check_ = kSet;
}

void Setup::typed(const std::string& address) {
  if (step_ == kServer || step_ == kFailed) use(address);
}

void Setup::server_changed() {
  address_.clear();
  refused_ = false;
  go(kCheck);
  check_ = kAsk;
}

void Setup::server_set(bool accepted) {
  if (accepted) {
    check_ = kAsk;
  } else {
    refused_ = true;
    go(kFailed);
  }
}

std::string Setup::plain_address(const OnlineState& net) const {
  if (refused_ || !url_is_https(net.server) || net.check.error == kApiOk) return "";
  // Not when a certificate is wrong: that server does encrypt, and it may not be the right one.
  if (net.check.error == kApiHttp && (net.check.http == kHttpCertificate || net.check.http == kHttpClock)) return "";
  const std::string rest = net.server.substr(8);
  const std::string host = rest.substr(0, rest.find_first_of(":/"));
  if (!is_local_ipv4(host) && host.find('.') != std::string::npos) return "";
  const bool port = rest.size() > host.size() && rest[host.size()] == ':';
  return "http://" + host + (port ? "" : ":8096") + rest.substr(host.size());
}

std::vector<Setup::Option> Setup::options(const Context& c) const {
  std::vector<Option> v;
  const auto add = [&](Option::Kind kind, const std::string& title, const std::string& detail = "", const std::string& value = "", int language = 0) {
    v.push_back(Option{kind, title, detail, value, language});
  };
  const OnlineState& net = *c.net;
  switch (step_) {
    case kWelcome:
      for (int i = 0; i < kLanguageCount; i++) add(Option::kPickLanguage, tr(Language(i), kStrLanguageName), "", "", i);
      break;
    case kServer:
      for (const FoundServer& s : net.found)
        add(Option::kFound, s.name, (url_is_https(s.url) ? "" : t(c, kStrSetupPlain) + std::string("  ")) + s.url, s.url);
      add(Option::kType, t(c, kStrSetupType), t(c, kStrSetupTypeHint));
      if (c.connected && net.activity != kActDiscover) add(Option::kSearch, t(c, kStrSetupSearchAgain));
      break;
    case kFailed: {
      const std::string plain = plain_address(net);
      if (!plain.empty()) add(Option::kPlain, t(c, kStrSetupUsePlain), t(c, kStrSetupPlain) + std::string("  ") + plain, plain);
      if (!refused_) add(Option::kRetry, t(c, kStrHintRetry));
      add(Option::kType, t(c, kStrHintServer));
      break;
    }
    case kSignIn:
      if (net.activity != kActNone) break;
      add(Option::kQuick, "Quick Connect", t(c, kStrSetupQuickHint));
      add(Option::kPassword, t(c, kStrSetupPassword), t(c, kStrSetupPasswordHint));
      add(Option::kOther, t(c, kStrSetupOther), net.server);
      break;
    case kReady: add(Option::kStart, t(c, kStrSetupStart)); break;
    default: break;
  }
  return v;
}

Setup::Wish Setup::update(uint32_t hit, uint32_t nav, const Context& c, Online* online) {
  const OnlineState& net = *c.net;
  const bool idle = net.activity == kActNone;
  if ((hit & kStart) && step_ != kReady) return kSettings;

  if (step_ == kCheck) {
    if (hit & kCircle) {
      online->cancel();
      go(kServer);
      return kNothing;
    }
    if (check_ == kSet) {
      if (idle) return kUseServer;
      online->cancel();  // the search, whose answer is no longer needed
    } else if (check_ == kAsk) {
      if (idle && online->check()) check_ = kWait;
    } else if (check_ == kWait && idle) {
      go(net.check.ok() ? kSignIn : kFailed);
    }
    return kNothing;
  }
  if (step_ == kServer) {
    if (search_ && idle && c.connected && online->discover()) search_ = false;
    // Servers appear above the other choices.
    if (net.activity == kActDiscover || !net.found.empty()) {
      if (moved_ && net.found.size() > found_) row_ += int(net.found.size() - found_);
      found_ = net.found.size();
    }
  }
  if (step_ == kSignIn && !idle) {
    if (hit & kCircle) online->cancel();
    return kNothing;
  }

  const std::vector<Option> v = options(c);
  const int before = row_, n = int(v.size());
  row_ = std::max(0, std::min(row_ + (nav & kDown ? 1 : 0) - (nav & kUp ? 1 : 0), n - 1));
  if (nav & (kUp | kDown)) moved_ = true;
  if (step_ == kWelcome) {
    if (!moved_) row_ = c.lang;
    language_ = Language(row_);
    if (row_ != before || (hit & kCross)) {
      if (hit & kCross) go(kServer);
      return language_ != c.lang ? kLanguage : kNothing;
    }
    return kNothing;
  }
  if (hit & kCircle) {
    if (step_ == kServer && first_) {
      online->cancel();
      go(kWelcome);
    } else if (step_ == kFailed || step_ == kSignIn) {
      go(kServer);
    }
    return kNothing;
  }
  if (!(hit & kCross) || row_ >= n) return kNothing;
  const Option& o = v[row_];
  switch (o.kind) {
    case Option::kFound:
    case Option::kPlain: use(o.value); break;
    case Option::kType: return c.can_type ? kAskAddress : kNothing;
    case Option::kSearch: go(kServer); break;
    case Option::kRetry:
      go(kCheck);
      check_ = kAsk;
      break;
    case Option::kQuick: online->quick_connect(); break;
    case Option::kPassword: return c.can_type ? kAskName : kNothing;
    case Option::kOther: go(kServer); break;
    case Option::kStart: go(kOver); break;
    default: break;
  }
  return kNothing;
}

void Setup::draw_code(DrawList* l, const Context& c, float y) {
  const float w = kLayoutW - 2 * kMarginX;
  l->round_rect(kMarginX, y, w, 250, 16, kPanel);
  const StringId steps[] = {kStrSetupCode1, kStrSetupCode2, kStrSetupCode3};
  for (int i = 0; i < 3; i++) {
    const float at = y + 34 + i * 66;
    l->disc(kMarginX + 48, at + 20, 20, kAccent);
    l->text(kFontBody, kMarginX + 48, at + 3, format("%d", i + 1), kText, kAlignCenter);
    const std::vector<std::string> lines = l->wrap(kFontBody, t(c, steps[i]), 560, 2);
    float line = lines.size() == 1 ? at + 3 : at - 12;
    for (const std::string& s : lines) {
      l->text(kFontBody, kMarginX + 84, line, s, kText);
      line += 31;
    }
  }
  std::string code = c.net->code;
  if (code.size() == 6) code.insert(3, " ");
  const float x = kLayoutW - kMarginX - 215;
  if (code.empty()) {
    l->text(kFontBody, x, y + 106, t(c, kStrAccConnecting), kMuted, kAlignCenter);
  } else {
    l->text(kFontHero, x, y + 66, code, kText, kAlignCenter);
    l->text(kFontSmall, x, y + 154, t(c, kStrSetupWaiting), kMuted, kAlignCenter);
  }
}

void Setup::draw(DrawList* l, const Context& c) {
  draw_background(l);
  const OnlineState& net = *c.net;
  const float w = kLayoutW - 2 * kMarginX;
  StringId title = kStrSetupWelcome;
  std::string body, trouble;
  switch (step_) {
    case kWelcome: body = t(c, kStrSetupLanguage); break;
    case kServer:
      title = kStrSetupServer;
      body = t(c, !c.connected ? kStrSetupOffline : net.activity == kActDiscover || search_ ? kStrSetupSearching
                  : net.found.empty() ? kStrSetupNoneFound : kStrSetupFound);
      if (!c.connected) trouble.swap(body);
      break;
    case kCheck:
      title = kStrSetupServer;
      body = std::string(t(c, kStrSetupChecking)) + "  " + (address_.empty() ? net.server : address_);
      break;
    case kFailed: {
      title = kStrSetupFailed;
      trouble = refused_ ? t(c, kStrNetBadAddress) : c.error_text(c.lang, net.check);
      const bool reach = net.check.error == kApiHttp && (net.check.http == kHttpDns || net.check.http == kHttpConnect || net.check.http == kHttpTimeout);
      body = refused_ ? address_ : net.server;
      if (!refused_ && reach) body += std::string("\n") + t(c, c.connected ? kStrSetupReach : kStrSetupOffline);
      else if (!refused_ && !plain_address(net).empty()) body += std::string("\n") + t(c, kStrSetupMaybePlain);
      break;
    }
    case kSignIn:
      title = kStrSetupSignIn;
      body = net.info.name.empty() ? net.server : net.server + "  \xE2\x80\xA2  " + net.info.name  /* the address first: the name is what the server says */;
      if (net.activity == kActNone && !net.account.ok() && !(net.account.error == kApiHttp && net.account.http == kHttpCancelled))
        trouble = c.error_text(c.lang, net.account);
      break;
    case kReady:
      title = kStrSetupReady;
      body = net.user_name;
      break;
    default: break;
  }

  const float brand = l->text(kFontTitle, kMarginX, 36, JELLYPS3_NAME, kText);
  l->gradient_h(kMarginX, 80, brand, 4, kViolet, kBlue);
  // Language, server, account.
  const int at = step_ == kWelcome ? 0 : step_ < kSignIn ? 1 : step_ == kSignIn ? 2 : 3;
  for (int i = first_ ? 0 : 1; i < 3; i++) l->round_rect(kLayoutW - kMarginX - (3 - i) * 58, 60, 48, 6, 3, i <= at ? kViolet : kEmpty);

  l->text(kFontHero, kMarginX, 112, l->fit(kFontHero, t(c, title), w), kText);
  float y = 200;
  if (!trouble.empty())
    for (const std::string& s : l->wrap(kFontBody, trouble, w, 2)) {
      l->text(kFontBody, kMarginX, y, s, kBad);
      y += 34;
    }
  for (size_t from = 0; from < body.size();) {
    const size_t end = std::min(body.find('\n', from), body.size());
    for (const std::string& s : l->wrap(kFontBody, body.substr(from, end - from), w, 2)) {
      l->text(kFontBody, kMarginX, y, s, kMuted);
      y += 34;
    }
    from = end + 1;
  }
  if (c.keyboard_error && (step_ == kServer || step_ == kFailed || step_ == kSignIn)) {
    l->text(kFontBody, kMarginX, y, std::string(t(c, kStrKeyboard)) + " : " + t(c, kStrErrKeyboard) + format("  (%08X)", unsigned(c.keyboard_error)), kBad);
    y += 34;
  }
  y += 16;

  if (step_ == kReady) {
    const struct { StringId key, what; } keys[] = {{kStrBtnCross, kStrSetupKeyCross}, {kStrBtnCircle, kStrSetupKeyCircle},
                                                   {kStrBtnTriangle, kStrSetupKeyTriangle}, {kStrBtnArrows, kStrSetupKeyArrows}, {kStrCount, kStrSetupKeyStart}};
    for (const auto& k : keys) {
      const std::string name = k.key == kStrCount ? "START" : t(c, k.key);
      l->round_rect(kMarginX, y, 190, 38, 9, rgb(0x2C2850));
      l->text(kFontSmall, kMarginX + 95, y + 5, name, kText, kAlignCenter);
      l->text(kFontBody, kMarginX + 214, y + 1, l->fit(kFontBody, t(c, k.what), w - 214), kMuted);
      y += 50;
    }
    y += 10;
  }
  if (step_ == kSignIn && net.activity == kActQuickConnect) draw_code(l, c, y);
  else if (step_ == kSignIn && net.activity != kActNone) l->text(kFontBody, kMarginX, y, t(c, kStrAccConnecting), kText);

  const std::vector<Option> v = options(c);
  const float step = 76, room = kHintY - 14 - y;
  const float scroll = std::max(0.0f, std::min(row_ * step - room / 2 + step / 2, v.size() * step - room));
  l->clip(0, y - 1, kLayoutW, y + room);
  for (size_t i = 0; i < v.size(); i++) {
    const float top = y + i * step - scroll;
    if (top + step < y || top > y + room) continue;
    const bool on = int(i) == row_;
    l->round_rect(kMarginX, top, w, step - 10, 12, on ? kAccent : kPanel);
    const bool two = !v[i].detail.empty();
    l->text(kFontBody, kMarginX + 24, top + (two ? 3 : 15), l->fit(kFontBody, v[i].title, w - 48), kText);
    if (two) l->text(kFontSmall, kMarginX + 24, top + 34, l->fit(kFontSmall, v[i].detail, w - 48), on ? kText : kMuted);
  }
  l->no_clip();

  const bool busy = step_ == kCheck || (step_ == kSignIn && net.activity != kActNone);
  const Hint hints[] = {{t(c, kStrBtnCross), t(c, step_ == kWelcome || step_ == kReady ? kStrHintContinue : kStrHintChoose), !busy},
                        {t(c, kStrBtnCircle), t(c, busy ? kStrHintCancel : kStrHintBack), busy || (step_ != kWelcome && step_ != kReady && (first_ || step_ != kServer))},
                        {"START", t(c, kStrHintSettings), step_ != kReady}};
  draw_hints(l, hints, 3);
}

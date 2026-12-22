// What leads from the first launch to the home page: language, server, account. Also shown, from
// the step that is missing, when the console is signed out.
#pragma once
#include <string>
#include <vector>

#include "core/online.h"
#include "renderer/draw_list.h"
#include "ui/i18n.h"

class Setup {
 public:
  enum Step { kWelcome, kServer, kCheck, kFailed, kSignIn, kReady, kOver };
  // What the application does for it.
  enum Wish { kNothing, kLanguage, kAskAddress, kUseServer, kAskName, kSettings };
  struct Context {
    Language lang;
    const OnlineState* net;
    bool connected;           // the console, to a network
    bool can_type;
    uint32_t keyboard_error;
    std::string (*error_text)(Language, const ApiResult&);
  };

  void start(bool first);     // signed out; `first`: no server is known either
  void signed_in(bool here);  // `here`: through these screens
  bool active() const { return step_ != kOver; }
  Step step() const { return step_; }

  Wish update(uint32_t hit, uint32_t nav, const Context& c, Online* online);
  Language language() const { return language_; }
  const std::string& address() const { return address_; }  // for kUseServer, answered by:
  void server_set(bool accepted);
  void typed(const std::string& address);
  void server_changed();      // elsewhere, in the settings: not to be asked again
  void draw(DrawList* l, const Context& c);

 private:
  struct Option {
    enum Kind { kPickLanguage, kFound, kType, kSearch, kRetry, kPlain, kQuick, kPassword, kOther, kStart } kind;
    std::string title, detail;
    std::string value;  // address
    int language;
  };
  std::vector<Option> options(const Context& c) const;
  std::string plain_address(const OnlineState& net) const;  // the same without TLS, when that makes sense
  void go(Step step);
  void use(const std::string& address);
  void draw_code(DrawList* l, const Context& c, float y);
  static const char* t(const Context& c, StringId id) { return tr(c.lang, id); }

  Step step_ = kOver;
  bool first_ = false;
  bool search_ = false;       // to start as soon as possible
  enum { kNone, kSet, kAsk, kWait } check_ = kNone;
  bool refused_ = false;      // the address makes no sense
  bool moved_ = false;        // by the user: the choice then follows the list as it grows
  size_t found_ = 0;
  int row_ = 0;
  Language language_ = kEnglish;
  std::string address_;
};

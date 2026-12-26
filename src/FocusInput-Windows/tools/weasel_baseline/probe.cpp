// 用小狼毫 0.17.4 自带的 rime.dll 对隔离用户目录做行为核对。
// 不加载专注输入法的 TSF，也不打开正在使用的 %AppData%\Rime。
// 头文件是 librime 1.13.1 的 rime_api.h，与 installation.yaml 里的引擎版本一致。

#include "rime_api.h"

#include <windows.h>

#include <chrono>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

constexpr int kReturn = 0xff0d;
constexpr int kBackspace = 0xff08;
constexpr int kPageDown = 0xff56;
constexpr int kPageUp = 0xff55;

const wchar_t* kDll = L"C:\\Program Files\\Rime\\weasel-0.17.4\\rime.dll";
const wchar_t* kDllDir = L"C:\\Program Files\\Rime\\weasel-0.17.4";
const char* kShared = "C:\\Program Files\\Rime\\weasel-0.17.4\\data";
const char* kUser = "C:\\Users\\ExampleUser\\AppData\\Local\\FocusInput\\weasel-official-baseline\\user";
const char* kLog = "C:\\Users\\ExampleUser\\AppData\\Local\\FocusInput\\weasel-official-baseline\\logs";

using Clock = std::chrono::steady_clock;

struct Page {
  int page_no = -1;
  int page_size = 0;
  int highlighted = -1;
  bool last = false;
  std::string preedit;
  std::vector<std::string> texts;
};

std::string Join(const std::vector<std::string>& items) {
  std::string out;
  for (size_t i = 0; i < items.size(); ++i) {
    if (i) out += "|";
    out += items[i];
  }
  return out;
}

bool Same(const std::vector<std::string>& a, const std::vector<std::string>& b) {
  return a == b;
}

class Engine {
 public:
  explicit Engine(std::ofstream& out) : out_(out) {}

  bool Open(bool full_check) {
    SetDllDirectoryW(kDllDir);
    module_ = LoadLibraryW(kDll);
    if (!module_) {
      out_ << "load_library_fail=" << GetLastError() << "\n";
      return false;
    }
    auto get_api = reinterpret_cast<RimeApi* (*)()>(GetProcAddress(module_, "rime_get_api"));
    if (!get_api) {
      out_ << "rime_get_api_missing\n";
      return false;
    }
    api_ = get_api();
    if (RIME_API_AVAILABLE(api_, get_version) && api_->get_version()) {
      out_ << "rime_version=" << api_->get_version() << "\n";
    }
    out_ << "api_data_size=" << api_->data_size << "\n";

    RIME_STRUCT(RimeTraits, traits);
    traits.shared_data_dir = kShared;
    traits.user_data_dir = kUser;
    traits.distribution_name = "Weasel";
    traits.distribution_code_name = "Weasel";
    traits.distribution_version = "0.17.4";
    traits.app_name = "rime.weasel-baseline-probe";
    traits.min_log_level = 1;
    traits.log_dir = kLog;
    auto t0 = Clock::now();
    api_->setup(&traits);
    api_->initialize(&traits);
    out_ << "initialize_ms=" << Elapsed(t0) << "\n";

    t0 = Clock::now();
    const Bool started = api_->start_maintenance(full_check ? True : False);
    api_->join_maintenance_thread();
    out_ << "maintenance_full=" << (full_check ? 1 : 0) << "\n";
    out_ << "maintenance_return=" << (started ? 1 : 0) << "\n";
    out_ << "maintenance_ms=" << Elapsed(t0) << "\n";
    out_.flush();
    return true;
  }

  ~Engine() {
    if (api_) api_->finalize();
    if (module_) FreeLibrary(module_);
  }

  RimeSessionId Session() {
    auto t0 = Clock::now();
    RimeSessionId id = api_->create_session();
    const Bool selected = id && api_->select_schema(id, "rime_ice");
    out_ << "session_ms=" << Elapsed(t0) << " selected=" << (selected ? 1 : 0) << "\n";
    return selected ? id : 0;
  }

  void Close(RimeSessionId id) {
    if (id) api_->destroy_session(id);
  }

  bool Key(RimeSessionId id, int code) { return api_->process_key(id, code, 0) == True; }

  void Type(RimeSessionId id, const char* ascii) {
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(ascii); *p; ++p) Key(id, *p);
  }

  std::string Drain(RimeSessionId id) {
    std::string all;
    RIME_STRUCT(RimeCommit, commit);
    while (api_->get_commit(id, &commit)) {
      if (commit.text) all += commit.text;
      api_->free_commit(&commit);
    }
    return all;
  }

  Page Read(RimeSessionId id) {
    Page page;
    RIME_STRUCT(RimeContext, ctx);
    if (!api_->get_context(id, &ctx)) return page;
    if (ctx.composition.preedit) page.preedit = ctx.composition.preedit;
    page.page_no = ctx.menu.page_no;
    page.page_size = ctx.menu.page_size;
    page.highlighted = ctx.menu.highlighted_candidate_index;
    page.last = ctx.menu.is_last_page == True;
    for (int i = 0; i < ctx.menu.num_candidates; ++i) {
      page.texts.emplace_back(ctx.menu.candidates[i].text ? ctx.menu.candidates[i].text : "");
    }
    api_->free_context(&ctx);
    return page;
  }

  bool SelectOnPage(RimeSessionId id, size_t index) {
    if (!RIME_API_AVAILABLE(api_, select_candidate_on_current_page)) {
      out_ << "select_on_page_unavailable\n";
      return false;
    }
    return api_->select_candidate_on_current_page(id, index) == True;
  }

 private:
  static long long Elapsed(Clock::time_point t0) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
  }

  HMODULE module_ = nullptr;
  RimeApi* api_ = nullptr;
  std::ofstream& out_;
};

void WritePage(std::ofstream& out, const char* name, const Page& page) {
  out << name << "_no=" << page.page_no << " size=" << page.page_size << " last=" << (page.last ? 1 : 0)
      << " preedit=" << page.preedit << " count=" << page.texts.size() << " texts=" << Join(page.texts) << "\n";
}

}  // namespace

int main(int argc, char** argv) {
  const bool full = !(argc > 1 && std::string(argv[1]) == "lazy");
  const std::string out_path = argc > 2 ? argv[2]
                                         : (full ? "C:\\Users\\ExampleUser\\AppData\\Local\\FocusInput\\weasel-official-baseline\\probe-full.txt"
                                                 : "C:\\Users\\ExampleUser\\AppData\\Local\\FocusInput\\weasel-official-baseline\\probe-lazy.txt");
  CreateDirectoryW(L"C:\\Users\\ExampleUser\\AppData\\Local\\FocusInput\\weasel-official-baseline\\logs", nullptr);
  std::ofstream out(out_path, std::ios::binary);
  out << "mode=" << (full ? "full" : "lazy") << "\n";
  out << "dll=C:\\\\Program Files\\\\Rime\\\\weasel-0.17.4\\\\rime.dll\n";
  out << "user=" << kUser << "\n";

  Engine engine(out);
  if (!engine.Open(full)) return 1;
  RimeSessionId id = engine.Session();
  if (!id) {
    out << "session_fail\n";
    return 2;
  }

  engine.Type(id, "nihao");
  Page before_enter = engine.Read(id);
  WritePage(out, "before_enter", before_enter);
  engine.Key(id, kReturn);
  const std::string enter_commit = engine.Drain(id);
  Page after_enter = engine.Read(id);
  out << "enter_commit=" << enter_commit << "\n";
  out << "enter_preedit_after=" << after_enter.preedit << "\n";
  out << "enter_is_raw=" << (enter_commit == "nihao" ? 1 : 0) << "\n";
  out << "enter_is_first_candidate="
      << (!before_enter.texts.empty() && enter_commit == before_enter.texts[0] ? 1 : 0) << "\n";
  engine.Close(id);

  id = engine.Session();
  engine.Type(id, "nihao");
  Page before_space = engine.Read(id);
  engine.Key(id, ' ');
  const std::string space_commit = engine.Drain(id);
  out << "space_commit=" << space_commit << "\n";
  out << "space_matches_first="
      << (!before_space.texts.empty() && space_commit == before_space.texts[0] ? 1 : 0) << "\n";
  engine.Close(id);

  const char* seeds[] = {"yi", "de", "shi", "le", "ma"};
  std::string seed;
  Page page0;
  Page page1;
  for (const char* item : seeds) {
    id = engine.Session();
    engine.Type(id, item);
    Page a = engine.Read(id);
    const bool down = engine.Key(id, kPageDown);
    Page b = engine.Read(id);
    out << "page_try seed=" << item << " key_eaten=" << (down ? 1 : 0) << "\n";
    WritePage(out, "page_try_before", a);
    WritePage(out, "page_try_after", b);
    if (!a.texts.empty() && !Same(a.texts, b.texts)) {
      engine.Key(id, kPageUp);
      Page back = engine.Read(id);
      WritePage(out, "page_up_immediate", back);
      out << "page_up_restores=" << (Same(back.texts, a.texts) ? 1 : 0) << "\n";
      seed = item;
      page0 = a;
      page1 = b;
      engine.Close(id);
      break;
    }
    engine.Close(id);
  }
  out << "page_seed=" << seed << "\n";
  out << "page_texts_changed=" << (!seed.empty() ? 1 : 0) << "\n";

  std::string digit_commit;
  std::string mouse_commit;
  if (!seed.empty() && !page1.texts.empty()) {
    id = engine.Session();
    engine.Type(id, seed.c_str());
    engine.Key(id, kPageDown);
    Page shown = engine.Read(id);
    WritePage(out, "digit_page", shown);
    engine.Key(id, '1');
    digit_commit = engine.Drain(id);
    out << "digit_commit=" << digit_commit << "\n";
    out << "digit_matches_shown=" << (!shown.texts.empty() && digit_commit == shown.texts[0] ? 1 : 0) << "\n";
    out << "digit_matches_previous_page=" << (!page0.texts.empty() && digit_commit == page0.texts[0] ? 1 : 0)
        << "\n";
    engine.Close(id);

    id = engine.Session();
    engine.Type(id, seed.c_str());
    engine.Key(id, kPageDown);
    Page shown_mouse = engine.Read(id);
    WritePage(out, "mouse_page", shown_mouse);
    const bool selected = engine.SelectOnPage(id, 0);
    mouse_commit = engine.Drain(id);
    out << "mouse_api_called=" << (selected ? 1 : 0) << "\n";
    out << "mouse_commit=" << mouse_commit << "\n";
    out << "mouse_matches_shown="
        << (!shown_mouse.texts.empty() && mouse_commit == shown_mouse.texts[0] ? 1 : 0) << "\n";
    out << "mouse_matches_digit=" << (mouse_commit == digit_commit && !digit_commit.empty() ? 1 : 0) << "\n";
    engine.Close(id);

  }

  id = engine.Session();
  engine.Type(id, "nihao");
  engine.Key(id, ' ');
  const std::string cont1 = engine.Drain(id);
  engine.Type(id, "shijie");
  engine.Key(id, ' ');
  const std::string cont2 = engine.Drain(id);
  out << "continuous=" << cont1 << "|" << cont2 << "\n";
  engine.Close(id);

  id = engine.Session();
  engine.Type(id, "xiaomi");
  Page url_word = engine.Read(id);
  WritePage(out, "url_before_dot", url_word);
  engine.Key(id, '.');
  const std::string url_dot = engine.Drain(id);
  Page url_after = engine.Read(id);
  out << "url_dot_commit=" << url_dot << "\n";
  WritePage(out, "url_after_dot", url_after);
  engine.Type(id, "com");
  engine.Key(id, kReturn);
  const std::string url_rest = engine.Drain(id);
  Page url_end = engine.Read(id);
  out << "url_rest_commit=" << url_rest << "\n";
  out << "url_end_preedit=" << url_end.preedit << "\n";
  engine.Close(id);

  id = engine.Session();
  engine.Type(id, "xiaomi");
  engine.Key(id, '.');
  engine.Drain(id);
  engine.Type(id, "com");
  for (int i = 0; i < 4; ++i) engine.Key(id, kBackspace);
  Page url_back = engine.Read(id);
  WritePage(out, "url_backspace", url_back);
  engine.Close(id);

  id = engine.Session();
  engine.Key(id, '.');
  const std::string dot = engine.Drain(id);
  out << "empty_dot_commit=" << dot << "\n";
  engine.Close(id);

  id = engine.Session();
  engine.Key(id, ',');
  out << "empty_comma_commit=" << engine.Drain(id) << "\n";
  engine.Close(id);

  const char* urls[] = {
      "xiaomi.com", "xiaomi.cn/1", "www.baidu.com", "chat.openai.com",
      "github.com/rime/weasel", "example.com/a?b=1&c=2"};
  for (const char* raw : urls) {
    id = engine.Session();
    std::string sofar;
    int display_ok = 1;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(raw); *p; ++p) {
      sofar.push_back(static_cast<char>(*p));
      engine.Key(id, *p);
      const std::string mid = engine.Drain(id);
      Page step = engine.Read(id);
      const bool expect_raw = sofar.find('.') != std::string::npos;
      if (!mid.empty() || (expect_raw && step.preedit != sofar)) display_ok = 0;
      out << "url_step target=" << raw << " sofar=" << sofar << " preedit=" << step.preedit
          << " commit=" << mid << "\n";
    }
    engine.Key(id, kReturn);
    const std::string got = engine.Drain(id);
    out << "url_case target=" << raw << " commit=" << got << " display_ok=" << display_ok
        << " commit_ok=" << (got == raw ? 1 : 0) << "\n";
    engine.Close(id);
  }

  id = engine.Session();
  engine.Type(id, "xiaomi.com");
  for (int i = 0; i < 4; ++i) engine.Key(id, kBackspace);
  Page back_pinyin = engine.Read(id);
  WritePage(out, "url_back_to_pinyin", back_pinyin);
  const int restored = 0;
  int has_xiaomi = 0;
  for (const auto& text : back_pinyin.texts) {
    if (text == "小米") has_xiaomi = 1;
  }
  out << "url_back_has_xiaomi=" << has_xiaomi << " restored_flag=" << restored << "\n";
  engine.Key(id, kReturn);
  engine.Drain(id);
  engine.Close(id);

  id = engine.Session();
  engine.Type(id, "xiaomi.com");
  engine.Key(id, 0xff1b);
  const std::string esc_commit = engine.Drain(id);
  Page esc_page = engine.Read(id);
  out << "url_esc_commit=" << esc_commit << " preedit=" << esc_page.preedit
      << " count=" << esc_page.texts.size() << "\n";
  engine.Close(id);

  id = engine.Session();
  engine.Type(id, "nihao");
  engine.Key(id, ' ');
  const std::string hello = engine.Drain(id);
  engine.Key(id, '.');
  const std::string hello_dot = engine.Drain(id);
  out << "after_commit_dot=" << hello << "|" << hello_dot << "\n";
  engine.Close(id);

  out << "done=1\n";
  std::cout << "wrote " << out_path << "\n";
  return 0;
}

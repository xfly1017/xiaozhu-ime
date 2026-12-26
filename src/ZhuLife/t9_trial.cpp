#include <rime_api.h>
#include "t9_processor.h"
#include <iostream>
extern "C" __declspec(dllexport) int trial(const char* shared, const char* user) {
  auto a = rime_get_api();
  RIME_STRUCT(RimeTraits, t);
  t.shared_data_dir = shared;
  t.user_data_dir = user;
  t.app_name = "rime.trial";
  t.min_log_level = 2;
  t.log_dir = "";
  a->setup(&t);
  a->initialize(&t);
  a->start_maintenance(true);
  a->join_maintenance_thread();
  auto s = a->create_session();
  if (!a->select_schema(s, "t9")) return 2;
  auto p = rime::T9ProcessorRequire();
  if (!p) return 3;
  auto show = [&](const char* stage, std::string target) {
    p->FlushRimeInput();
    std::cout << stage << " raw=" << a->get_input(s) << std::endl;
    RimeCandidateListIterator it{};
    bool found = false;
    if (a->candidate_list_begin(s, &it)) {
      while (a->candidate_list_next(&it) && it.index < 500) {
        if (it.index < 4 || it.candidate.text == target)
          std::cout << it.index << " " << it.candidate.text << std::endl;
        if (it.candidate.text == target) { found = true; break; }
      }
      a->candidate_list_end(&it);
    }
    return found;
  };
  for (char c : std::string("94694664")) {
    a->process_key(s, c, 0);
    p->FlushRimeInput();
  }
  show("digits", "");
  p->SelectPinyinDirect("yin", 3);
  bool ok = show("confirm", "殷") && std::string(a->get_input(s)) == "yin'94664";
  a->process_key(s, 0xff08, 0);
  show("undo", "");
  ok &= std::string(a->get_input(s)) == "94694664";
  p->SelectPinyinDirect("yin", 3);
  ok &= show("retry", "殷");
  if (ok) {
    auto pick = [&]() {
      bool full = p->SelectCandidate("yin", "殷", 1);
      p->FlushRimeInput();
      auto tail = p->GetRemainingDigits();
      std::cout << "full=" << full << " remaining=" << tail << std::endl;
      if (full || tail != "94664") return false;
      if (tail != a->get_input(s)) a->set_input(s, tail.c_str());
      return show("tail", "重") && std::string(a->get_input(s)) == tail;
    };
    ok = pick();
    if (ok) {
      a->process_key(s, 0xff08, 0);
      ok = show("undo-choice", "殷") && p->GetAndConsumeUndoneRightCommitCount() == 1;
      ok = ok && pick() && p->SelectCandidate("zhong", "重", 1);
      std::cout << "full sequence=" << ok << std::endl;
    }
  }
  a->destroy_session(s);
  a->finalize();
  return ok ? 0 : 4;
}

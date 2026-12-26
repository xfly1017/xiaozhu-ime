#pragma once
#include "ui/CandidateWindow.h"
#include <ResponseParser.h>

class ClassicCandidates : public focus::ICandidateWindowSink {
 public:
  focus::CandidateListViewModel model;
  focus::CandidateWindow window;
  RECT caret{};
  bool active = false;
  std::function<void(size_t)> pick;
  std::function<void(size_t)> keyboardPick;
  bool pickingByKey = false;
  std::function<void()> settings;

  bool Create(HINSTANCE module, HWND parent) {
    window.SetSink(this);
    return window.alive() || window.Create(module, parent);
  }
  void Position() {
    window.PositionAtCaret(caret, focus::WindowPlacement::kAuto);
  }
  void OnCandidatePicked(uint32_t i) override {
    if (pickingByKey && keyboardPick) keyboardPick(i);
    else if (pick) pick(i);
  }
  void OnPageRequested(bool next) override { window.MoveRow(next ? 1 : -1); }
  void OnSettingsRequested() override { if (settings) settings(); }
  bool Key(UINT key, bool release) {
    if (!active || !window.visible()) return false;
    if (key==VK_PRIOR) key=VK_UP;
    if (key==VK_NEXT) key=VK_DOWN;
    if (key==VK_DOWN || key==VK_UP) {
      if (!release) {
        window.MoveRow(key==VK_UP ? -1 : 1);
        Position();
      }
      return true;
    }
    if (key >= VK_NUMPAD1 && key <= VK_NUMPAD9)
      key = '0' + key - VK_NUMPAD0;
    if (key>='1' && key<='9') {
      if (!release) {
        pickingByKey = true;
        window.PickByDisplayIndex(key-'0');
        pickingByKey = false;
      }
      return true;
    }
    if (key==VK_SPACE && window.highlighted()!=0) {
      if (!release) OnCandidatePicked(window.highlighted());
      return true;
    }
    return false;
  }
  void Reset() {
    active = false;
    window.Show(false);
    model.Clear();
  }
  focus::EngineSnapshot cached;
  bool more = false, batched = false;
  void Load(weasel::Client& client) {
    if (!active || !more ||
        !client.ProcessKeyEvent(weasel::KeyEvent(weasel::kCandidateBatch,batched))) return;
    weasel::Context extra;
    weasel::Config config;
    weasel::Status status;
    std::wstring commit;
    weasel::ResponseParser parser(&commit,&extra,&status,&config);
    more = false;
    if (!client.GetResponseData(std::ref(parser)) || !commit.empty() ||
        extra.cinfo.currentPage != cached.page_index || extra.cinfo.empty()) return;
    AcceptBatch(extra);
  }
  void AcceptBatch(const weasel::Context& extra) {
    auto& items = cached.candidates;
    if (!batched) {
      if (extra.cinfo.candies.size() < items.size()) return;
      for (size_t i=0; i<items.size(); ++i)
        if (items[i].text != extra.cinfo.candies[i].str) return;
      items.clear();
    }
    for (auto& item : extra.cinfo.candies) {
      focus::CandidateViewItem v;
      v.text = item.str;
      v.page_index = static_cast<uint32_t>(items.size());
      v.global_index = cached.page_index * 5 + v.page_index;
      items.push_back(std::move(v));
    }
    batched = true;
    more = !extra.cinfo.is_last_page;
    cached.is_last_page = !more;
    const auto previous = window.highlighted();
    model.UpdateFromSnapshot(cached);
    model.SetHighlighted(previous);
    window.appending = true;
    window.SetViewModel(&model,false);
    window.appending = false;
  }
  void Update(weasel::Client& client, const weasel::Context& ctx) {
    auto info = &ctx.cinfo;
    more = !info->is_last_page;
    batched = false;
    window.load_more = [this, &client]() { Load(client); };
    focus::EngineSnapshot snap;
    snap.composition=ctx.preedit.str.empty()? L" " : ctx.preedit.str;
    snap.page_index=info->currentPage;
    snap.page_size=5;
    snap.is_last_page=info->is_last_page;
    for (auto& item : info->candies) {
      focus::CandidateViewItem v;
      v.text=item.str;
      v.page_index=static_cast<uint32_t>(snap.candidates.size());
      v.global_index=snap.page_index*5+v.page_index;
      snap.candidates.push_back(std::move(v));
    }
    const auto previous=window.highlighted();
    cached = std::move(snap);
    model.UpdateFromSnapshot(cached);
    if (previous<model.size()) model.SetHighlighted(previous);
    window.SetViewModel(&model,false);
    active=true;
    Position();
  }
};

#include "ui/CandidatePresenter.h"

namespace focus {

void EngineSnapshotBuilder::FillPaging(const CandidateList& list,
                                       EngineSnapshot* out) {
  if (out == nullptr) return;
  out->page_index = static_cast<uint32_t>(list.page());
  out->page_size = static_cast<uint32_t>(list.page_size());
  out->total_count = static_cast<uint32_t>(list.total());
}

EngineSnapshot EngineSnapshotBuilder::Build(EngineSession& session) {
  EngineSnapshot snap;

  // 组合串（preedit）
  snap.composition = session.CompositionText();
  snap.schema_id = session.SchemaId();

  // 当前页候选
  const CandidateList list = session.Candidates(true);
  FillPaging(list, &snap);

  const auto& items = list.items();
  snap.candidates.reserve(items.size());
  for (size_t i = 0; i < items.size(); ++i) {
    CandidateViewItem v;
    // ⚠️ Candidate 里的 text/comment 已是 std::wstring（引擎适配层
    //    在 Candidates() 内就完成了 UTF-8→UTF-16 深拷贝），
    //    这里再拷贝一次到 ViewModel 是为了切断两者生命周期耦合。
    v.text = items[i].text;
    v.comment = items[i].comment;
    v.page_index = static_cast<uint32_t>(i);
    v.display_index = static_cast<uint32_t>(items[i].index);
    // 引擎给了 index（0 表示不展示），所以是「已指定」。
    v.display_assigned = true;
    // 全局索引 = 页号 * 每页条数 + 页内位置
    v.global_index = static_cast<uint32_t>(list.page() * list.page_size() + i);
    v.selectable = true;
    snap.candidates.push_back(std::move(v));
  }

  // 待上屏文本：Commit() 会取走引擎侧的 commit 内容，
  // 所以这里先peek（session 已有 commit 时才取）。
  // 注意：不能在这里调 Commit()，那会消费掉引擎状态。
  // 上屏文本由调用方在拿到 KeyResult::kCommit 时填充。
  return snap;
}

bool SyncViewModel(EngineSession& session, CandidateListViewModel* model,
                   IHostCallback* host) {
  if (model == nullptr) return false;

  const bool had_content = model->visible();
  EngineSnapshot snap = EngineSnapshotBuilder::Build(session);

  const bool had_pending = model->has_pending_commit();
  const std::wstring pending_before = model->pending_commit();

  model->UpdateFromSnapshot(snap);

  // 宿主回调
  if (host != nullptr) {
    if (model->visible()) {
      host->OnCompositionChanged();
    } else if (had_content && !model->visible()) {
      host->OnCandidateWindowClosed();
    }
  }

  (void)had_pending;
  (void)pending_before;
  return model->visible();
}

}  // namespace focus
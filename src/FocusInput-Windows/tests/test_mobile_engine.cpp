#include "tests/test_framework.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <windows.h>

#include "engine/EngineAdapter.h"

using namespace focus;

TEST(MobileEngine, DirectArithmeticCommitsWithoutChineseLearning) {
  namespace fs = std::filesystem;
  const auto user = fs::temp_directory_path() / (L"focus-arithmetic-test-" + std::to_wstring(GetCurrentProcessId()));
  EXPECT_FALSE(fs::exists(user)); if (fs::exists(user)) return;
  fs::create_directory(user);
  EngineConfig config;
  config.app_dir = (fs::path(__FILE__).parent_path().parent_path()/L"resources"/L"dictionary").wstring();
  config.user_dir = user.wstring();
  auto engine = EngineAdapter::Create(config);
  EXPECT_TRUE(engine.ok()); if (!engine.ok()) return;
  EXPECT_TRUE(engine.value().Initialize().ok());
  auto session = engine.value().CreateSession();
  EXPECT_TRUE(session.ok()); if (!session.ok()) return;
  for (char c : std::string("1+2")) session.value()->ProcessInputKey(InputKey::FromChar(c, c));
  EXPECT_TRUE(session.value()->CompositionText() == L"1+2");
  const auto list = session.value()->Candidates(true);
  EXPECT_TRUE(list.size() == 2);
  if (list.size() == 2) EXPECT_TRUE(list.items()[0].text == L"3");
  const auto committed = session.value()->Commit();
  EXPECT_TRUE(committed.ok());
  if (committed.ok()) EXPECT_TRUE(committed.value() == L"3");
  EXPECT_FALSE(session.value()->has_composition());
  for (char c : std::string("huoxuan")) session.value()->ProcessInputKey(InputKey::FromChar(c, c));
  InputKey left; left.vkey = VK_LEFT;
  for (int i = 0; i < 5; ++i) session.value()->ProcessInputKey(left);
  EXPECT_TRUE(session.value()->CompositionCursor() == 2);
  InputKey back; back.vkey = VK_BACK;
  session.value()->ProcessInputKey(back);
  InputKey right; right.vkey = VK_RIGHT;
  session.value()->ProcessInputKey(right);
  session.value()->ProcessInputKey(InputKey::FromChar('u', 'u'));
  EXPECT_TRUE(session.value()->CompositionText() == L"houxuan");
  session.value()->CancelComposition();
  EXPECT_FALSE(fs::exists(user / L"learning-v1.tsv"));
  for (char c : std::string("8miao")) session.value()->ProcessInputKey(InputKey::FromChar(c, c));
  EXPECT_TRUE(session.value()->CompositionText() == L"8miao");
  auto mixed = session.value()->Candidates(true);
  EXPECT_FALSE(mixed.items().empty());
  if (!mixed.items().empty()) EXPECT_TRUE(mixed.items()[0].text == L"8秒");
  bool selected_number = false;
  for (size_t i = 0; i < mixed.items().size(); ++i) {
    EXPECT_FALSE(mixed.items()[i].text == L"太庙");
    if (mixed.items()[i].text == L"8") {
      selected_number = session.value()->SelectCandidate(i).ok(); break;
    }
  }
  EXPECT_TRUE(selected_number);
  if (selected_number) {
    EXPECT_TRUE(session.value()->has_composition());
    session.value()->ProcessInputKey(back);
    EXPECT_TRUE(session.value()->CompositionText() == L"8miao");
  }
  const auto mixed_commit = session.value()->Commit();
  EXPECT_TRUE(mixed_commit.ok());
  if (mixed_commit.ok()) EXPECT_TRUE(mixed_commit.value() == L"8秒");
  session.value().reset(); engine.value().Shutdown();
  std::error_code error; fs::remove_all(user, error);
}

TEST(MobileEngine, VisibleFeedbackPersistsWithoutChangingSelectedWord) {
  namespace fs=std::filesystem;
  const auto user=fs::temp_directory_path()/(L"focus-feedback-test-"+std::to_wstring(GetCurrentProcessId()));
  EXPECT_FALSE(fs::exists(user)); if(fs::exists(user)) return;
  fs::create_directory(user);
  EngineConfig config;
  config.app_dir=(fs::path(__FILE__).parent_path().parent_path()/L"resources"/L"dictionary").wstring();
  config.user_dir=user.wstring();
  auto made=EngineAdapter::Create(config); EXPECT_TRUE(made.ok()); if(!made.ok()) return;
  auto& engine=made.value(); EXPECT_TRUE(engine.Initialize().ok());
  auto session=engine.CreateSession(); EXPECT_TRUE(session.ok()); if(!session.ok()) return;
  auto type=[&]() { for(char c:std::string("ni")) session.value()->ProcessInputKey(InputKey::FromChar(c,c)); };
  type(); auto list=session.value()->Candidates(true); EXPECT_TRUE(list.size()>1);
  if(list.size()>1) {
    const auto wanted=list.items()[1].text;
    session.value()->RecordCandidateFeedback(1,{0});
    session.value()->RecordCandidateFeedback(1,{0});
    const auto picked=session.value()->SelectVisibleCandidate(1,{0});
    EXPECT_TRUE(picked.ok()); if(picked.ok()) EXPECT_TRUE(picked.value()==wanted);
    const auto path=user/L"candidate-feedback-v1.tsv";
    EXPECT_TRUE(fs::exists(path));
    auto read=[&]() { std::ifstream file(path,std::ios::binary); return std::string(std::istreambuf_iterator<char>{file},{}); };
    const auto snapshot=read(); EXPECT_TRUE(snapshot.find("\t3\n")!=std::string::npos);
    session.value()->CancelComposition(); session.value().reset(); engine.Shutdown();
    EXPECT_TRUE(engine.Initialize().ok()); session=engine.CreateSession(); EXPECT_TRUE(session.ok());
    if(session.ok()) {
      type(); EXPECT_TRUE(session.value()->Candidates(true).items()[0].text==wanted);
      session.value()->SetOption("learning_enabled",false);
      session.value()->SelectVisibleCandidate(1,{0});
      EXPECT_TRUE(read()==snapshot);
    }
  }
  session.value().reset(); engine.Shutdown();
  std::error_code error; fs::remove_all(user,error);
}

TEST(MobileEngine, NaturalCharacterFallbackAndPersonalCorrectionPersist) {
  namespace fs = std::filesystem;
  const auto shared = fs::path(__FILE__).parent_path().parent_path() / L"resources" / L"dictionary";
  const auto user = fs::temp_directory_path() /
      (L"focus-correction-test-" + std::to_wstring(::GetCurrentProcessId()));
  EXPECT_FALSE(fs::exists(user));
  if (fs::exists(user)) return;
  fs::create_directory(user);
  EngineConfig config; config.app_dir = shared.wstring(); config.user_dir = user.wstring();
  auto created = EngineAdapter::Create(config); EXPECT_TRUE(created.ok());
  if (!created.ok()) return;
  auto& engine = created.value(); EXPECT_TRUE(engine.Initialize().ok());
  auto session = engine.CreateSession(); EXPECT_TRUE(session.ok());
  if (!session.ok()) return;
  auto type = [&](const std::string& code) {
    for (char c : code) session.value()->ProcessInputKey(InputKey::FromChar(c, c));
  };
  auto pick = [&](const std::wstring& text) {
    auto list = session.value()->Candidates();
    for (size_t i = 0; i < list.items().size(); ++i)
      if (list.items()[i].text == text) return session.value()->SelectCandidate(i).ok();
    return false;
  };
  type("wangji"); EXPECT_FALSE(pick(L"逐字选"));
  EXPECT_TRUE(session.value()->CompositionText() == L"wangji");
  EXPECT_TRUE(pick(L"王"));
  EXPECT_TRUE(session.value()->CompositionText() == L"王ji");
  InputKey backspace; backspace.vkey = VK_BACK;
  session.value()->ProcessInputKey(backspace);
  EXPECT_TRUE(session.value()->CompositionText() == L"wangji");
  session.value()->CancelComposition();
  for (int i = 0; i < 3; ++i) {
    type("meiyuo");
    auto list = session.value()->Candidates();
    EXPECT_FALSE(list.items().empty());
    if (!list.items().empty()) EXPECT_TRUE(list.items()[0].text != L"没有〔纠错〕");
    session.value()->ProcessInputKey(backspace); session.value()->ProcessInputKey(backspace);
    type("ou"); EXPECT_TRUE(pick(L"没有"));
    EXPECT_FALSE(session.value()->has_composition());
  }
  type("meiyuo");
  EXPECT_TRUE(session.value()->Candidates().items()[0].text == L"没有");
  session.value()->CancelComposition(); session.value().reset(); engine.Shutdown();
  EXPECT_TRUE(fs::exists(user / L"corrections-v1.tsv"));
  std::ifstream file(user / L"corrections-v1.tsv", std::ios::binary);
  const std::string snapshot(std::istreambuf_iterator<char>{file}, {});
  file.close();
  EXPECT_TRUE(snapshot.find("yuo\tyou\t3") != std::string::npos);
  EXPECT_TRUE(snapshot.find("没有") == std::string::npos);
  EXPECT_TRUE(engine.Initialize().ok());
  session = engine.CreateSession(); EXPECT_TRUE(session.ok());
  type("meiyuo");
  EXPECT_TRUE(session.value()->Candidates().items()[0].text == L"没有");
  session.value()->CancelComposition();
  session.value()->SetOption("learning_enabled", false);
  type("chneg"); session.value()->ProcessInputKey(backspace);
  session.value()->ProcessInputKey(backspace); session.value()->ProcessInputKey(backspace);
  type("eng"); EXPECT_TRUE(pick(L"成"));
  session.value().reset(); engine.Shutdown();
  std::ifstream disabled(user / L"corrections-v1.tsv", std::ios::binary);
  EXPECT_TRUE(std::string(std::istreambuf_iterator<char>{disabled}, {}) == snapshot);
  disabled.close();
  fs::remove(user / L"corrections-v1.tsv"); fs::remove(user / L"learning-v1.tsv"); fs::remove(user);
}

TEST(MobileEngine, ConfirmedTranspositionSurvivesContinuedTyping) {
  namespace fs = std::filesystem;
  const auto user = fs::temp_directory_path() /
      (L"focus-correction-continuity-" + std::to_wstring(::GetCurrentProcessId()));
  EXPECT_FALSE(fs::exists(user));
  if (fs::exists(user)) return;
  fs::create_directory(user);
  {
    std::ofstream file(user / L"corrections-v1.tsv", std::ios::binary);
    file << "focus-corrections-v1\nyuo\tyou\t3\n";
  }
  EngineConfig config;
  config.app_dir = (fs::path(__FILE__).parent_path().parent_path() / L"resources/dictionary").wstring();
  config.user_dir = user.wstring();
  auto created = EngineAdapter::Create(config);
  EXPECT_TRUE(created.ok());
  if (!created.ok()) return;
  auto& engine = created.value();
  EXPECT_TRUE(engine.Initialize().ok());
  for (const auto& ending : std::vector<std::pair<std::string, std::wstring>>{
      {"le", L"我现在没有了"}, {"xiangfa", L"我现在没有想法"}}) {
    auto session = engine.CreateSession();
    EXPECT_TRUE(session.ok());
    if (!session.ok()) continue;
    for (char c : std::string("woxianzaimeiyuo"))
      session.value()->ProcessInputKey(InputKey::FromChar(c, c));
    auto before = session.value()->Candidates();
    EXPECT_FALSE(before.empty());
    if (!before.empty()) EXPECT_TRUE(before.items()[0].text == L"我现在没有");
    for (char c : ending.first) session.value()->ProcessInputKey(InputKey::FromChar(c, c));
    auto after = session.value()->Candidates();
    EXPECT_FALSE(after.empty());
    if (!after.empty()) EXPECT_TRUE(after.items()[0].text == ending.second);
    InputKey back; back.vkey = VK_BACK;
    for (size_t i = 0; i < ending.first.size(); ++i) session.value()->ProcessInputKey(back);
    auto restored = session.value()->Candidates();
    EXPECT_FALSE(restored.empty());
    if (!restored.empty()) EXPECT_TRUE(restored.items()[0].text == L"我现在没有");
  }
  engine.Shutdown();
  fs::remove(user / L"corrections-v1.tsv");
  fs::remove(user / L"learning-v1.tsv");
  fs::remove(user);
}

TEST(MobileEngine, PackagedWordModelUsesSelectedContextAndUndo) {
  namespace fs = std::filesystem;
  const fs::path shared = fs::path(__FILE__).parent_path().parent_path() / L"resources" / L"dictionary";
  EXPECT_TRUE(fs::exists(shared / L"word-model.bin"));
  for (const auto& item : std::vector<std::pair<std::string, std::wstring>>{
       {"juliyoudianyuan", L"距离"}, {"fujinyoudianyuan", L"附近"}}) {
    const bool distance = item.second == L"距离";
    const fs::path user = fs::temp_directory_path() /
        (L"focus-word-context-" + std::to_wstring(::GetCurrentProcessId()) +
         (distance ? L"-distance" : L"-nearby"));
    EXPECT_FALSE(fs::exists(user));
    if (fs::exists(user)) return;
    fs::create_directory(user);
    EngineConfig config;
    config.app_dir = shared.wstring();
    config.user_dir = user.wstring();
    auto created = EngineAdapter::Create(config);
    EXPECT_TRUE(created.ok());
    if (!created.ok()) return;
    auto& engine = created.value();
    EXPECT_TRUE(engine.Initialize().ok());
    auto session = engine.CreateSession();
    EXPECT_TRUE(session.ok());
    if (!session.ok()) return;
    for (char c : item.first) session.value()->ProcessInputKey(InputKey::FromChar(c, c));
    auto select_prefix = [&]() {
      const auto candidates = session.value()->Candidates();
      size_t index = 0;
      while (index < candidates.items().size() && candidates.items()[index].text != item.second) ++index;
      EXPECT_TRUE(index < candidates.items().size());
      auto result = session.value()->SelectCandidate(index);
      EXPECT_TRUE(result.ok());
    };
    select_prefix();
    EXPECT_TRUE(session.value()->CompositionText() == item.second + L"youdianyuan");
    auto candidates = session.value()->Candidates();
    EXPECT_FALSE(candidates.empty());
    if (!candidates.empty()) EXPECT_TRUE(candidates.items()[0].text == (distance ? L"有点远" : L"有电源"));
    InputKey backspace; backspace.vkey = VK_BACK;
    EXPECT_TRUE(session.value()->ProcessInputKey(backspace).ok());
    std::wstring raw(item.first.begin(), item.first.end());
    EXPECT_TRUE(session.value()->CompositionText() == raw);
    select_prefix();
    InputKey space; space.vkey = VK_SPACE;
    auto commit = session.value()->ProcessInputKey(space);
    EXPECT_TRUE(commit.ok());
    if (commit.ok()) EXPECT_TRUE(commit.value().commit_text == (distance ? L"距离有点远" : L"附近有电源"));
    EXPECT_FALSE(session.value()->has_composition());
    session.value().reset(); engine.Shutdown();
    fs::remove(user / L"learning-v1.tsv");
    fs::remove(user);
  }
}

TEST(MobileEngine, CandidateAndLearningPersist) {
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() /
      (L"focus-mobile-engine-test-" + std::to_wstring(::GetCurrentProcessId()));
  const fs::path shared = root / L"shared";
  const fs::path user = root / L"user";
  std::error_code error;
  if (fs::exists(root)) return;
  fs::create_directories(shared, error);
  EXPECT_FALSE(static_cast<bool>(error));
  if (error) return;

  for (const char* name : {"focus_aosp.dict.yaml", "focus_general.dict.yaml",
                           "focus_shared.dict.yaml"}) {
    std::ofstream file(shared / name, std::ios::binary);
    file << "---\nname: test\n...\n"
            "你好\tni hao\t1000\n"
            "你号\tni hao\t900\n"
            "你在\tni zai\t800\n"
            "你去\tni qu\t800\n"
            "哪里\tna li\t800\n"
            "啊\ta\t700\n"
            "是\tshi\t700\n";
  }
  {
    std::ofstream account(user / L"learning-account-v1.tsv", std::ios::binary);
    account << "focus-learning-v1\nS\t远程词\t3\n";
  }

  EngineConfig config;
  config.app_dir = shared.wstring();
  config.user_dir = user.wstring();
  auto created = EngineAdapter::Create(config);
  EXPECT_TRUE(created.ok());
  if (!created.ok()) return;
  auto& engine = created.value();
  EXPECT_TRUE(engine.Initialize().ok());
  auto session = engine.CreateSession();
  EXPECT_TRUE(session.ok());
  if (!session.ok()) return;
  for (const char c : std::string("nihao")) {
    auto result = session.value()->ProcessInputKey(InputKey::FromChar(c, c));
    EXPECT_TRUE(result.ok());
  }
  EXPECT_TRUE(session.value()->has_composition());
  auto candidates = session.value()->Candidates();
  EXPECT_FALSE(candidates.empty());
  if (!candidates.empty()) EXPECT_TRUE(candidates.items()[0].text == L"你好");
  auto chosen = session.value()->SelectCandidate(0);
  EXPECT_TRUE(chosen.ok());
  if (chosen.ok()) EXPECT_TRUE(chosen.value() == L"你好");
  EXPECT_FALSE(session.value()->has_composition());
  EXPECT_TRUE(fs::exists(user / L"learning-v1.tsv"));
  for (const char c : std::string("nihao"))
    session.value()->ProcessInputKey(InputKey::FromChar(c, c));
  InputKey enter;
  enter.vkey = VK_RETURN;
  auto raw_commit = session.value()->ProcessInputKey(enter);
  EXPECT_TRUE(raw_commit.ok());
  if (raw_commit.ok()) EXPECT_TRUE(raw_commit.value().commit_text == L"nihao");
  EXPECT_FALSE(session.value()->has_composition());
  for (const char c : std::string("nihao"))
    session.value()->ProcessInputKey(InputKey::FromChar(c, c));
  InputKey space;
  space.vkey = VK_SPACE;
  auto candidate_commit = session.value()->ProcessInputKey(space);
  EXPECT_TRUE(candidate_commit.ok());
  if (candidate_commit.ok()) EXPECT_TRUE(candidate_commit.value().commit_text == L"你好");
  {
    std::ifstream local(user / L"learning-v1.tsv", std::ios::binary);
    const std::string saved(std::istreambuf_iterator<char>{local}, {});
    EXPECT_TRUE(saved.find("远程词") == std::string::npos);
  }
  auto comma = session.value()->ProcessInputKey(InputKey::FromChar(',', VK_OEM_COMMA));
  EXPECT_TRUE(comma.ok());
  if (comma.ok()) EXPECT_TRUE(comma.value().commit_text == L"，");
  for (const char c : std::string("nihao"))
    session.value()->ProcessInputKey(InputKey::FromChar(c, c));
  comma = session.value()->ProcessInputKey(InputKey::FromChar(',', VK_OEM_COMMA));
  EXPECT_TRUE(comma.ok());
  if (comma.ok()) EXPECT_TRUE(comma.value().commit_text == L"你好，");
  EXPECT_FALSE(session.value()->has_composition());
  {
    std::ofstream account(user / L"learning-account-v1.tsv", std::ios::binary | std::ios::trunc);
    account << "focus-learning-v1\nS\t你在\t8\n";
  }
  for (const char c : std::string("nizai"))
    session.value()->ProcessInputKey(InputKey::FromChar(c, c));
  candidates = session.value()->Candidates();
  EXPECT_FALSE(candidates.empty());
  if (!candidates.empty()) EXPECT_TRUE(candidates.items()[0].text == L"你在");
  {
    std::ofstream local(user / L"learning-v1.tsv", std::ios::binary | std::ios::trunc);
    local << "focus-learning-v1\nP\tnizai\t拟在\t1\n";
  }
  ::Sleep(1100);
  candidates = session.value()->Candidates();
  EXPECT_FALSE(candidates.empty());
  if (!candidates.empty()) EXPECT_TRUE(candidates.items()[0].text == L"拟在");
  session.value()->CancelComposition();
  session.value().reset();
  engine.Shutdown();

  auto restarted = EngineAdapter::Create(config);
  EXPECT_TRUE(restarted.ok());
  if (restarted.ok()) EXPECT_TRUE(restarted.value().Initialize().ok());
  if (restarted.ok()) restarted.value().Shutdown();

  auto continued = EngineAdapter::Create(config);
  EXPECT_TRUE(continued.ok());
  if (continued.ok() && continued.value().Initialize().ok()) {
    auto long_session = continued.value().CreateSession();
    EXPECT_TRUE(long_session.ok());
    if (long_session.ok()) {
      for (const char c : std::string("nizaishi"))
        long_session.value()->ProcessInputKey(InputKey::FromChar(c, c));
      const auto choices = long_session.value()->Candidates();
      size_t choice = 0;
      while (choice < choices.items().size() && choices.items()[choice].text != L"你在") ++choice;
      EXPECT_TRUE(choice < choices.items().size());
      const char key = static_cast<char>('1' + choice);
      auto first = long_session.value()->ProcessInputKey(InputKey::FromChar(key, key));
      EXPECT_TRUE(first.ok());
      if (first.ok()) EXPECT_TRUE(first.value().action == KeyAction::kProcess);
      EXPECT_TRUE(long_session.value()->CompositionText() == L"你在shi");
      EXPECT_FALSE(long_session.value()->Candidates().empty());
      InputKey space_after_partial;
      space_after_partial.vkey = VK_SPACE;
      auto completed = long_session.value()->ProcessInputKey(space_after_partial);
      EXPECT_TRUE(completed.ok());
      if (completed.ok()) EXPECT_TRUE(completed.value().commit_text == L"你在是");
      EXPECT_FALSE(long_session.value()->has_composition());
      long_session.value().reset();
    }
    continued.value().Shutdown();
  }
  auto phrase_engine = EngineAdapter::Create(config);
  EXPECT_TRUE(phrase_engine.ok());
  if (phrase_engine.ok() && phrase_engine.value().Initialize().ok()) {
    auto phrase_session = phrase_engine.value().CreateSession();
    EXPECT_TRUE(phrase_session.ok());
    if (phrase_session.ok()) {
      auto select_word = [&](const std::wstring& word) {
        const auto choices = phrase_session.value()->Candidates();
        size_t index = 0;
        while (index < choices.items().size() && choices.items()[index].text != word) ++index;
        EXPECT_TRUE(index < choices.items().size());
        return phrase_session.value()->SelectCandidate(index);
      };
      for (const char c : std::string("niqunalia"))
        phrase_session.value()->ProcessInputKey(InputKey::FromChar(c, c));
      auto first = select_word(L"你去");
      EXPECT_TRUE(first.ok());
      if (first.ok()) EXPECT_TRUE(first.value() == L"你去");
      EXPECT_TRUE(phrase_session.value()->CompositionText() == L"你去nalia");
      InputKey backspace;
      backspace.vkey = VK_BACK;
      auto undo = phrase_session.value()->ProcessInputKey(backspace);
      EXPECT_TRUE(undo.ok());
      EXPECT_TRUE(phrase_session.value()->CompositionText() == L"niqunalia");
      first = select_word(L"你去");
      EXPECT_TRUE(first.ok());
      auto second = select_word(L"哪里");
      EXPECT_TRUE(second.ok());
      if (second.ok()) EXPECT_TRUE(second.value() == L"哪里");
      EXPECT_TRUE(phrase_session.value()->CompositionText() == L"你去哪里a");
      undo = phrase_session.value()->ProcessInputKey(backspace);
      EXPECT_TRUE(undo.ok());
      EXPECT_TRUE(phrase_session.value()->CompositionText() == L"你去nalia");
      second = select_word(L"哪里");
      EXPECT_TRUE(second.ok());
      auto third = select_word(L"啊");
      EXPECT_TRUE(third.ok());
      if (third.ok()) EXPECT_TRUE(third.value() == L"你去哪里啊");
      EXPECT_FALSE(phrase_session.value()->has_composition());
      for (const char c : std::string("niqunalia"))
        phrase_session.value()->ProcessInputKey(InputKey::FromChar(c, c));
      EXPECT_TRUE(phrase_session.value()->Candidates().items()[0].text == L"你去哪里啊");
      phrase_session.value().reset();
    }
    phrase_engine.value().Shutdown();
  }
  auto persisted_engine = EngineAdapter::Create(config);
  EXPECT_TRUE(persisted_engine.ok());
  if (persisted_engine.ok() && persisted_engine.value().Initialize().ok()) {
    auto persisted_session = persisted_engine.value().CreateSession();
    EXPECT_TRUE(persisted_session.ok());
    if (persisted_session.ok()) {
      for (const char c : std::string("niqunalia"))
        persisted_session.value()->ProcessInputKey(InputKey::FromChar(c, c));
      EXPECT_TRUE(persisted_session.value()->Candidates().items()[0].text == L"你去哪里啊");
      persisted_session.value()->CancelComposition();
      persisted_session.value().reset();
    }
    persisted_engine.value().Shutdown();
  }
  fs::remove_all(root, error);
}

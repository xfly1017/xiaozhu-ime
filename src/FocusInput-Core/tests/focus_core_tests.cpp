#include "focus_core.h"
#include "composition_editor.h"
#include "expression.h"
#include "component_query.h"
#include "number_conversion.h"
#include "focus_core_c.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>
#include <map>
#include <cmath>
#include <cstring>

using focus_core::Candidate;
using focus_core::Core;

namespace {

#define CHECK(condition) do { \
  if (!(condition)) { \
    std::fprintf(stderr, "failed: %s at line %d\n", #condition, __LINE__); \
    std::abort(); \
  } \
} while (false)

Core SmallDictionary() {
  Core core;
  std::istringstream source(
      "---\nname: test\n...\n"
      "刚刚\tgang gang\t500\n"
      "哥哥\tge ge\t900\n"
      "公共\tgong gong\t800\n"
      "中国\tzhong guo\t700\n"
      "你好\tni hao\t1000\n"
       "好\thao\t700\n"
       "高\tgao\t100\n");
  CHECK(core.Load(source));
  core.Prepare();
  return core;
}

bool Contains(const std::vector<Candidate>& values, const std::string& word) {
  return std::any_of(values.begin(), values.end(), [&](const Candidate& item) {
    return item.word == word;
  });
}

}  // namespace

int main() {
  {
    Core recovery;
    std::istringstream source("---\nname: general-edit\n...\n"
        "比\tbi\t900\n较\tjiao\t900\n比较\tbi jiao\t1000\n强\tqiang\t900\n比较强\tbi jiao qiang\t2000\n"
        "你好\tni hao\t1000\n你\tni\t900\n好\thao\t900\n");
    CHECK(recovery.Load(source)); recovery.Prepare();
    CHECK(Contains(recovery.Candidates("biijaoqiang"), "比较强"));
    CHECK(Contains(recovery.Candidates("nnihao"), "你好"));
    CHECK(Contains(recovery.Candidates("nihaq"), "你好"));
    CHECK(Contains(recovery.Candidates("niha"), "你好"));
    CHECK(recovery.ExportCorrections() == "focus-corrections-v1\n");
  }
  {
    Core modes;
    std::istringstream source("---\nname: modes\n...\n"
        "秒\tmiao\t1000\n庙\tmiao\t900\n太庙\ttai miao\t1000\n"
        "你\tni\t1000\n好\thao\t1000\n");
    CHECK(modes.Load(source)); modes.Prepare();
    auto full = [&](const std::string& raw) {
      return modes.CandidatesForMode(raw, 48, {}, focus_core::InputMode::FullKeyboard);
    };
    CHECK(Contains(full("8miao"), "8秒"));
    CHECK(Contains(full("appmiao"), "app秒"));
    CHECK(Contains(full("pdfmiao"), "pdf秒"));
    CHECK(Contains(full("app8miao"), "app8秒"));
    CHECK(!Contains(full("8miao"), "太庙"));
    CHECK(Contains(full("128miao"), "128秒"));
    CHECK(Contains(full("8.5miao"), "8.5秒"));
    CHECK(Contains(full("ni8hao"), "你8好"));
    CHECK(full("8").front().word == "8");
    const auto mixed = full("8nihao");
    CHECK(std::any_of(mixed.begin(), mixed.end(), [](const Candidate& c) {
      return c.word == "8你" && c.suffix == "hao";
    }));
    CHECK(!Contains(modes.CandidatesForMode("86426", 48, {},
        focus_core::InputMode::NineKey), "86426"));
    CHECK(modes.CandidatesForMode("8miao", 48, {},
        focus_core::InputMode::NineKey).empty());
  }
  {
    Core directional;
    std::istringstream source("---\nname: directional\n...\n"
        "有\tyou\t1000\n与\tyu\t500\n哦\to\t500\n"
        "是\tshi\t500\n啥\tsha\t500\n"
        "有是啥\tyou shi sha\t1000\n"
        "与哦是啥\tyu o shi sha\t1000\n");
    CHECK(directional.Load(source));
    directional.Prepare();
    CHECK(!Contains(directional.Candidates("youshisha", 48), "与哦是啥"));
    const auto normal = directional.Candidates("youshisha", 48);
    CHECK(std::any_of(normal.begin(), normal.end(), [](const Candidate& c) {
      return c.word == "有" && c.suffix == "shisha";
    }));
  }
  {
    Core core;
    std::istringstream source("---\nname: match-provenance\n...\n你好\tni hao\t900\n你好吗\tni hao ma\t800\n你\tni\t700\n好\thao\t700\n吗\tma\t700\n");
    CHECK(core.Load(source)); core.Prepare();
    for (const auto& raw : {std::string("nihao"), std::string("64426")}) {
      const auto candidates = core.Candidates(raw, 512);
      auto exact = std::find_if(candidates.begin(), candidates.end(), [](const auto& c) { return c.word == "你好"; });
      auto completion = std::find_if(candidates.begin(), candidates.end(), [](const auto& c) { return c.word == "你好吗"; });
      CHECK(exact != candidates.end() && exact->match_cost == 0);
      CHECK(completion != candidates.end() && completion->match_cost > exact->match_cost);
      CHECK(exact < completion);
    }
    const auto abbreviated = core.Candidates("nhm", 512);
    CHECK(!abbreviated.empty() && abbreviated[0].word == "你好吗" && abbreviated[0].match_cost == 1);
  }
  {
    Core core;
    std::istringstream source("---\nname: prefix-parity\n...\n一个\tyi ge\t900\n你好\tni hao\t900\n一\tyi\t800\n个\tge\t800\n你\tni\t800\n好\thao\t800\n所\tsuo\t700\n啊\ta\t700\n");
    CHECK(core.Load(source)); core.Prepare();
    for (const auto& item : std::vector<std::vector<std::string>>{
        {"yigesuo", "9443786", "一个", "suo", "786"},
        {"nihaoa", "644262", "你好", "a", "2"}}) {
      for (int mode = 0; mode < 2; ++mode) {
        const auto candidates = core.Candidates(item[mode], 512);
        const auto found = std::find_if(candidates.begin(), candidates.end(), [&](const auto& candidate) { return candidate.word == item[2]; });
        CHECK(found != candidates.end());
        CHECK(found->suffix == item[3 + mode]);
      }
    }
  }
  CHECK(focus_core::QueryComponents("yigeriyigeli")[0].word == "㫑");
  CHECK(focus_core::QueryComponents("zuoriyouli")[0].word == "㫑");
  CHECK(!Contains(SmallDictionary().Candidates("yigeriyigeli"), "㫑"));
  CHECK(!Contains(SmallDictionary().Candidates("yigemuyigekou"), "杏"));
  CHECK(focus_core::QueryComponents("zuobianyigemuyoubianyigemu")[0].word == "林");
  CHECK(focus_core::QueryComponents("yanzipangjiaqing")[0].word == "请");
  CHECK(focus_core::QueryComponents("sangemu")[0].word == "森");
  CHECK(SmallDictionary().Candidates("A")[0].word == "A");
  CHECK(SmallDictionary().Candidates("A")[1].word == "a");
  CHECK(focus_core::ConvertNumber("10")[0] == "十");
  CHECK(focus_core::ConvertNumber("1001")[0] == "一千零一");
  CHECK(focus_core::ConvertNumber("10001")[0] == "一万零一");
  CHECK(focus_core::ConvertNumber("100000001")[0] == "一亿零一");
  CHECK(focus_core::ConvertNumber("12.30")[1] == "壹拾贰元叁角");
  CHECK(focus_core::ConvertNumber("0.05")[1] == "零元零伍分");
  CHECK(focus_core::ConvertNumber("-1.2")[0] == "负一点二");
  CHECK(focus_core::ConvertNumber("1.234").size() == 1);
  CHECK(focus_core::ConvertNumber("1.2.3").empty());
  CHECK(focus_core::QueryComponents("yigemuyigekou")[0].word == "杏");
  CHECK(focus_core::QueryComponents("yigemuyigekou").size() == 2);
  CHECK(focus_core::QueryComponents("mushangkouxia")[0].word == "杏");
  CHECK(focus_core::QueryComponents("koushangmuxia")[0].word == "呆");
  CHECK(focus_core::QueryComponents("koulimianyigemu")[0].word == "困");
  CHECK(focus_core::QueryComponents("zuobianriyoubianyue")[0].word == "明");
  CHECK(focus_core::QueryComponents("sangemu")[0].word == "森");
  CHECK(focus_core::QueryComponents("woxiangyigemutou").empty());
  {
    const auto core = SmallDictionary();
    const auto candidates = core.Candidates("1+2", 8);
    CHECK(candidates.size() == 2);
    CHECK(candidates[0].word == "3" && candidates[1].word == "1+2");
    CHECK(core.Candidates("1+2", 1).size() == 1);
    CHECK(core.Candidates("1+2", 0).empty());
    CHECK(core.Candidates("nihao")[0].word == "你好");
  }
  CHECK(focus_core::CalculateExpression("1+2") == "3");
  CHECK(focus_core::CalculateExpression("2+3*4") == "14");
  CHECK(focus_core::CalculateExpression("(2+3)*4") == "20");
  CHECK(focus_core::CalculateExpression("-0.5+2") == "1.5");
  CHECK(focus_core::CalculateExpression("1/0").empty());
  CHECK(focus_core::CalculateExpression("1+2garbage").empty());
  CHECK(focus_core::CalculateExpression("1+").empty());
  CHECK(focus_core::CalculateExpression("1.2.3+1").empty());
  CHECK(focus_core::CalculateExpression("123").empty());
  {
    focus_core::CompositionEditor editor;
    editor.Reset("huoxuan");
    editor.Seek(1);
    CHECK(editor.Delete());
    editor.Right();
    CHECK(editor.Insert('u'));
    CHECK(editor.text() == "houxuan" && editor.cursor() == 3);
    editor.Seek(0);
    CHECK(!editor.Backspace());
    editor.Left();
    CHECK(editor.cursor() == 0);
    editor.Seek(100);
    CHECK(!editor.Delete());
    CHECK(!editor.Insert('!'));
    CHECK(editor.Backspace() && editor.text() == "houxua");
    editor.Reset(std::string(64, 'a'));
    CHECK(!editor.Insert('b'));
  }
  {
    Core core;
    std::istringstream source("---\nname: correction\n...\n候选\thou xuan\t900\n候\thou\t800\n火\thuo\t800\n后\thou\t800\n选\txuan\t800\n好\thao\t800\n");
    CHECK(core.Load(source));
    core.Prepare();
    focus_core::CorrectionTracker tracker;
    for (int count = 1; count <= 3; ++count) {
      tracker.Backspace("huoxuan", "huoxua");
      tracker.Backspace("huoxua", "huoxu");
      tracker.Backspace("huoxu", "huox");
      tracker.Backspace("huox", "huo");
      tracker.Backspace("huo", "hu");
      CHECK(tracker.Confirm(core, "houxuan", "候选"));
      CHECK(core.ExportCorrections().find("huo\thou\t" + std::to_string(count)) != std::string::npos);
    }
    CHECK(core.Candidates("huoxuan")[0].word == "候选");
    CHECK(!core.RecordCorrection("hao", "hou", "后"));
    CHECK(core.Candidates("huo")[0].word == "火");
  }
  {
    Core decoder;
    std::istringstream dictionary("---\nname: paths\n...\n"
        "有点\tyou dian\t900\n意思\tyi si\t800\n"
        "没有\tmei you\t850\n"
        "有\tyou\t700\n点\tdian\t700\n"
        "意\tyi\t700\n思\tsi\t700\n没\tmei\t700\n了\tle\t700\n");
    CHECK(decoder.Load(dictionary));
    decoder.Prepare();
    std::string model = "FOCUS_WORD_LM_V1\n";
    auto u32 = [&](uint32_t n) {
      for (int i = 0; i < 4; ++i) model.push_back(char(n >> (i * 8)));
    };
    u32(1); u32(1);
    u32(5); model += "<unk>";
    u32(1); u32(0);
    u32(0xbf800000); u32(0);
    std::istringstream input(model);
    CHECK(decoder.LoadWordModel(input));
    const std::string complete_code = "yuodianyisile";
    auto order = decoder.Candidates(complete_code, 20);
    auto position = [](const auto& candidates, const std::string& word) {
      return std::find_if(candidates.begin(), candidates.end(), [&](const auto& c) {
        return c.word == word;
      }) - candidates.begin();
    };
    CHECK(Contains(order, "有点意思了") && Contains(order, "有点意思"));
    CHECK(position(order, "有点意思了") < position(order, "有点意思"));
    for (int i = 0; i < 3; ++i)
      decoder.RecordCandidateChoice(complete_code, "有点意思", {"有点意思了"});
    order = decoder.Candidates(complete_code, 20);
    CHECK(position(order, "有点意思") < position(order, "有点意思了"));
    for (const auto& sample : std::vector<std::pair<std::string, std::string>>{
             {"yuodianyisi", "有点意思"}, {"meiyuoyisi", "没有意思"},
             {"youdianyisi", "有点意思"}}) {
      CHECK(Contains(decoder.Candidates(sample.first, 20), sample.second));
      for (const auto& tail : {"h", "ha", "hazzz"}) {
        const auto candidates = decoder.Candidates(sample.first + tail, 20);
        CHECK(std::any_of(candidates.begin(), candidates.end(), [&](const auto& c) {
          return c.word == sample.second && c.suffix == tail;
        }));
      }
    }
  }
  {
    auto core = SmallDictionary();
    CHECK(core.Candidates("zzzzzz").empty());
    core.RecordPhrase("zzzzzz", "zzzzzz");
    CHECK(core.Candidates("zzzzzz").empty());
    const auto partial = core.Candidates("nihaozzz");
    CHECK(std::any_of(partial.begin(), partial.end(), [](const auto& c) {
      return c.word == "你好" && c.suffix == "zzz";
    }));
    CHECK(core.DisplayPreedit("zzzzzz") == "zzzzzz");
  }
  {
    Core core;
    std::istringstream source("---\nname: fallback\n...\n"
        "怎么样\tzen me yang\t1000\n"
        "怎么\tzen me\t900\n"
        "样\tyang\t800\n"
        "怎\tzen\t800\n"
        "么\tme\t800\n"
        "成\tcheng\t700\n"
        "没有\tmei you\t900\n"
        "没\tmei\t800\n"
        "有\tyou\t800\n"
        "梅雨\tmei yu\t950\n"
        "雨\tyu\t800\n"
        "哦\to\t700\n"
        "说\tshuo\t700\n"
        "呢\tne\t700\n");
    CHECK(core.Load(source));
    core.Prepare();
    const auto fixed = core.Candidates("znemeyang", 20);
    CHECK(!fixed.empty() && fixed.front().word == "怎么样");
    CHECK(fixed.front().suffix.empty());
    CHECK(fixed.front().label.find("纠错") != std::string::npos);
    for (const auto& raw : {"znemeyangl", "znemeyangle"}) {
      const auto continued = core.Candidates(raw, 20);
      CHECK(std::any_of(continued.begin(), continued.end(), [](const auto& c) {
        return c.word == "怎么样" && !c.suffix.empty() &&
            c.label.find("纠错") != std::string::npos;
      }));
    }
    const auto no_context = core.Candidates("znemeyan", 20);
    CHECK(std::none_of(no_context.begin(), no_context.end(), [](const auto& c) {
      return c.label.find("纠错") != std::string::npos && c.suffix.empty();
    }));
    const auto normal = core.Candidates("zenmeyang", 20, "今天心情");
    CHECK(!normal.empty() && normal.front().word == "怎么样");
    CHECK(normal.front().label.find("纠错") == std::string::npos);
    CHECK(core.ExportCorrections() == "focus-corrections-v1\n");
    const auto transposed = core.Candidates("chneg", 20);
    CHECK(!transposed.empty() && transposed.front().word == "成");
    const auto vowels = core.Candidates("meiyuo", 20);
    CHECK(Contains(vowels, "没有"));
    CHECK(Contains(vowels, "梅雨"));
    for (const auto& raw : {"ne", "shuo", "cheng", "zenmeyang", "6492462542"}) {
      const auto protected_values = core.Candidates(raw, 20);
      CHECK(std::none_of(protected_values.begin(), protected_values.end(), [](const auto& c) {
        return c.label.find("纠错") != std::string::npos;
      }));
    }
    for (int i = 0; i < 3; ++i) {
      CHECK(core.RecordFallbackCorrection("znemeyang", "怎么样"));
    }
    CHECK(core.ExportCorrections().find("zne\tzen\t3") != std::string::npos);
    const auto learned = core.Candidates("znemeyang", 20);
    CHECK(!learned.empty() && learned.front().word == "怎么样");
    CHECK(learned.front().label.find("纠错") != std::string::npos);
    const auto transferred = core.Candidates("chneg", 20);
    CHECK(!transferred.empty() && transferred.front().word == "成");
    CHECK(transferred.front().label.find("纠错") != std::string::npos);
    source.clear();
    source.seekg(0);
    Core restored;
    CHECK(restored.Load(source));
    restored.Prepare();
    CHECK(restored.ImportCorrections(core.ExportCorrections()));
    CHECK(restored.Candidates("chneg", 20).front().label.find("纠错") != std::string::npos);
  }
  {
    auto core=SmallDictionary();
    core.RecordPhrase("nihao", "旧候选");
    CHECK(core.Candidates("nihao",20).front().word == "旧候选");
    core.RecordCandidateChoice("nihao", "你好", {"旧候选","旧候选"});
    core.RecordCandidateChoice("nihao", "你好", {"旧候选"});
    CHECK(core.Candidates("nihao",20).front().word == "旧候选");
    core.RecordCandidateChoice("nihao", "你好", {"旧候选"});
    CHECK(core.Candidates("nihao",20).front().word == "你好");
    CHECK(core.Candidates("ganggang",20).front().word == "刚刚");
    auto restored=SmallDictionary(); restored.RecordPhrase("nihao","旧候选");
    CHECK(restored.ImportCandidateFeedback(core.ExportCandidateFeedback()));
    CHECK(restored.Candidates("nihao",20).front().word == "你好");
    const auto snapshot=restored.ExportCandidateFeedback();
    CHECK(!restored.ImportCandidateFeedback("focus-candidate-feedback-v1\nnihao\tbad\t99\n"));
    CHECK(restored.ExportCandidateFeedback()==snapshot);
    restored.RecordCandidateChoice("nihao","旧候选",{});
    CHECK(restored.Candidates("nihao",20).front().word == "旧候选");
  }
  {
    Core core;
    std::istringstream source("---\nname: learned-typo\n...\n有没有\tyou mei you\t1000\n有\tyou\t900\n没\tmei\t800\n优\tyou\t500\n美\tmei\t500\n与\tyu\t500\n哦\to\t500\n");
    CHECK(core.Load(source)); core.Prepare();
    core.RecordPhrase("youmeiyuo", "优美与哦");
    CHECK(core.ImportCorrections("focus-corrections-v1\nyuo\tyou\t4\n"));
    const auto corrected=core.Candidates("youmeiyuo", 20);
    CHECK(!corrected.empty() && corrected.front().word == "有没有");
    CHECK(Contains(corrected, "优美与哦"));
    CHECK(core.PreferredPhrase("youmeiyuo") == "优美与哦");
  }
  {
    Core many;
    std::ostringstream words;
    words << "---\nname: many\n...\n";
    for (unsigned cp=0x4e00;cp<0x4e50;++cp) {
      words << char(0xe0 | (cp >> 12)) << char(0x80 | ((cp >> 6) & 63))
            << char(0x80 | (cp & 63)) << "\tni\t100\n";
    }
    std::istringstream input(words.str());
    CHECK(many.Load(input)); many.Prepare();
    CHECK(many.Candidates("ni", 1000, "").size() == 80);
    CHECK(many.Candidates("ni", 12, "").size() == 12);
  }
  {
    Core core;
    std::istringstream source("---\nname: middle-typo\n...\n成功\tcheng gong\t1000\n成\tcheng\t900\n功\tgong\t900\n");
    CHECK(core.Load(source)); core.Prepare();
    focus_core::CorrectionTracker tracker;
    for (int attempt = 0; attempt < 3; ++attempt) {
      std::string code = "chegngong";
      while (code.size() > 3) {
        const auto after = code.substr(0, code.size() - 1);
        tracker.Backspace(code, after);
        code = after;
      }
      CHECK(tracker.Confirm(core, "chenggong", "成功"));
      // Generic transposition recovery is available before personal learning;
      // the third explicit edit still enables the personal rule separately.
      if (attempt < 2) CHECK(Contains(core.Candidates("chegngong"), "成功"));
    }
    CHECK(core.ExportCorrections().find("chegn\tcheng\t3") != std::string::npos);
    CHECK(core.Candidates("chegngong")[0].label == "成功〔纠错〕");
  }
  {
    Core core;
    std::ostringstream data;
    data << "---\nname: repair\n...\n王\twang\t1000\n往\twang\t900\n忘\twang\t800\n记\tji\t1000\n"
         << "有\tyou\t1000\n没\tmei\t900\n没有\tmei you\t2000\n"
         << "城\tcheng\t1000\n成\tcheng\t900\n里\tli\t1000\n礼\tli\t900\n";
    for (int i = 0; i < 30; ++i) data << "王记" << i << "\twang ji\t" << 5000 - i << '\n';
    std::istringstream source(data.str());
    CHECK(core.Load(source)); core.Prepare();
    const auto candidates = core.Candidates("wangji");
    size_t phrases = 0, actions = 0;
    for (const auto& c : candidates) {
      if (c.word.empty()) { ++actions; CHECK(c.label == "逐字选"); }
      else if (c.suffix.empty()) ++phrases;
    }
    CHECK(phrases == 6 && actions == 0);
    CHECK(candidates.size() > 6);
    CHECK(candidates[6].word == "王" && candidates[6].suffix == "ji");
    const auto characters = core.Candidates("wangji", 512, "", true);
    CHECK(!characters.empty());
    CHECK(characters[0].word == "王" && characters[0].suffix == "ji");
    CHECK(core.Candidates("wangji", 0).empty());
    CHECK(core.Candidates("wangji", 1).size() == 1);
    CHECK(core.CharacterCandidates("wang'ji")[0].suffix == "ji");
    CHECK(core.Candidates("ji", 512, "", true)[0].word == "记");
    focus_core::CorrectionTracker tracker;
    auto repair = [&]() {
      tracker.Backspace("meiyuo", "meiyu");
      tracker.Backspace("meiyu", "meiy");
      return tracker.Confirm(core, "meiyou", "没有");
    };
    CHECK(repair()); CHECK(repair());
    CHECK(Contains(core.Candidates("meiyuo"), "没有"));
    CHECK(core.ExportCorrections().find("yuo\tyou\t2") != std::string::npos);
    CHECK(repair());
    CHECK(core.Candidates("meiyuo")[0].word == "没有");
    CHECK(core.Candidates("meiyuo")[0].label == "没有〔纠错〕");
    CHECK(!tracker.Confirm(core, "meiyou", "没有"));
    CHECK(!core.RecordCorrection("li", "li", "里"));
    CHECK(!core.RecordCorrection("cheng", "you", "有"));
    CHECK(!core.RecordCorrection("chneg", "cheng", "有"));
    CHECK(core.RecordCorrection("chneg", "cheng", "城"));
    CHECK(core.RecordCorrection("chegn", "cheng", "成"));
    tracker.Backspace("meiyuo", "meiyu"); tracker.Reset();
    CHECK(!tracker.Confirm(core, "meiyou", "没有"));
    tracker.Backspace("meiyuo", "");
    CHECK(!tracker.Confirm(core, "meiyou", "没有"));
    const auto saved = core.ExportCorrections();
    CHECK(saved.find("yuo\tyou\t3") != std::string::npos);
    CHECK(saved.find("没有") == std::string::npos);
    CHECK(!core.ImportCorrections("focus-corrections-v1\nyuo\tyou\t99999999999999999\n"));
    CHECK(core.ExportCorrections() == saved);
    Core restored;
    std::istringstream again(data.str()); CHECK(restored.Load(again)); restored.Prepare();
    CHECK(restored.ImportCorrections(saved));
    CHECK(restored.Candidates("meiyuo")[0].word == "没有");
    CHECK(restored.ImportCorrections(saved));
    CHECK(restored.ExportCorrections() == saved);
    CHECK(core.ExportLearning().find("yuo") == std::string::npos);
  }
  std::string binary("FOCUS_WORD_LM_V1\n");
  auto append32 = [&](uint32_t value) {
    for (int byte = 0; byte < 4; ++byte) binary.push_back(static_cast<char>(value >> (8 * byte)));
  };
  append32(4);
  append32(6);
  for (const auto& word : std::vector<std::string>{"<unk>", "距离", "有点", "远"}) {
    append32(static_cast<uint32_t>(word.size())); binary += word;
  }
  const std::map<uint64_t, std::pair<float, float>> records = {
    {1, {-7.f, 0.f}}, {2, {-3.f, -.1f}}, {3, {-3.f, -.2f}}, {4, {-4.f, 0.f}},
    {(uint64_t(2) << 20) | 3, {-1.f, -.3f}},
    {(uint64_t(2) << 40) | (uint64_t(3) << 20) | 4, {-.5f, 0.f}}
  };
  for (const auto& item : records) {
    append32(static_cast<uint32_t>(item.first)); append32(static_cast<uint32_t>(item.first >> 32));
    for (float value : {item.second.first, item.second.second}) {
      uint32_t bits; std::memcpy(&bits, &value, 4); append32(bits);
    }
  }
  focus_core::WordLanguageModel binary_model;
  std::istringstream binary_source(binary);
  CHECK(binary_model.Load(binary_source));
  CHECK(binary_model.Id("距离") == 2);
  CHECK(binary_model.Supports(0,2,3));
  CHECK(binary_model.Supports(2,3,4));
  CHECK(!binary_model.Supports(0,3,4));
  {
    Core filtered;
    std::istringstream dictionary("---\nname: quality\n...\n优美\tyou mei\t1000\n与\tyu\t1000\n哦\to\t1000\n有\tyou\t1000\n没\tmei\t1000\n没有\tmei you\t1000\n");
    CHECK(filtered.Load(dictionary)); filtered.Prepare();
    std::istringstream model(binary); CHECK(filtered.LoadWordModel(model));
    const auto weak=filtered.Candidates("youmeiyuo",20);
    CHECK(std::none_of(weak.begin(),weak.end(),[](const auto& c){return c.word=="优美与哦";}));
    CHECK(filtered.Candidates("youmei",20).front().word=="优美");
    CHECK(filtered.ImportCorrections("focus-corrections-v1\nyuo\tyou\t3\n"));
    CHECK(filtered.Candidates("meiyuo",20).front().word=="没有");
  }
  CHECK(std::abs(binary_model.Score(0, 2, 3) + 1.) < .001);
  CHECK(std::abs(binary_model.Score(2, 3, 4) + .5) < .001);
  CHECK(std::abs(binary_model.Score(0, 3, 4) + 4.2) < .001);
  std::istringstream truncated_binary(binary.substr(0, binary.size() - 1));
  CHECK(!binary_model.Load(truncated_binary));
  CHECK(std::abs(binary_model.Score(2, 3, 4) + .5) < .001);
  Core contextual;
  std::istringstream contextual_source("---\nname: contextual\n...\n有\tyou\t1000\n点\tdian\t1000\n远\tyuan\t1000\n电源\tdian yuan\t9000\n有电源\tyou dian yuan\t90000\n");
  CHECK(contextual.Load(contextual_source));
  contextual.Prepare();
  std::istringstream contextual_model("离有点\t10000\n有点远\t100\n近有电\t10000\n有电源\t20\n");
  CHECK(contextual.LoadContextModel(contextual_model));
  CHECK(contextual.Candidates("youdianyuan", 48, "距离").front().word == "有点远");
  CHECK(contextual.Candidates("96834269826", 48, "距离").front().word == "有点远");
  CHECK(contextual.Candidates("youdianyuan", 48, "附近").front().word == "有电源");
  CHECK(contextual.Candidates("youdianyuan").front().word == "有电源");
  CHECK(contextual.Candidates("youdianyuan", 48, "距离").front().suffix.empty());
  Core lexical_priority;
  std::istringstream lexical_source(
      "---\nname: lexical\n...\n"
      "一目了然\tyi mu liao ran\t100\n"
      "一幕\tyi mu\t1000000\n了然\tliao ran\t1000000\n");
  CHECK(lexical_priority.Load(lexical_source));
  lexical_priority.Prepare();
  std::istringstream lexical_model("一幕了\t1000000000\n幕了然\t1000000000\n");
  CHECK(lexical_priority.LoadContextModel(lexical_model));
  CHECK(lexical_priority.Candidates("yimuliaoran", 1).front().word == "一目了然");
  CHECK(lexical_priority.Candidates("94685426726", 1).front().word == "一目了然");
  lexical_priority.RecordPhrase("yimuliaoran", "一幕了然");
  CHECK(lexical_priority.Candidates("yimuliaoran", 1).front().word == "一幕了然");

  Core merged_sources;
  std::istringstream first_source("---\nname: first\n...\n行\txing\t10\n行\thang\t20\n型\txing\t9\n");
  std::istringstream second_source("---\nname: second\n...\n行\txing\t3\n");
  CHECK(merged_sources.Load(first_source));
  CHECK(merged_sources.Load(second_source));
  merged_sources.Prepare();
  merged_sources.Prepare();
  CHECK(merged_sources.Candidates("xing", 2).size() == 2);
  CHECK(merged_sources.Candidates("xing", 2).front().word == "行");
  CHECK(merged_sources.Candidates("hang", 1).front().word == "行");
  auto core = SmallDictionary();
  CHECK(core.Candidates("ganggang").front().word == "刚刚");
  CHECK(core.Candidates("nihao").front().word == "你好");
  Core short_spelling;
  std::istringstream short_source("---\nname: test\n...\n你\tni\t1000\n尼\tni\t900\n");
  CHECK(short_spelling.Load(short_source));
  short_spelling.Prepare();
  CHECK(short_spelling.Candidates("ni").front().word == "你");
  short_spelling.RecordSelection("尼");
  CHECK(short_spelling.Candidates("ni").front().word == "尼");
  CHECK(core.Candidates("gg").front().word == "哥哥");
  CHECK(Contains(core.Candidates("gangg"), "刚刚"));
  CHECK(Contains(core.Candidates("zhg"), "中国"));
  CHECK(Contains(core.Candidates("44"), "刚刚"));
  CHECK(Contains(core.Candidates("42644"), "刚刚"));
  CHECK(core.Candidates("ni'hao").front().word == "你好");
  CHECK(core.Candidates("ni'426").front().word == "你好");
  CHECK(core.DisplayPreedit("ni'426") == "ni hao");
  CHECK(core.DisplayPreedit("6") == "n");
  CHECK(Contains(core.Candidates("gang'gang"), "刚刚"));
  for (int i = 0; i < 4; ++i) core.RecordSelection("刚刚");
  CHECK(core.Candidates("gg").front().word == "刚刚");
  CHECK(core.SelectedCount("刚刚") == 4);
  core.MergeSelectionCount("刚刚", 2);
  CHECK(core.SelectedCount("刚刚") == 4);
  core.MergeSelectionCount("刚刚", 30);
  CHECK(core.SelectedCount("刚刚") == 20);
  core.RecordPhrase("64426", "你好");
  CHECK(core.PreferredPhrase("64426") == "你好");
  CHECK(core.Candidates("64426").front().word == "你好");
  Core cross_mode;
  std::istringstream cross_source(
      "---\nname: test\n...\n威\twei\t1000\n微\twei\t800\n"
      "信\txin\t1000\n威信\twei xin\t900\n"
      "你\tni\t800\n在\tzai\t700\n哪\tna\t700\n里\tli\t700\n"
      "啊\ta\t700\n马\tma\t700\n甲\tjia\t700\n");
  CHECK(cross_mode.Load(cross_source));
  cross_mode.Prepare();
  CHECK(cross_mode.DisplayPreedit("934946") == "wei xin");
  cross_mode.RecordPhrase("934946", "微信");
  CHECK(cross_mode.Candidates("weixin").front().word == "微信");
  cross_mode.RecordPhrase("6492462542", "你在哪里啊");
  CHECK(cross_mode.Candidates("nizainalia").front().word == "你在哪里啊");
  CHECK(!Contains(cross_mode.Candidates("nizaimajia"), "你在哪里啊"));
  cross_mode.RecordPhrase("6492462542", "你在马甲");
  CHECK(!Contains(cross_mode.Candidates("nizainalia"), "你在马甲"));
  cross_mode.RecordPhrase("weixin", "微信");
  auto cross_restored = SmallDictionary();
  CHECK(cross_restored.ImportLearning(cross_mode.ExportLearning()));
  CHECK(cross_restored.PreferredPhrase("weixin") == "微信");
  CHECK(Contains(core.Candidates("ganggangzhongguo"), "刚刚中国"));

  Core confirmed;
  std::istringstream confirmed_source(
      "---\nname: test\n...\n"
      "善\tshan\t200\n根\tgen\t300\n"
      "善根\tshan gen\t100\n上\tshang\t1000\n"
      "上根\tshang en\t900\n");
  CHECK(confirmed.Load(confirmed_source));
  confirmed.Prepare();
  CHECK(confirmed.Candidates("shan'gen").front().word == "善根");
  CHECK(!Contains(confirmed.Candidates("shan'gen"), "上根"));

  core.SetKnowledge({{"知识词", "zhishici"}, {"三字词", "sanzici"}});
  CHECK(core.Candidates("zhishici").front().word == "知识词");
  CHECK(Contains(core.Candidates("zhishici"), "知识词"));
  const auto composite = core.Candidates("sangeniu");
  CHECK(!Contains(composite, "犇"));
  CHECK(std::none_of(composite.begin(), composite.end(), [](const auto& candidate) {
    return candidate.label == "犇（bēn）";
  }));

  Core long_input;
  std::istringstream long_source(
      "---\nname: test\n...\n"
      "你\tni\t800\n好\thao\t700\n"
      "你好\tni hao\t900\n你在\tni zai\t850\n");
  CHECK(long_input.Load(long_source));
  long_input.Prepare();
  const auto long_candidates = long_input.Candidates("nizaishimeya");
  CHECK(!long_candidates.empty());
  CHECK(long_candidates.front().word == "你在");
  CHECK(long_candidates.front().suffix == "shimeya");

  Core sentence;
  std::istringstream sentence_source(
      "---\nname: test\n...\n"
      "你\tni\t800\n在\tzai\t700\n干\tgan\t650\n嘛\tma\t600\n"
      "你在\tni zai\t598400\n干嘛\tgan ma\t1700276\n"
      "在干嘛\tzai gan ma\t42943\n"
      "刚刚\tgang gang\t1784952\n中国\tzhong guo\t10658888\n");
  CHECK(sentence.Load(sentence_source));
  sentence.Prepare();
  CHECK(Contains(sentence.Candidates("nizaig"), "你在干"));
  CHECK(sentence.Candidates("nizaiganm").front().word == "你在干嘛");
  CHECK(sentence.Candidates("nizaiganma").front().word == "你在干嘛");
  CHECK(Contains(sentence.Candidates("ganggangzhongguo"), "刚刚中国"));
  std::istringstream sentence_model("你在干\t20\n");
  CHECK(sentence.LoadContextModel(sentence_model));
  CHECK(Contains(sentence.Candidates("nizaig"), "你在干"));
  CHECK(sentence.Candidates("nizaiganm").front().word == "你在干嘛");

  Core incremental;
  std::istringstream incremental_source(
      "---\nname: test\n...\n"
      "我都\two dou\t1000\n跑了\tpao le\t1000\n"
      "跑\tpao\t500\n三\tsan\t500\n");
  CHECK(incremental.Load(incremental_source));
  incremental.Prepare();
  CHECK(Contains(incremental.Candidates("wodoupaole"), "我都跑了"));
  CHECK(Contains(incremental.Candidates("wodoupaolesan"), "我都跑了三"));

  Core context_model;
  std::istringstream model_dictionary("---\nname: test\n...\n你\tni\t1000000\n现在\txian zai\t1000000\n");
  CHECK(context_model.Load(model_dictionary));
  context_model.Prepare();
  std::istringstream valid_model("你现在\t1000000\n");
  CHECK(context_model.LoadContextModel(valid_model));
  CHECK(context_model.Candidates("nixianzai").front().word == "你现在");
  std::istringstream invalid_model("bad\n");
  CHECK(!context_model.LoadContextModel(invalid_model));
  CHECK(context_model.Candidates("nixianzai").front().word == "你现在");
  context_model.RecordPhrase("nixianzai", "已学习");
  CHECK(context_model.Candidates("nixianzai").front().word == "已学习");


  Core t9_sentence;
  std::istringstream t9_source(
      "---\nname: test\n...\n"
      "朋友\tpeng you\t1000\n"
      "的\tde\t5000\n"
      "孩子\thai zi\t1000\n");
  CHECK(t9_sentence.Load(t9_source));
  t9_sentence.Prepare();
  CHECK(t9_sentence.Candidates("pengyoudehaizi").front().word ==
        t9_sentence.Candidates("73649683342494").front().word);
  const auto sentence_candidates = t9_sentence.Candidates("73649683342494");
  CHECK(!sentence_candidates.empty());
  CHECK(sentence_candidates.front().word == "朋友的孩子");
  CHECK(sentence_candidates.front().suffix.empty());
  CHECK(Contains(sentence_candidates, "朋友"));
  const auto friend_candidate = std::find_if(sentence_candidates.begin(), sentence_candidates.end(),
      [](const Candidate& item) { return item.word == "朋友"; });
  CHECK(friend_candidate != sentence_candidates.end());
  CHECK(friend_candidate->suffix == "3342494");

  auto restored = SmallDictionary();
  CHECK(restored.ImportLearning(core.ExportLearning()));
  CHECK(restored.SelectedCount("刚刚") == 20);
  CHECK(restored.PreferredPhrase("64426") == "你好");
  std::string windows_snapshot;
  for (char ch : core.ExportLearning()) {
    if (ch == '\n') windows_snapshot.push_back('\r');
    windows_snapshot.push_back(ch);
  }
  auto windows_restored = SmallDictionary();
  CHECK(windows_restored.ImportLearning(windows_snapshot));
  CHECK(windows_restored.SelectedCount("刚刚") == 20);
  const auto before_bad_import = restored.ExportLearning();
  CHECK(!restored.ImportLearning("focus-learning-v1\nS\t坏词\tbad\n"));
  CHECK(restored.ExportLearning() == before_bad_import);

  auto first_device = SmallDictionary();
  first_device.RecordSelection("刚刚");
  first_device.RecordSelection("刚刚");
  auto second_device = SmallDictionary();
  second_device.RecordSelection("刚刚");
  std::string account_learning;
  CHECK(Core::MergeDeviceLearning({first_device.ExportLearning(),
                                   second_device.ExportLearning()},
                                  &account_learning));
  Core account;
  CHECK(account.ImportLearning(account_learning));
  CHECK(account.SelectedCount("刚刚") == 3);
  const auto original_merge = account_learning;
  CHECK(!Core::MergeDeviceLearning({first_device.ExportLearning(), "bad"},
                                   &account_learning));
  CHECK(account_learning == original_merge);

  const std::string source = "---\nname: test\n...\n你好\tni hao\t900\n";
  focus_core_handle* handle = focus_core_create();
  CHECK(handle != nullptr);
  CHECK(focus_core_load(handle, source.data(), source.size()) == 1);
  focus_core_prepare(handle);
  CHECK(focus_core_query(handle, "nihao", 8) > 0);
  char word[32] = {};
  CHECK(focus_core_candidate_word(handle, 0, word, sizeof(word)) ==
        std::string("你好").size() + 1);
  CHECK(std::string(word) == "你好");
  const std::string knowledge = "知识词\tzhishici\n";
  CHECK(focus_core_set_knowledge(handle, knowledge.data(), knowledge.size()) == 1);
  CHECK(focus_core_query(handle, "zhishici", 8) == 1);
  CHECK(focus_core_candidate_word(handle, 0, word, sizeof(word)) > 0);
  CHECK(std::string(word) == "知识词");
  focus_core_record_selection(handle, "你好");
  CHECK(focus_core_selected_count(handle, "你好") == 1);
  const size_t snapshot_size = focus_core_export_learning(handle, nullptr, 0);
  std::string snapshot(snapshot_size, '\0');
  CHECK(focus_core_export_learning(handle, snapshot.data(), snapshot.size()) == snapshot_size);
  focus_core_handle* imported = focus_core_create();
  CHECK(focus_core_import_learning(imported, snapshot.data(), snapshot_size - 1) == 1);
  CHECK(focus_core_selected_count(imported, "你好") == 1);
  focus_core_destroy(imported);
  focus_core_destroy(handle);
}

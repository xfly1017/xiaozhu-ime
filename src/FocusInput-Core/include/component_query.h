#ifndef FOCUS_COMPONENT_QUERY_H_
#define FOCUS_COMPONENT_QUERY_H_
#include <string>
#include <vector>
namespace focus_core {
struct ComponentAnswer { std::string word; std::string reading; };
inline std::vector<ComponentAnswer> QueryComponents(std::string raw) {
  if (raw.size() > 192) return {};
  for (const auto& separator : {std::string("'"), std::string(" "), std::string("，"), std::string("、")}) {
    size_t at;
    while ((at = raw.find(separator)) != std::string::npos) raw.erase(at, separator.size());
  }
  struct Entry { const char* a; const char* b; const char* structure; const char* word; const char* reading; };
  static const Entry entries[] = {
    {"ri","li","lr","㫑","zhǐ／shí"},
    {"mu","kou","tb","杏","xìng"}, {"kou","mu","tb","呆","dāi"},
    {"kou","mu","inside","困","kùn"}, {"mu","mu","lr","林","lín"},
    {"ri","yue","lr","明","míng"}, {"nv","zi","lr","好","hǎo"},
    {"ren","mu","lr","休","xiū"}, {"mu","mu","three","森","sēn"},
    {"niu","niu","three","犇","bēn"}, {"shui","shui","three","淼","miǎo"},
    {"huo","huo","three","焱","yàn"}, {"tu","tu","three","垚","yáo"},
    {"jin","jin","three","鑫","xīn"}, {"ri","ri","three","晶","jīng"},
    {"kou","kou","three","品","pǐn"}, {"ren","ren","three","众","zhòng"},
    {"sandianshui","qing","lr","清","qīng"},
    {"tishoupang","bai","lr","拍","pāi"},
    {"caozitou","hua","tb","花","huā"},
    {"yan","qing","lr","请","qǐng"}, {"xin","qing","lr","情","qíng"},
    {"ri","qing","lr","晴","qíng"}, {"mu","qing","lr","睛","jīng"},
    {"sandianshui","mu","lr","沐","mù"}, {"ren","yan","lr","信","xìn"},
    {"nv","ma","lr","妈","mā"}, {"kou","ma","lr","吗","ma"},
    {"tishoupang","ding","lr","打","dǎ"}, {"mu","zi","tb","李","lǐ"},
    {"ri","ri","tb","昌","chāng"}, {"xin","xin","three","惢","suǒ"},
  };
  std::vector<ComponentAnswer> result;
  const bool t9 = !raw.empty() && raw.find_first_not_of("23456789") == std::string::npos;
  auto normalize = [](std::string value) {
    for (const auto& pair : std::vector<std::pair<std::string,std::string>>{
        {"zuobian", "zuo"}, {"youbian", "you"}, {"shangbian", "shang"},
        {"xiabian", "xia"}, {"shangmian", "shang"}, {"xiamian", "xia"},
        {"limian", "li"}, {"waimian", "wai"}, {"yige", ""},
        {"yanzipang", "yan"}, {"shuxinpang", "xin"}, {"danliren", "ren"}}) {
      size_t at = 0;
      while ((at = value.find(pair.first, at)) != std::string::npos) {
        value.replace(at, pair.first.size(), pair.second); at += pair.second.size();
      }
    }
    return value;
  };
  const auto normalized = normalize(raw);
  auto is = [&](const std::string& pattern) {
    if (!t9) return normalized == normalize(pattern);
    std::string code;
    constexpr char keys[] = "22233344455566677778889999";
    for (char ch : pattern) { if (ch < 'a' || ch > 'z') return false; code += keys[ch - 'a']; }
    return code == raw;
  };
  for (const auto& entry : entries) {
    const std::string a = entry.a, b = entry.b, structure = entry.structure;
    bool matches = is("yige" + a + "yige" + b) || is("yige" + b + "yige" + a) || is(a + "jia" + b) || is(b + "jia" + a) || is(a + "he" + b + "zuchengshenmezi");
    if (structure == "three") matches = is("sange" + a) || is("san" + a) || is("sange" + a + "zuchengdezi");
    if (structure == "lr") matches = matches || is("zuo" + a + "you" + b) || is("zuobian" + a + "youbian" + b) || is("zuobianyige" + a + "youbianyige" + b) || is(a + "zipangjia" + b) || is(a + "pangjia" + b);
    if (structure == "tb") matches = matches || is(a + "shang" + b + "xia") || is("shang" + a + "xia" + b) || is(a + "xiamianyige" + b) || is(a + "zaishangmian" + b + "zaixiamian");
    if (structure == "inside") matches = is(a + "limianyige" + b) || is("yige" + a + "baozheyige" + b) || is(b + "waimianyige" + a);
    if (matches) result.push_back({entry.word, entry.reading});
  }
  return result;
}
}  // namespace focus_core
#endif

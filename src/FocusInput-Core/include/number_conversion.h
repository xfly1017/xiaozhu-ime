#ifndef FOCUS_NUMBER_CONVERSION_H_
#define FOCUS_NUMBER_CONVERSION_H_
#include <string>
#include <vector>
namespace focus_core {
inline std::vector<std::string> ConvertNumber(const std::string& input) {
  if (input.empty() || input.size() > 24) return {};
  const bool negative = input[0] == '-';
  const auto raw = input.substr(negative ? 1 : 0);
  const auto dot = raw.find('.');
  const auto integer = raw.substr(0, dot);
  const auto fraction = dot == std::string::npos ? std::string{} : raw.substr(dot + 1);
  if (integer.empty() || integer.size() > 12 || integer.find_first_not_of("0123456789") != std::string::npos ||
      fraction.find_first_not_of("0123456789") != std::string::npos ||
      (dot != std::string::npos && fraction.empty())) return {};
  const char* normal[] = {"零","一","二","三","四","五","六","七","八","九"};
  const char* financial[] = {"零","壹","贰","叁","肆","伍","陆","柒","捌","玖"};
  auto render = [&](bool money) {
    const auto digits = money ? financial : normal;
    const char* ordinaryUnits[] = {"","十","百","千"};
    const char* moneyUnits[] = {"","拾","佰","仟"};
    const auto units = money ? moneyUnits : ordinaryUnits;
    const char* groupUnits[] = {"","万","亿"};
    unsigned long long number = 0;
    for (char c : integer) number = number * 10 + c - '0';
    std::vector<unsigned> groups;
    do { groups.push_back(static_cast<unsigned>(number % 10000)); number /= 10000; } while (number);
    std::string text;
    bool pendingZero = false;
    for (size_t index = groups.size(); index-- > 0;) {
      const auto group = groups[index];
      if (!group) { if (!text.empty()) pendingZero = true; continue; }
      if (!text.empty() && (pendingZero || group < 1000)) text += digits[0];
      pendingZero = false;
      bool zero = false;
      unsigned divisor = 1000;
      for (int place = 3; place >= 0; --place, divisor /= 10) {
        const unsigned digit = group / divisor % 10;
        if (!digit) { if (!text.empty()) zero = true; continue; }
        if (zero && text.size() && text.compare(text.size() - std::string(digits[0]).size(), std::string(digits[0]).size(), digits[0]) != 0) text += digits[0];
        zero = false;
        if (!(text.empty() && !money && place == 1 && digit == 1)) text += digits[digit];
        text += units[place];
      }
      text += groupUnits[index];
    }
    if (text.empty()) text = digits[0];
    if (negative) text = "负" + text;
    if (money) {
      if (fraction.size() > 2) return std::string{};
      text += "元";
      const int jiao = fraction.empty() ? 0 : fraction[0] - '0';
      const int fen = fraction.size() < 2 ? 0 : fraction[1] - '0';
      if (jiao) text += std::string(digits[jiao]) + "角";
      if (fen) { if (!jiao) text += digits[0]; text += std::string(digits[fen]) + "分"; }
      if (!jiao && !fen) text += "整";
    } else if (!fraction.empty()) {
      text += "点";
      for (char c : fraction) text += digits[c - '0'];
    }
    return text;
  };
  std::vector<std::string> result{render(false)};
  const auto money = render(true);
  if (!money.empty()) result.push_back(money);
  return result;
}
}  // namespace focus_core
#endif

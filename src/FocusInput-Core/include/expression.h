#ifndef FOCUS_EXPRESSION_H_
#define FOCUS_EXPRESSION_H_
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace focus_core {
// Strict bounded arithmetic; never executes code or accesses external state.
inline std::string CalculateExpression(const std::string& input) {
  if (input.empty() || input.size() > 128 ||
      input.find_first_not_of("0123456789.+-*/() ") != std::string::npos ||
      input.find_first_of("+-*/") == std::string::npos) return {};
  struct Parser {
    const std::string& text;
    size_t at = 0;
    bool valid = true;
    void Space() { while (at < text.size() && text[at] == ' ') ++at; }
    bool Take(char ch) {
      Space();
      if (at == text.size() || text[at] != ch) return false;
      ++at; return true;
    }
    double Atom(int depth) {
      if (depth > 16) { valid = false; return 0; }
      if (Take('+')) return Atom(depth + 1);
      if (Take('-')) return -Atom(depth + 1);
      if (Take('(')) {
        const double value = Sum(depth + 1);
        if (!Take(')')) valid = false;
        return value;
      }
      Space();
      double value = 0, scale = 1;
      bool digit = false, point = false;
      while (at < text.size()) {
        const char ch = text[at];
        if (ch == '.' && !point) { point = true; ++at; continue; }
        if (ch < '0' || ch > '9') break;
        digit = true; ++at;
        if (point) { scale *= 0.1; value += (ch - '0') * scale; }
        else value = value * 10 + ch - '0';
      }
      if (!digit) valid = false;
      return value;
    }
    double Product(int depth) {
      double value = Atom(depth);
      for (;;) {
        if (Take('*')) value *= Atom(depth);
        else if (Take('/')) {
          const double divisor = Atom(depth);
          if (divisor == 0) { valid = false; return 0; }
          value /= divisor;
        } else return value;
      }
    }
    double Sum(int depth) {
      double value = Product(depth);
      for (;;) {
        if (Take('+')) value += Product(depth);
        else if (Take('-')) value -= Product(depth);
        else return value;
      }
    }
  } parser{input};
  const double value = parser.Sum(0);
  parser.Space();
  if (!parser.valid || parser.at != input.size() || !std::isfinite(value) ||
      std::abs(value) > 1e15) return {};
  std::ostringstream output;
  output.imbue(std::locale::classic());
  output << std::setprecision(12) << (value == 0 ? 0 : value);
  return output.str();
}
}  // namespace focus_core
#endif

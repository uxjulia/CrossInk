#pragma once

#include <strings.h>

#include <string>
#include <string_view>

namespace CssImports {
inline std::string_view trim(std::string_view s) {
  constexpr auto spaces = " \t\r\n\f";
  const auto first = s.find_first_not_of(spaces);
  if (first == s.npos) return {};
  return s.substr(first, s.find_last_not_of(spaces) - first + 1);
}

inline bool startsWith(std::string_view s, std::string_view prefix) {
  return s.size() >= prefix.size() && strncasecmp(s.data(), prefix.data(), prefix.size()) == 0;
}

// Only unconditional and screen styles apply to the reader. Leave print and
// unsupported media queries alone rather than applying them to every page.
inline std::string_view href(std::string_view value) {
  value = trim(value);
  const bool url = startsWith(value, "url(");
  if (url) value = trim(value.substr(4));
  if (value.empty()) return {};
  const bool quoted = value.front() == '"' || value.front() == '\'';
  if (!quoted && !url) return {};
  const char delimiter = quoted ? value.front() : ')';
  if (quoted) value.remove_prefix(1);
  const auto end = value.find(delimiter);
  if (end == value.npos) return {};
  const auto path = trim(value.substr(0, end));
  auto rest = trim(value.substr(end + 1));
  if (quoted && url) {
    if (!rest.starts_with(')')) return {};
    rest = trim(rest.substr(1));
  }
  if (!rest.empty() && !(rest.size() == 3 && startsWith(rest, "all")) &&
      !(rest.size() == 6 && startsWith(rest, "screen")))
    return {};
  if (path.starts_with("//") || path.find(':') != path.npos) return {};
  return path;
}

// CSS imports precede ordinary rules. Stop at the first rule so large sheets
// without imports only need one buffered read. Resume after a child by offset.
template <class Reader>
bool next(Reader& reader, size_t size, std::string& path) {
  path.clear();
  std::string statement;
  char quote = 0;
  size_t parentheses = 0;
  bool comment = false, star = false;
  while (reader.position() < size) {
    char c;
    if (reader.read(&c, 1) != 1) return false;
    if (comment) {
      if (star && c == '/') comment = false;
      star = c == '*';
      continue;
    }
    if (!quote && c == '*' && !statement.empty() && statement.back() == '/') {
      statement.back() = ' ';
      comment = true;
      star = false;
      continue;
    }
    if (!quote && c == '(') ++parentheses;
    if (!quote && c == ')' && parentheses) --parentheses;
    if (!quote && !parentheses && c == '{') break;
    if (!quote && !parentheses && c == ';') {
      const auto rule = trim(statement);
      if (startsWith(rule, "@import")) {
        const auto link = href(rule.substr(7));
        if (!link.empty()) {
          path.assign(link);
          return true;
        }
      } else if (!startsWith(rule, "@charset") && !startsWith(rule, "@layer"))
        break;
      statement.clear();
      continue;
    }
    if (c == '"' || c == '\'') {
      if (!quote)
        quote = c;
      else if (quote == c)
        quote = 0;
    }
    if (statement.size() >= 1100) break;
    statement += c;
    if (statement == "\xef\xbb\xbf") statement.clear();
  }
  return true;
}
}  // namespace CssImports

#include "command.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace cmd {

const char kHelpText[] =
    "enable | disable | move <deg> | movr <deg> | vel <rpm> | stop | status | clear | "
    "out on|off | set <key> <value> | get | zero | sync | wifi <ssid> <password> | wifi off | "
    "pd | reboot | help";

const char* errorText(Error e) {
  switch (e) {
    case Error::Ok:         return "ok";
    case Error::Empty:      return "empty command";
    case Error::Unknown:    return "unknown command (try: help)";
    case Error::MissingArg: return "missing argument";
    case Error::ExtraArg:   return "too many arguments";
    case Error::BadNumber:  return "not a number";
    case Error::OutOfRange: return "value out of range";
    case Error::TooLong:    return "argument too long";
  }
  return "?";
}

namespace {

constexpr int kMaxTokens = 4;
constexpr int kTokenLen = 65;  // 64 characters + terminator

struct Tokens {
  char t[kMaxTokens][kTokenLen];
  int n = 0;
};

// Splits a line into words. Returns Ok, TooLong or ExtraArg.
Error tokenize(const char* line, Tokens& tk) {
  const char* p = line;
  while (*p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    if (!*p) break;
    if (tk.n >= kMaxTokens) return Error::ExtraArg;
    char* dst = tk.t[tk.n];
    int len = 0;
    const bool quoted = *p == '"';
    if (quoted) ++p;
    while (*p && (quoted ? *p != '"' : (*p != ' ' && *p != '\t' && *p != '\r' && *p != '\n'))) {
      if (len >= kTokenLen - 1) return Error::TooLong;
      dst[len++] = *p++;
    }
    if (quoted && *p == '"') ++p;
    dst[len] = '\0';
    ++tk.n;
  }
  return Error::Ok;
}

void lower(char* s) {
  for (; *s; ++s) *s = static_cast<char>(std::tolower(static_cast<unsigned char>(*s)));
}

Error number(const char* s, double limit, double& out) {
  if (!*s) return Error::BadNumber;
  char* end = nullptr;
  const double v = std::strtod(s, &end);
  if (end == s || *end != '\0' || !std::isfinite(v)) return Error::BadNumber;
  if (std::fabs(v) > limit) return Error::OutOfRange;
  out = v;
  return Error::Ok;
}

struct Word { const char* name; Type type; int min_args; int max_args; };

const Word kWords[] = {
    {"enable", Type::Enable, 0, 0},   {"disable", Type::Disable, 0, 0},
    {"move", Type::Move, 1, 1},       {"movr", Type::MoveRel, 1, 1},
    {"vel", Type::Velocity, 1, 1},    {"stop", Type::Stop, 0, 0},
    {"status", Type::Status, 0, 0},   {"clear", Type::Clear, 0, 0},
    {"out", Type::Out, 1, 1},         {"set", Type::Set, 2, 2},
    {"get", Type::Get, 0, 0},         {"zero", Type::Zero, 0, 0},
    {"sync", Type::Sync, 0, 0},       {"wifi", Type::Wifi, 1, 2},
    {"pd", Type::Pd, 0, 0},           {"reboot", Type::Reboot, 0, 0},
    {"help", Type::Help, 0, 0},       {"?", Type::Help, 0, 0},
};

}  // namespace

Error parse(const char* line, Command& out) {
  out = Command();
  if (!line) return Error::Empty;

  Tokens tk;
  const Error te = tokenize(line, tk);
  if (te != Error::Ok) return te;
  if (tk.n == 0) return Error::Empty;

  lower(tk.t[0]);
  const Word* w = nullptr;
  for (const Word& cand : kWords)
    if (std::strcmp(cand.name, tk.t[0]) == 0) { w = &cand; break; }
  if (!w) return Error::Unknown;

  const int args = tk.n - 1;
  if (args < w->min_args) return Error::MissingArg;
  if (args > w->max_args) return Error::ExtraArg;
  out.type = w->type;

  switch (w->type) {
    case Type::Move:
    case Type::MoveRel:
      return number(tk.t[1], kMaxMove_deg, out.value);

    case Type::Velocity:
      return number(tk.t[1], kMaxVel_rpm, out.value);

    case Type::Out:
      lower(tk.t[1]);
      if (std::strcmp(tk.t[1], "on") == 0) out.on = true;
      else if (std::strcmp(tk.t[1], "off") == 0) out.on = false;
      else return Error::BadNumber;
      return Error::Ok;

    case Type::Set:
      lower(tk.t[1]);
      if (std::strlen(tk.t[1]) >= sizeof(out.key)) return Error::TooLong;
      std::strcpy(out.key, tk.t[1]);
      return number(tk.t[2], 1e9, out.value);

    case Type::Wifi:
      if (args == 1) {
        lower(tk.t[1]);
        if (std::strcmp(tk.t[1], "off") != 0) return Error::MissingArg;  // password missing
        out.on = false;
        return Error::Ok;
      }
      if (std::strlen(tk.t[1]) >= sizeof(out.text1)) return Error::TooLong;
      if (tk.t[1][0] == '\0') return Error::MissingArg;
      std::strcpy(out.text1, tk.t[1]);
      std::strcpy(out.text2, tk.t[2]);  // token length already bounds it to 64
      out.on = true;
      return Error::Ok;

    default:
      return Error::Ok;
  }
}

}  // namespace cmd

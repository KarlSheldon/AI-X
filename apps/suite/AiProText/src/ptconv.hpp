// AiProText text conversion: import / export formats and character sets.
#pragma once
#include <string>
#include <vector>

namespace pt {

// Style control codes embedded in document text (shown WYSIWYG, converted on export).
constexpr char STY_BOLD = 0x1c, STY_ITALIC = 0x1d, STY_UNDER = 0x1e;

struct FormatInfo { const char *id; const char *label; const char *ext; bool canImport, canExport; };
const std::vector<FormatInfo> &formats();

// fmt: txt latin1 utf8 cp437 atarist ascii rtf html md ftxt ws
std::string exportAs(const std::string &fmt, const std::string &text, const std::string &title, int flags);
std::string importAs(const std::string &fmt, const std::string &data);
std::string detectFormat(const std::string &path, const std::string &data);

// Character sets: latin1 utf8 cp437 atarist win1252 ascii
std::string convertCharset(const std::string &s, const std::string &from, const std::string &to);
std::string normalizeEol(const std::string &s);                       // CR/CRLF/LF -> LF
std::string applyEol(const std::string &s, const std::string &eol);   // LF -> eol
std::string detectEol(const std::string &s);
bool looksUtf8(const std::string &s);

} // namespace pt

#include "ptconv.hpp"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace pt {

const std::vector<FormatInfo> &formats() {
    static const std::vector<FormatInfo> f = {
        {"txt", "Plain text (Latin-1, as ProText)", ".txt", true, true},
        {"utf8", "Plain text (UTF-8)", ".txt", true, true},
        {"cp437", "Plain text (IBM PC / CP437)", ".txt", true, true},
        {"atarist", "Plain text (Atari ST)", ".txt", true, true},
        {"ascii", "Plain text (7-bit ASCII)", ".txt", false, true},
        {"rtf", "Rich Text Format", ".rtf", true, true},
        {"html", "HTML", ".html", true, true},
        {"md", "Markdown", ".md", true, true},
        {"ftxt", "IFF FTXT (Amiga standard text)", ".ftxt", true, true},
        {"ws", "WordStar document", ".ws", true, false},
        {"ps", "PostScript (laid out)", ".ps", false, true},
        {"pdf", "PDF (laid out)", ".pdf", false, true},
    };
    return f;
}

// ---------------------------------------------------------------- charsets
static const unsigned char cp437_lo[128] = {  // 0x80..0xFF -> latin1 (0 = none)
    0xC7,0xFC,0xE9,0xE2,0xE4,0xE0,0xE5,0xE7,0xEA,0xEB,0xE8,0xEF,0xEE,0xEC,0xC4,0xC5,
    0xC9,0xE6,0xC6,0xF4,0xF6,0xF2,0xFB,0xF9,0xFF,0xD6,0xDC,0xA2,0xA3,0xA5,0,0,
    0xE1,0xED,0xF3,0xFA,0xF1,0xD1,0xAA,0xBA,0xBF,0,0xAC,0xBD,0xBC,0xA1,0xAB,0xBB,
    '#','#','#','|','+','+','+','+','+','+','|','+','+','+','+','+',
    '+','+','+','+','-','+','+','+','+','+','+','+','+','=','+','+',
    '+','+','+','+','+','+','+','+','+','+','+','#','#','#','#','#',
    0,0xDF,0,0,0,0,0xB5,0,0,0,0,0,0,0,0,0,
    0,0xB1,0,0,0,0,0xF7,0,0xB0,0xB7,0xB7,0,0,0xB2,'#',0xA0};

static std::string cpToLatin1(const std::string &s, bool atari) {
    std::string r; r.reserve(s.size());
    for (unsigned char c : s) {
        if (c < 0x80) { r += (char)c; continue; }
        unsigned char m = cp437_lo[c - 0x80];
        if (atari && c == 0x9E) m = 0xDF;
        r += (char)(m ? m : '?');
    }
    return r;
}
static std::string latin1ToCp(const std::string &s, bool atari) {
    static std::map<unsigned char, unsigned char> rev, revA;
    if (rev.empty()) {
        for (int i = 0; i < 128; i++) { unsigned char m = cp437_lo[i]; if (m >= 0x80 && !rev.count(m)) rev[m] = (unsigned char)(0x80 + i); }
        revA = rev; revA[0xDF] = 0x9E;
    }
    auto &t = atari ? revA : rev;
    std::string r;
    for (unsigned char c : s) {
        if (c < 0x80) r += (char)c;
        else { auto it = t.find(c); r += (char)(it == t.end() ? '?' : it->second); }
    }
    return r;
}
static std::string win1252ToLatin1(const std::string &s) {
    std::string r;
    for (unsigned char c : s) {
        if (c >= 0x80 && c <= 0x9F) {
            switch (c) { case 0x91: case 0x92: r += '\''; break; case 0x93: case 0x94: r += '"'; break;
                case 0x96: case 0x97: r += '-'; break; case 0x85: r += "..."; break; case 0x95: r += (char)0xB7; break;
                case 0x80: r += "EUR"; break; case 0x99: r += "(tm)"; break; default: r += '?'; }
        } else r += (char)c;
    }
    return r;
}
static std::string cpToUtf8(unsigned cp) {
    std::string o;
    if (cp < 0x80) o += (char)cp;
    else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 0x3F)); }
    else { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
    return o;
}
static std::string latin1ToUtf8(const std::string &s) { std::string r; for (unsigned char c : s) r += cpToUtf8(c); return r; }
static std::string foldCp(unsigned cp) {
    switch (cp) {
        case 0x2013: case 0x2014: case 0x2212: return "-";
        case 0x2018: case 0x2019: case 0x201A: return "'";
        case 0x201C: case 0x201D: case 0x201E: return "\"";
        case 0x2026: return "..."; case 0x20AC: return "EUR"; case 0x2022: return "\xB7"; case 0x2122: return "(tm)";
        case 0x0152: return "OE"; case 0x0153: return "oe"; case 0x0160: return "S"; case 0x0161: return "s";
        case 0x2192: return "->"; case 0x2190: return "<-";
        default: return "?";
    }
}
static std::string utf8ToLatin1(const std::string &s) {
    std::string r;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        if (c < 0x80) { r += (char)c; i++; continue; }
        unsigned cp = 0; int n = 0;
        if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; n = 1; } else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; n = 2; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; n = 3; } else { r += (char)c; i++; continue; }
        bool ok = true; for (int k = 1; k <= n; k++) { if (i + k >= s.size() || (s[i + k] & 0xC0) != 0x80) { ok = false; break; } cp = (cp << 6) | (s[i + k] & 0x3F); }
        if (!ok) { r += (char)c; i++; continue; }
        i += n + 1;
        if (cp < 0x100) r += (char)cp; else r += foldCp(cp);
    }
    return r;
}
bool looksUtf8(const std::string &s) {
    bool any = false;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        if (c < 0x80) { i++; continue; }
        int n = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (n < 0 || i + n >= s.size()) return false;
        for (int k = 1; k <= n; k++) if ((s[i + k] & 0xC0) != 0x80) return false;
        any = true; i += n + 1;
    }
    return any;
}
static std::string toAscii(const std::string &s) {
    static const char *tr[] = {"A","A","A","A","Ae","A","AE","C","E","E","E","E","I","I","I","I","D","N","O","O","O","O","Oe","x","O","U","U","U","Ue","Y","Th","ss",
                               "a","a","a","a","ae","a","ae","c","e","e","e","e","i","i","i","i","d","n","o","o","o","o","oe","/","o","u","u","u","ue","y","th","y"};
    std::string r;
    for (unsigned char c : s) {
        if (c < 0x80) r += (char)c;
        else if (c >= 0xC0) r += tr[c - 0xC0];
        else if (c == 0xA0) r += ' ';
        else if (c == 0xA3) r += "GBP";
        else if (c == 0xA9) r += "(c)";
        else r += '?';
    }
    return r;
}
std::string convertCharset(const std::string &s, const std::string &from, const std::string &to) {
    if (from == to) return s;
    std::string l1;
    if (from == "utf8") l1 = utf8ToLatin1(s);
    else if (from == "cp437") l1 = cpToLatin1(s, false);
    else if (from == "atarist") l1 = cpToLatin1(s, true);
    else if (from == "win1252") l1 = win1252ToLatin1(s);
    else l1 = s;
    if (to == "utf8") return latin1ToUtf8(l1);
    if (to == "cp437") return latin1ToCp(l1, false);
    if (to == "atarist") return latin1ToCp(l1, true);
    if (to == "ascii") return toAscii(l1);
    return l1;
}
std::string normalizeEol(const std::string &s) {
    std::string r; r.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\r') { r += '\n'; if (i + 1 < s.size() && s[i + 1] == '\n') i++; } else r += s[i];
    }
    return r;
}
std::string applyEol(const std::string &s, const std::string &eol) {
    if (eol == "\n") return s;
    std::string r; for (char c : s) { if (c == '\n') r += eol; else r += c; } return r;
}
std::string detectEol(const std::string &s) {
    size_t p = s.find_first_of("\r\n");
    if (p == std::string::npos) return "\n";
    if (s[p] == '\n') return "\n";
    return (p + 1 < s.size() && s[p + 1] == '\n') ? "\r\n" : "\r";
}

// ---------------------------------------------------------------- HTML helpers
static const char *const ent_names[96] = {"nbsp","iexcl","cent","pound","curren","yen","brvbar","sect","uml","copy","ordf","laquo","not","shy","reg","macr",
    "deg","plusmn","sup2","sup3","acute","micro","para","middot","cedil","sup1","ordm","raquo","frac14","frac12","frac34","iquest",
    "Agrave","Aacute","Acirc","Atilde","Auml","Aring","AElig","Ccedil","Egrave","Eacute","Ecirc","Euml","Igrave","Iacute","Icirc","Iuml",
    "ETH","Ntilde","Ograve","Oacute","Ocirc","Otilde","Ouml","times","Oslash","Ugrave","Uacute","Ucirc","Uuml","Yacute","THORN","szlig",
    "agrave","aacute","acirc","atilde","auml","aring","aelig","ccedil","egrave","eacute","ecirc","euml","igrave","iacute","icirc","iuml",
    "eth","ntilde","ograve","oacute","ocirc","otilde","ouml","divide","oslash","ugrave","uacute","ucirc","uuml","yacute","thorn","yuml"};

static std::string htmlEsc(const std::string &s) {
    std::string r;
    for (unsigned char c : s) {
        if (c == '&') r += "&amp;"; else if (c == '<') r += "&lt;"; else if (c == '>') r += "&gt;"; else if (c == '"') r += "&quot;";
        else if (c >= 0xA0) { r += '&'; r += ent_names[c - 0xA0]; r += ';'; }
        else r += (char)c;
    }
    return r;
}
static std::string decodeEntity(const std::string &e) {
    if (e.empty()) return "";
    if (e[0] == '#') {
        long v = (e.size() > 1 && (e[1] == 'x' || e[1] == 'X')) ? strtol(e.c_str() + 2, nullptr, 16) : strtol(e.c_str() + 1, nullptr, 10);
        if (v < 0x100) return std::string(1, (char)v);
        return foldCp((unsigned)v);
    }
    if (e == "amp") return "&"; if (e == "lt") return "<"; if (e == "gt") return ">"; if (e == "quot") return "\""; if (e == "apos") return "'";
    for (int i = 0; i < 96; i++) if (e == ent_names[i]) return std::string(1, (char)(0xA0 + i));
    if (e == "ndash" || e == "mdash") return "-"; if (e == "hellip") return "..."; if (e == "lsquo" || e == "rsquo") return "'";
    if (e == "ldquo" || e == "rdquo") return "\"";
    return "";
}

// ---------------------------------------------------------------- export
static std::string expRtf(const std::string &t, const std::string &title) {
    std::string r = "{\\rtf1\\ansi\\ansicpg1252\\deff0{\\fonttbl{\\f0\\fmodern Courier New;}}";
    if (!title.empty()) r += "{\\info{\\title " + title + "}}";
    r += "\\f0\\fs22\\pard ";
    bool b = false, i = false, u = false;
    char buf[8];
    for (unsigned char c : t) {
        if (c == (unsigned char)STY_BOLD) { r += b ? "\\b0 " : "\\b "; b = !b; }
        else if (c == (unsigned char)STY_ITALIC) { r += i ? "\\i0 " : "\\i "; i = !i; }
        else if (c == (unsigned char)STY_UNDER) { r += u ? "\\ulnone " : "\\ul "; u = !u; }
        else if (c == '\n') r += "\\par\n";
        else if (c == '\t') r += "\\tab ";
        else if (c == '\\' || c == '{' || c == '}') { r += '\\'; r += (char)c; }
        else if (c >= 0x80) { snprintf(buf, sizeof buf, "\\'%02x", c); r += buf; }
        else if (c >= 0x20) r += (char)c;
    }
    r += "\\par\n}";
    return r;
}
static std::string expHtml(const std::string &t, const std::string &title) {
    std::string r = "<!DOCTYPE html>\n<html><head><meta charset=\"iso-8859-1\"><title>" + htmlEsc(title.empty() ? "Document" : title) +
                    "</title></head>\n<body>\n<p>";
    bool b = false, i = false, u = false; size_t n = t.size();
    for (size_t k = 0; k < n; k++) {
        unsigned char c = t[k];
        if (c == (unsigned char)STY_BOLD) { r += b ? "</b>" : "<b>"; b = !b; }
        else if (c == (unsigned char)STY_ITALIC) { r += i ? "</i>" : "<i>"; i = !i; }
        else if (c == (unsigned char)STY_UNDER) { r += u ? "</u>" : "<u>"; u = !u; }
        else if (c == '\n') {
            if (k + 1 < n && t[k + 1] == '\n') { while (k + 1 < n && t[k + 1] == '\n') k++; r += "</p>\n<p>"; }
            else r += "<br>\n";
        } else if (c == '\t') r += "&nbsp;&nbsp;&nbsp;&nbsp;";
        else if (c == ' ' && k + 1 < n && t[k + 1] == ' ') r += "&nbsp;";
        else r += htmlEsc(std::string(1, (char)c));
    }
    if (b) r += "</b>"; if (i) r += "</i>"; if (u) r += "</u>";
    r += "</p>\n</body></html>\n";
    return r;
}
static std::string expMd(const std::string &t) {
    std::string r; bool b = false, i = false;
    for (unsigned char c : t) {
        if (c == (unsigned char)STY_BOLD) { r += "**"; b = !b; }
        else if (c == (unsigned char)STY_ITALIC) { r += "*"; i = !i; }
        else if (c == (unsigned char)STY_UNDER) { /* no markdown underline */ }
        else r += (char)c;
    }
    if (b) r += "**"; if (i) r += "*";
    return r;
}
static std::string stripStyles(const std::string &t) { std::string r; for (char c : t) if (c != STY_BOLD && c != STY_ITALIC && c != STY_UNDER) r += c; return r; }
static void be32(std::string &s, unsigned v) { s += (char)(v >> 24); s += (char)(v >> 16); s += (char)(v >> 8); s += (char)v; }
static std::string expFtxt(const std::string &t) {
    std::string txt = stripStyles(t);
    std::string chrs = "CHRS"; be32(chrs, (unsigned)txt.size()); chrs += txt; if (txt.size() & 1) chrs += '\0';
    std::string r = "FORM"; be32(r, (unsigned)(4 + chrs.size())); r += "FTXT"; r += chrs; return r;
}
std::string exportAs(const std::string &fmt, const std::string &text, const std::string &title, int) {
    if (fmt == "rtf") return expRtf(text, title);
    if (fmt == "html") return expHtml(text, title);
    if (fmt == "md") return expMd(text);
    if (fmt == "ftxt") return expFtxt(text);
    std::string p = stripStyles(text);
    if (fmt == "utf8" || fmt == "cp437" || fmt == "atarist" || fmt == "ascii") return convertCharset(p, "latin1", fmt);
    return p;   // txt / latin1
}

// ---------------------------------------------------------------- import
static std::string impRtf(const std::string &d) {
    std::string out; bool b = false, i = false, u = false;
    struct St { bool skip; bool b, i, u; };
    std::vector<St> stk; bool skip = false;
    size_t n = d.size();
    auto setStyle = [&](bool &cur, bool want, char code) { if (cur != want) { out += code; cur = want; } };
    for (size_t k = 0; k < n; k++) {
        char c = d[k];
        if (c == '{') { stk.push_back({skip, b, i, u}); }
        else if (c == '}') { if (!stk.empty()) { St s = stk.back(); stk.pop_back(); skip = s.skip; if (!skip) { setStyle(b, s.b, STY_BOLD); setStyle(i, s.i, STY_ITALIC); setStyle(u, s.u, STY_UNDER); } } }
        else if (c == '\\') {
            if (k + 1 >= n) break;
            char e = d[k + 1];
            if (e == '\\' || e == '{' || e == '}') { if (!skip) out += e; k++; }
            else if (e == '\'') { if (k + 3 < n) { if (!skip) out += (char)strtol(d.substr(k + 2, 2).c_str(), nullptr, 16); k += 3; } }
            else if (e == '*') { skip = true; k++; }
            else if (e == '~') { if (!skip) out += (char)0xA0; k++; }
            else if (isalpha((unsigned char)e)) {
                size_t s = k + 1, w = s; while (w < n && isalpha((unsigned char)d[w])) w++;
                std::string word = d.substr(s, w - s); bool neg = false; long val = -1;
                if (w < n && (d[w] == '-' || isdigit((unsigned char)d[w]))) { if (d[w] == '-') { neg = true; w++; } size_t ds = w; while (w < n && isdigit((unsigned char)d[w])) w++; val = strtol(d.substr(ds, w - ds).c_str(), nullptr, 10); if (neg) val = -val; }
                if (w < n && d[w] == ' ') w++;
                k = w - 1;
                if (word == "fonttbl" || word == "colortbl" || word == "stylesheet" || word == "info" || word == "pict" || word == "header" || word == "footer") skip = true;
                else if (skip) {}
                else if (word == "par" || word == "line" || word == "sect") out += '\n';
                else if (word == "tab") out += '\t';
                else if (word == "b") setStyle(b, val != 0, STY_BOLD);
                else if (word == "i") setStyle(i, val != 0, STY_ITALIC);
                else if (word == "ul") setStyle(u, true, STY_UNDER);
                else if (word == "ulnone") setStyle(u, false, STY_UNDER);
                else if (word == "u" && val >= 0) { out += val < 0x100 ? std::string(1, (char)val) : foldCp((unsigned)val); if (k + 1 < n && d[k + 1] == '?') k++; }
                else if (word == "emdash" || word == "endash") out += '-';
                else if (word == "lquote" || word == "rquote") out += '\'';
                else if (word == "ldblquote" || word == "rdblquote") out += '"';
            } else k++;
        }
        else if (c == '\r' || c == '\n') {}
        else if (!skip) out += c;
    }
    while (!out.empty() && out.back() == '\n') out.pop_back();
    out += '\n';
    return out;
}
static std::string impHtml(const std::string &d) {
    std::string out; bool pre = false, skip = false, lastSpace = true; size_t n = d.size();
    auto nl = [&]() { while (!out.empty() && out.back() == ' ') out.pop_back(); if (out.empty() || out.back() != '\n') out += '\n'; lastSpace = true; };
    auto para = [&]() { nl(); if (out.size() < 2 || out[out.size() - 2] != '\n') out += '\n'; };
    for (size_t k = 0; k < n; k++) {
        char c = d[k];
        if (c == '<') {
            size_t e = d.find('>', k); if (e == std::string::npos) break;
            std::string tag = d.substr(k + 1, e - k - 1); k = e;
            if (tag.compare(0, 3, "!--") == 0) { size_t ce = d.find("-->", k); if (ce == std::string::npos) break; k = ce + 2; continue; }
            bool close = !tag.empty() && tag[0] == '/'; if (close) tag.erase(0, 1);
            std::string nm; for (char ch : tag) { if (isalnum((unsigned char)ch)) nm += (char)tolower(ch); else break; }
            if (nm == "script" || nm == "style" || nm == "head") skip = !close;
            else if (skip) {}
            else if (nm == "br") nl();
            else if (nm == "p" || nm == "div" || nm[0] == 'h' && nm.size() == 2 && isdigit((unsigned char)nm[1]) || nm == "table" || nm == "ul" || nm == "ol" || nm == "blockquote") { close ? para() : para(); }
            else if (nm == "li") { if (!close) { nl(); out += "* "; } }
            else if (nm == "tr") nl();
            else if (nm == "td" || nm == "th") { if (close) { out += '\t'; } }
            else if (nm == "pre") pre = !close;
            else if (nm == "b" || nm == "strong") out += STY_BOLD;
            else if (nm == "i" || nm == "em") out += STY_ITALIC;
            else if (nm == "u") out += STY_UNDER;
        } else if (skip) {}
        else if (c == '&') {
            size_t e = d.find(';', k);
            if (e != std::string::npos && e - k < 10) { out += decodeEntity(d.substr(k + 1, e - k - 1)); k = e; lastSpace = false; } else { out += '&'; lastSpace = false; }
        } else if (pre) out += c;
        else if (isspace((unsigned char)c)) { if (!lastSpace) { out += ' '; lastSpace = true; } }
        else { out += c; lastSpace = false; }
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) out.pop_back();
    out += '\n';
    return out;
}
static std::string impMd(const std::string &d) {
    std::string out; size_t n = d.size(); bool bold = false, ital = false;
    size_t k = 0; bool bol = true;
    while (k < n) {
        char c = d[k];
        if (bol && c == '#') { while (k < n && d[k] == '#') k++; while (k < n && d[k] == ' ') k++; bol = false; continue; }
        if (c == '*' && k + 1 < n && d[k + 1] == '*') { out += STY_BOLD; bold = !bold; k += 2; bol = false; continue; }
        if (c == '*' || c == '_') { if (k + 1 < n && !isspace((unsigned char)d[k + 1]) || ital) { out += STY_ITALIC; ital = !ital; k++; bol = false; continue; } }
        if (c == '`') { k++; continue; }
        if (c == '[') {
            size_t e = d.find(']', k);
            if (e != std::string::npos && e + 1 < n && d[e + 1] == '(') {
                size_t pe = d.find(')', e);
                if (pe != std::string::npos) { out += d.substr(k + 1, e - k - 1) + " (" + d.substr(e + 2, pe - e - 2) + ")"; k = pe + 1; bol = false; continue; }
            }
        }
        out += c; bol = c == '\n'; k++;
    }
    if (bold) out += STY_BOLD; if (ital) out += STY_ITALIC;
    return out;
}
static std::string impFtxt(const std::string &d) {
    std::string out; size_t p = 12;
    if (d.size() < 12 || d.compare(0, 4, "FORM") != 0 || d.compare(8, 4, "FTXT") != 0) return d;
    while (p + 8 <= d.size()) {
        unsigned len = ((unsigned char)d[p + 4] << 24) | ((unsigned char)d[p + 5] << 16) | ((unsigned char)d[p + 6] << 8) | (unsigned char)d[p + 7];
        if (d.compare(p, 4, "CHRS") == 0 && p + 8 + len <= d.size()) out += d.substr(p + 8, len);
        p += 8 + len + (len & 1);
    }
    return out;
}
static std::string impWs(const std::string &d) {
    std::string out;
    for (unsigned char c : d) {
        unsigned char x = c & 0x7F;
        if (x == 0x02) out += STY_BOLD; else if (x == 0x13) out += STY_UNDER; else if (x == 0x19) out += STY_ITALIC;
        else if (x == '\r') {} else if (x == 0x0E || x == 0x0F || x == 0x1A) {}
        else out += (char)x;
    }
    out = normalizeEol(out);
    std::string r; size_t p = 0;
    while (p < out.size()) {
        size_t e = out.find('\n', p); if (e == std::string::npos) e = out.size();
        std::string l = out.substr(p, e - p);
        if (l.size() >= 3 && l[0] == '.' && isalpha((unsigned char)l[1]) && isalpha((unsigned char)l[2])) l[0] = '>';
        r += l; if (e < out.size()) r += '\n'; p = e + 1;
    }
    return r;
}
std::string importAs(const std::string &fmt, const std::string &data) {
    std::string t;
    if (fmt == "rtf") t = impRtf(data);
    else if (fmt == "html") t = impHtml(data);
    else if (fmt == "md") t = impMd(data);
    else if (fmt == "ftxt") t = impFtxt(data);
    else if (fmt == "ws") t = impWs(data);
    else if (fmt == "utf8" || fmt == "cp437" || fmt == "atarist" || fmt == "win1252") t = convertCharset(data, fmt, "latin1");
    else t = data;
    if (fmt == "rtf" || fmt == "html" || fmt == "md") { std::string tt = convertCharset(t, "latin1", "latin1"); return normalizeEol(tt); }
    return normalizeEol(t);
}
std::string detectFormat(const std::string &path, const std::string &d) {
    std::string ext; size_t dot = path.rfind('.');
    if (dot != std::string::npos) for (size_t i = dot + 1; i < path.size(); i++) ext += (char)tolower((unsigned char)path[i]);
    if (d.compare(0, 5, "{\\rtf") == 0) return "rtf";
    if (d.size() > 12 && d.compare(0, 4, "FORM") == 0 && d.compare(8, 4, "FTXT") == 0) return "ftxt";
    if (ext == "html" || ext == "htm") return "html";
    if (ext == "md" || ext == "markdown") return "md";
    if (ext == "ws" || ext == "wsd") return "ws";
    if (looksUtf8(d)) return "utf8";
    return "txt";
}

} // namespace pt

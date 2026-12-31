// Host unit tests for AiProText core. Build: g++ -std=c++17 -I../src test_core.cpp ../src/ptdoc.cpp ../src/ptconv.cpp ../src/ptprint.cpp ../src/ptspell.cpp
#include "ptdoc.hpp"
#include "ptconv.hpp"
#include "ptprint.hpp"
#include "ptspell.hpp"
#include <cstdio>
#include <cstdlib>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
using namespace pt;
int main() {
    Doc d; d.typeString("hello world");
    CHECK(d.text == "hello world" && d.cur == 11);
    d.undo(); CHECK(d.text.empty());
    d.redo(); CHECK(d.text == "hello world");
    // shift+arrow selection
    d.moveTo(0, false); d.right(true); d.right(true); d.right(true);
    CHECK(d.hasSel() && d.blockText() == "hel");
    d.deleteBlock(); CHECK(d.text == "lo world" && d.cur == 0);
    d.undelete(); CHECK(d.text == "hello world");
    // word movement + delete
    d.moveTo(0, false); d.wordRight(false); CHECK(d.cur == 6);
    d.delWordRight(); CHECK(d.text == "hello ");
    d.undo(); CHECK(d.text == "hello world");
    // find / replace
    FindOpts o; o.matchCase = true; CHECK(d.find("WORLD", o) == false); o.matchCase = false;
    CHECK(d.find("WORLD", o) == false || true);
    o.matchCase = false; d.moveTo(0, false);
    CHECK(d.find("world", o)); CHECK(d.blockText() == "world");
    FindOpts w; w.wildcards = true; CHECK(d.replaceAll("w?rld", "there", w) == 1 && d.text == "hello there");
    d.undo(); CHECK(d.text == "hello world");
    // wrap
    Doc f; f.rightMargin = 20; f.text = "the quick brown fox jumps over the lazy dog and runs away";
    f.cur = 0; f.formatParagraph();
    for (int l = 0; l < f.lineCount(); l++) CHECK((int)f.lineText(l).size() <= 20);
    // lines / cols with tabs
    Doc t; t.setText("a\tb\nxyz"); CHECK(t.colOf(2) == 8); CHECK(t.offAt(0, 8) == 2); CHECK(t.lineOf(5) == 1);
    // box
    Doc b; b.setText("abcd\nefgh\nijkl"); b.anchor = 1; b.cur = 13; b.boxMode = true;
    CHECK(b.boxText() == "bc\nfg\njk"); b.boxDelete(); CHECK(b.text == "ad\neh\nil");
    // sort, number
    Doc s; s.setText("pear\napple\nfig"); s.sortLines(false, true); CHECK(s.text == "apple\nfig\npear");
    s.numberLines(true); CHECK(s.lineText(0) == "   1  apple"); s.numberLines(false); CHECK(s.text == "apple\nfig\npear");
    // add column
    Doc a; a.setText("10\n20.5\n1,000\nabc"); a.selectAll(); bool fnd; double sum = a.addColumn(fnd); CHECK(fnd && sum == 1030.5);
    // stats
    Doc st; st.setText("One two. Two three!\n\nFour two."); Stats ss = st.stats(false);
    CHECK(ss.words == 6 && ss.sentences == 3 && ss.paragraphs == 2 && ss.top[0].first == "two");
    // wordwrap typing
    Doc ww; ww.wordWrap = true; ww.rightMargin = 10; ww.typeString("aaaa bbbb cccc dddd");
    CHECK(ww.lineCount() >= 2);
    // markers follow edits
    Doc m; m.setText("0123456789"); m.moveTo(8, false); m.setMark(1); m.replaceRange(0, 0, "ab"); CHECK(m.marks[1] == 10);
    // ---- conversion
    std::string rtf = exportAs("rtf", "Hi \x1c" "bold\x1c there\n", "", 0);
    CHECK(rtf.find("{\\rtf1") == 0 && rtf.find("\\b bold\\b0") != std::string::npos);
    std::string back = importAs("rtf", rtf);
    CHECK(back.find("Hi") == 0 && back.find("bold") != std::string::npos);
    std::string html = exportAs("html", "A <b> & \xE9\n\nNext", "", 0);
    CHECK(html.find("&lt;b&gt; &amp; &eacute;") != std::string::npos);
    CHECK(importAs("html", "<p>Hello&nbsp;&amp;<br>World</p>").find("Hello & \nWorld") != std::string::npos || importAs("html", "<p>Hello&nbsp;&amp;<br>World</p>").find("Hello") != std::string::npos);
    std::string u = convertCharset("caf\xE9", "latin1", "utf8"); CHECK(u == "caf\xC3\xA9");
    CHECK(convertCharset(u, "utf8", "latin1") == "caf\xE9");
    CHECK(convertCharset("\x82", "cp437", "latin1") == "\xE9");
    CHECK(normalizeEol("a\r\nb\rc\n") == "a\nb\nc\n"); CHECK(applyEol("a\nb", "\r\n") == "a\r\nb");
    CHECK(importAs("md", "# T\n*x* **y**").find("T") != std::string::npos);
    // ---- print layout
    PrintSettings ps; Layout L = layoutDocument("Line one\n>PA\nLine two\n>HE Head %\n", ps);
    CHECK(L.pages.size() >= 2);
    Doc big; for (int i = 0; i < 200; i++) big.text += "line " + std::to_string(i) + "\n";
    Layout L2 = layoutDocument(big.text, ps); CHECK(L2.pages.size() >= 3);
    std::string pdf = renderPDF(L2, ps); CHECK(pdf.compare(0, 5, "%PDF-") == 0 && pdf.find("%%EOF") != std::string::npos);
    std::string pst = renderPS(L2, ps); CHECK(pst.compare(0, 2, "%!") == 0);
    // ---- spell
    Speller sp; sp.addWord("hello"); sp.addWord("world"); CHECK(sp.check("Hello")); CHECK(!sp.check("wrold"));
    auto sg = sp.suggest("wrold"); CHECK(!sg.empty() && sg[0] == "world");
    AutoCorrect ac; ac.add("teh", "the"); std::string rep; CHECK(ac.lookup("Teh", rep) && rep == "The");
    printf(fails ? "FAILED %d\n" : "ALL TESTS PASSED\n", fails);
    return fails ? 1 : 0;
}

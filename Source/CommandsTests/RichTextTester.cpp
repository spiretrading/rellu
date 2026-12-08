#include <map>
#include <string>
#include <utility>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/RichText.hpp"
#include "Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  const auto LOCALE = RichTextLocale(1252, 1033, 4105);

  TextStyle make_style(std::string family, std::string style,
      std::string postscript, double size, Color color) {
    auto result = TextStyle();
    result.m_font = Font(std::move(family), std::move(style),
      std::move(postscript), size);
    result.m_color = color;
    return result;
  }

  std::string encode_test_page(char32_t character, int code_page) {
    auto pages = std::map<std::pair<int, char32_t>, std::string>({
      {{950, 0x4E2D}, "\xa4\xa4"}, {{950, 0x6587}, "\xa4\xe5"},
      {{950, 0x65E5}, "\xa4\xe9"}, {{950, 0x672C}, "\xa5\xbb"},
      {{950, 0x8A9E}, "\xbb\x79"}, {{932, 0x3072}, "\x82\xd0"},
      {{932, 0x3089}, "\x82\xe7"}, {{932, 0x304C}, "\x82\xaa"},
      {{932, 0x306A}, "\x82\xc8"}, {{949, 0xD55C}, "\xc7\xd1"},
      {{949, 0xAD6D}, "\xb1\xb9"}, {{949, 0xC5B4}, "\xbe\xee"}});
    auto entry = pages.find(std::pair(code_page, character));
    if(entry != pages.end()) {
      return entry->second;
    }
    auto shift = [&] (char32_t first, char32_t last, char32_t base) {
      if(character < first || character > last) {
        return std::string();
      }
      return std::string(1, static_cast<char>(character - first + base));
    };
    if(code_page == 1251) {
      return shift(0x0410, 0x044F, 0xC0);
    } else if(code_page == 1253) {
      return shift(0x0391, 0x03CE, 0xC1);
    } else if(code_page == 874) {
      return shift(0x0E01, 0x0E5B, 0xA1);
    }
    return encode_known_code_page(character, code_page);
  }

  RichTextFace find_roboto_face(const Font& font) {
    if(font.m_style == "SemiBold") {
      return RichTextFace();
    }
    return find_named_face(font);
  }

  Text make_paragraphs() {
    auto content = std::u16string(
      u"Bold red Italic blue under Plain grey strike\nSecond paragraph");
    auto text = Text();
    text.m_content = Shared(content);
    auto bold = make_style("Roboto", "Bold", "Roboto-Bold", 24,
      make_color(220, 20, 30));
    auto italic = make_style("Roboto", "Italic", "Roboto-Italic", 16,
      make_color(20, 60, 230));
    italic.m_is_underlined = true;
    auto plain = make_style("Segoe UI", "Regular", "SegoeUI", 20,
      make_color(112, 112, 112));
    plain.m_is_struck_through = true;
    text.m_base_style = bold;
    text.m_runs.push_back(TextRun(9, bold));
    text.m_runs.push_back(TextRun(18, italic));
    text.m_runs.push_back(TextRun(18, plain));
    text.m_runs.push_back(TextRun(16, make_style(
      "Roboto", "Regular", "Roboto-Regular", 12, make_color(0, 0, 0))));
    return text;
  }

  std::string terminate(std::string rich) {
    rich += '\0';
    return rich;
  }
}

TEST_SUITE("RichText") {
  TEST_CASE("paragraphs") {
    auto text = make_paragraphs();
    auto header = std::string("{\\rtf1\\fbidis\\ansi\\ansicpg1252\\deff0"
      "\\nouicompat\\deflang1033");
    REQUIRE(write_rich_text(text, 0, 61, LOCALE) == terminate(header +
      "{\\fonttbl{\\f0\\fnil Roboto;}{\\f1\\fnil Segoe UI;}}\r\n"
      "{\\colortbl ;\\red220\\green20\\blue30;\\red20\\green60\\blue230;"
      "\\red112\\green112\\blue112;\\red0\\green0\\blue0;}\r\n"
      "{\\*\\generator Riched20 10.0.26100}\\viewkind4\\uc1 \r\n"
      "\\pard\\cf1\\b\\f0\\fs36\\lang4105\\fstretch5 Bold red \\cf2\\ul\\b0"
      "\\i\\fs24 Italic blue under \\cf3\\ulnone\\i0\\strike\\f1\\fs30 "
      "Plain grey strike\\par\r\n\\cf4\\strike0\\f0\\fs18 Second paragraph"
      "\\par\r\n}\r\n"));
    REQUIRE(write_rich_text(text, 5, 15, LOCALE) == terminate(header +
      "{\\fonttbl{\\f0\\fnil Roboto;}}\r\n"
      "{\\colortbl ;\\red220\\green20\\blue30;\\red20\\green60\\blue230;}"
      "\r\n\\uc1 \r\n\\pard\\cf1\\b\\f0\\fs36\\lang4105\\fstretch5 red "
      "\\cf2\\ul\\b0\\i\\fs24 Italic}\r\n"));
    REQUIRE(write_rich_text(text, 45, 61, LOCALE) == terminate(header +
      "{\\fonttbl{\\f0\\fnil Roboto;}}\r\n{\\colortbl ;\\red0\\green0"
      "\\blue0;}\r\n\\uc1 \r\n\\pard\\cf1\\f0\\fs18\\lang4105\\fstretch5 "
      "Second paragraph}\r\n"));
    REQUIRE(write_rich_text(text, 0, 45, LOCALE) == terminate(header +
      "{\\fonttbl{\\f0\\fnil Roboto;}{\\f1\\fnil Segoe UI;}}\r\n"
      "{\\colortbl ;\\red220\\green20\\blue30;\\red20\\green60\\blue230;"
      "\\red112\\green112\\blue112;}\r\n"
      "{\\*\\generator Riched20 10.0.26100}\\viewkind4\\uc1 \r\n"
      "\\pard\\cf1\\b\\f0\\fs36\\lang4105\\fstretch5 Bold red \\cf2\\ul\\b0"
      "\\i\\fs24 Italic blue under \\cf3\\ulnone\\i0\\strike\\f1\\fs30 "
      "Plain grey strike\\par\r\n}\r\n"));
  }

  TEST_CASE("weights_and_scripts") {
    auto content = std::u16string(
      u"supA supB subC lower Title light semi black bold reg med reg\nP2");
    auto text = Text();
    text.m_content = Shared(content);
    auto base = make_style(
      "Roboto", "Regular", "Roboto-Regular", 40, make_color(0, 0, 0));
    auto add = [&] (std::size_t length, TextStyle style) {
      text.m_runs.push_back(TextRun(length, std::move(style)));
    };
    auto style = base;
    style.m_script = TextScript::SUPERSCRIPT;
    add(5, style);
    style.m_font.m_size = 12;
    add(5, style);
    style.m_font.m_size = 30;
    style.m_script = TextScript::SUBSCRIPT;
    add(5, style);
    style = base;
    style.m_transform = TextTransform::LOWERCASE;
    add(6, style);
    style.m_transform = TextTransform::TITLE_CASE;
    add(6, style);
    auto weighted = [&] (std::string name) {
      return make_style("Roboto", name, "Roboto-" + name, 40,
        make_color(0, 0, 0));
    };
    add(6, weighted("Light"));
    add(5, weighted("SemiBold"));
    add(6, weighted("Black"));
    add(5, weighted("Bold"));
    add(4, base);
    add(4, weighted("Medium"));
    add(6, base);
    text.m_base_style = base;
    text.m_paragraph_style.m_alignment = TextAlignment::RIGHT;
    text.m_paragraph_style.m_paragraph_spacing = 10;
    REQUIRE(write_rich_text(text, 0, content.size(), LOCALE,
      find_roboto_face) == terminate("{\\rtf1\\fbidis\\ansi\\ansicpg1252"
      "\\deff0\\nouicompat\\deflang1033{\\fonttbl{\\f0\\fnil Roboto;}}\r\n"
      "{\\colortbl ;\\red0\\green0\\blue0;}\r\n"
      "{\\*\\generator Riched20 10.0.26100}\\viewkind4\\uc1 \r\n"
      "\\pard\\sa150\\qr\\cf1\\super\\f0\\fs52\\lang4105\\fstretch5 supA "
      "\\fs16 supB \\sub\\fs39 subC \\nosupersub\\fs60 lower Title "
      "\\fweight300 light \\fweight400 semi \\fweight900\\b black "
      "\\fweight700 bold \\b0 reg \\fweight500 med \\fweight400 reg\\par\r\n"
      "P2\\par\r\n}\r\n"));
  }

  TEST_CASE("spacing_and_characters") {
    auto content =
      std::u16string(u"Spaced Upper sup sub link \u00e9\u4e2d{\\}\tend");
    auto text = Text();
    text.m_content = Shared(content);
    auto base = make_style("Roboto", "Medium", "Roboto-Medium", 20,
      make_color(10, 120, 40));
    auto spaced = base;
    spaced.m_letter_spacing = 200;
    auto upper = base;
    upper.m_transform = TextTransform::UPPERCASE;
    auto sup = base;
    sup.m_script = TextScript::SUPERSCRIPT;
    auto sub = base;
    sub.m_script = TextScript::SUBSCRIPT;
    text.m_base_style = base;
    text.m_runs.push_back(TextRun(7, spaced));
    text.m_runs.push_back(TextRun(6, upper));
    text.m_runs.push_back(TextRun(4, sup));
    text.m_runs.push_back(TextRun(4, sub));
    text.m_runs.push_back(TextRun(content.size() - 21, base));
    text.m_paragraph_style.m_alignment = TextAlignment::CENTER;
    text.m_paragraph_style.m_line_height = 40;
    auto write = [&] (RichTextEncoding encoding) {
      return write_rich_text(text, 0, content.size(), LOCALE,
        find_named_face, encode_test_page, encoding);
    };
    auto header = std::string("\\fbidis\\ansi\\ansicpg1252\\deff0"
      "\\nouicompat\\deflang1033{\\fonttbl{\\f0\\fnil Roboto;}"
      "{\\f1\\fnil\\fcharset136 Yu Gothic UI;}}\r\n"
      "{\\colortbl ;\\red10\\green120\\blue40;}\r\n"
      "{\\*\\generator Riched20 10.0.26100}\\viewkind4\\uc1 \r\n"
      "\\pard\\sl-600\\slmult0\\qc\\cf1\\expndtw60\\fweight500\\f0\\fs30"
      "\\lang4105\\fstretch5 Spaced \\expndtw0\\caps Upper \\super\\caps0"
      "\\fs26 sup \\sub sub \\nosupersub\\fs30 link ");
    REQUIRE(write(RichTextEncoding::ANSI) == terminate("{\\rtf1" + header +
      "\\'e9\\f1\\'a4\\'a4\\{\\\\\\}\\f0\\tab end\\par\r\n}\r\n"));
    REQUIRE(write(RichTextEncoding::UTF8) == terminate("{\\urtf1" + header +
      "\xc3\xa9\\f1 \xe4\xb8\xad\\{\\\\\\}\\f0\\tab end\\par\r\n}\r\n"));
    REQUIRE(write(RichTextEncoding::REFERENCES) == terminate("{\\rtf1" +
      header + "\\uc1\\u233\\'e9\\f1\\uc2\\u20013\\'a4\\'a4\\{\\\\\\}\\f0"
      "\\tab end\\par\r\n}\r\n"));
  }

  TEST_CASE("foreign_scripts") {
    auto content = std::u16string(u"\u041f\u0440\u0438\u0432\u0435\u0442\n"
      u"\u0393\u03b5\u03b9\u03ac\n\u4e2d\u6587\n"
      u"\u65e5\u672c\u8a9e \u3072\u3089\u304c\u306a\n\ud55c\uad6d\uc5b4\n"
      u"\u05e9\u05dc\u05d5\u05dd\n\u0645\u0631\u062d\u0628\u0627\n"
      u"\u0e44\u0e17\u0e22\n\u0939\u093f\u0928\u094d\u0926\u0940\n"
      u"\u0160\u0151\u0142\u0103 \u0110\u1ea1\n"
      u"\u2713\u2192\u2605 \U0001F600");
    auto text = Text();
    text.m_content = Shared(content);
    text.m_base_style = make_style(
      "Roboto", "Regular", "Roboto-Regular", 20, make_color(0, 0, 0));
    auto write = [&] (RichTextEncoding encoding) {
      return write_rich_text(text, 0, content.size(), LOCALE,
        find_named_face, encode_test_page, encoding);
    };
    auto header = std::string("\\fbidis\\ansi\\ansicpg1252\\deff0"
      "\\nouicompat\\deflang1033{\\fonttbl{\\f0\\fnil\\fcharset204 Roboto;}"
      "{\\f1\\fnil Roboto;}{\\f2\\fnil\\fcharset161 Roboto;}"
      "{\\f3\\fnil\\fcharset136 Yu Gothic UI;}"
      "{\\f4\\fnil\\fcharset128 Yu Gothic UI;}"
      "{\\f5\\fnil\\fcharset129 Malgun Gothic;}"
      "{\\f6\\fnil\\fcharset222 Leelawadee UI;}"
      "{\\f7\\fnil\\fcharset1 Nirmala UI;}}\r\n"
      "{\\colortbl ;\\red0\\green0\\blue0;}\r\n"
      "{\\*\\generator Riched20 10.0.26100}\\viewkind4\\uc1 \r\n"
      "\\pard\\ltrpar\\cf1\\f0\\fs30\\lang1049\\fstretch5");
    REQUIRE(write(RichTextEncoding::ANSI) == terminate("{\\rtf1" + header +
      "\\'cf\\'f0\\'e8\\'e2\\'e5\\'f2\\f1\\lang4105\\par\r\n"
      "\\f2\\lang1032\\'c3\\'e5\\'e9\\'dc\\f1\\lang4105\\par\r\n"
      "\\f3\\'a4\\'a4\\'a4\\'e5\\f1\\par\r\n"
      "\\f3\\'a4\\'e9\\'a5\\'bb\\'bb\\'79\\f1  \\f4\\'82\\'d0\\'82\\'e7\\'82"
      "\\'aa\\'82\\'c8\\f1\\par\r\n"
      "\\f5\\'c7\\'d1\\'b1\\'b9\\'be\\'ee\\f1\\par\r\n"
      "\\u1513?\\u1500?\\u1493?\\u1501?\\par\r\n"
      "\\u1605?\\u1585?\\u1581?\\u1576?\\u1575?\\par\r\n"
      "\\f6\\lang1054\\'e4\\'b7\\'c2\\f1\\lang4105\\par\r\n"
      "\\f7\\lang1081\\u2361?\\u2367?\\u2344?\\u2381?\\u2342?\\u2368?\\f1"
      "\\lang4105\\par\r\n"
      "\\'8a\\u337?\\u322?\\u259? \\u272?\\u7841?\\par\r\n"
      "\\u10003?\\u8594?\\u9733? \\u-10179?\\u-8704?\\par\r\n}\r\n"));
    REQUIRE(write(RichTextEncoding::UTF8) == terminate("{\\urtf1" + header +
      " \xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82\\f1\\lang4105"
      "\\par\r\n"
      "\\f2\\lang1032 \xce\x93\xce\xb5\xce\xb9\xce\xac\\f1\\lang4105\\par\r\n"
      "\\f3 \xe4\xb8\xad\xe6\x96\x87\\f1\\par\r\n"
      "\\f3 \xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e\\f1  \\f4 \xe3\x81\xb2\xe3"
      "\x82\x89\xe3\x81\x8c\xe3\x81\xaa\\f1\\par\r\n"
      "\\f5 \xed\x95\x9c\xea\xb5\xad\xec\x96\xb4\\f1\\par\r\n"
      "\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d\\par\r\n"
      "\xd9\x85\xd8\xb1\xd8\xad\xd8\xa8\xd8\xa7\\par\r\n"
      "\\f6\\lang1054 \xe0\xb9\x84\xe0\xb8\x97\xe0\xb8\xa2\\f1\\lang4105"
      "\\par\r\n"
      "\\f7\\lang1081 \xe0\xa4\xb9\xe0\xa4\xbf\xe0\xa4\xa8\xe0\xa5\x8d\xe0"
      "\xa4\xa6\xe0\xa5\x80\\f1\\lang4105\\par\r\n"
      "\xc5\xa0\xc5\x91\xc5\x82\xc4\x83 \xc4\x90\xe1\xba\xa1\\par\r\n"
      "\xe2\x9c\x93\xe2\x86\x92\xe2\x98\x85 \xf0\x9f\x98\x80\\par\r\n"
      "}\r\n"));
    REQUIRE(write(RichTextEncoding::REFERENCES) == terminate("{\\rtf1" +
      header + "\\uc1\\u1055\\'cf\\u1088\\'f0\\u1080\\'e8\\u1074\\'e2"
      "\\u1077\\'e5\\u1090\\'f2\\f1\\lang4105\\par\r\n"
      "\\f2\\lang1032\\u915\\'c3\\u949\\'e5\\u953\\'e9\\u940\\'dc\\f1"
      "\\lang4105\\par\r\n"
      "\\f3\\uc2\\u20013\\'a4\\'a4\\u25991\\'a4\\'e5\\f1\\par\r\n"
      "\\f3\\u26085\\'a4\\'e9\\u26412\\'a5\\'bb\\u-30050\\'bb\\'79\\f1  \\f4"
      "\\u12402\\'82\\'d0\\u12425\\'82\\'e7\\u12364\\'82\\'aa\\u12394\\'82"
      "\\'c8\\f1\\par\r\n"
      "\\f5\\u-10916\\'c7\\'d1\\u-21139\\'b1\\'b9\\u-14924\\'be\\'ee\\f1"
      "\\par\r\n"
      "\\uc1\\u1513?\\u1500?\\u1493?\\u1501?\\par\r\n"
      "\\u1605?\\u1585?\\u1581?\\u1576?\\u1575?\\par\r\n"
      "\\f6\\lang1054\\u3652\\'e4\\u3607\\'b7\\u3618\\'c2\\f1\\lang4105"
      "\\par\r\n"
      "\\f7\\lang1081\\u2361?\\u2367?\\u2344?\\u2381?\\u2342?\\u2368?\\f1"
      "\\lang4105\\par\r\n"
      "\\u352?\\u337?\\u322?\\u259? \\u272?\\u7841?\\par\r\n"
      "\\u10003?\\u8594?\\u9733? \\u-10179?\\u-8704?\\par\r\n}\r\n"));
  }

  TEST_CASE("has_foreign_characters") {
    auto content = std::u16string(u"caf\u00e9 \u20ac ab\u4e2d");
    auto text = Text();
    text.m_content = Shared(content);
    REQUIRE(!has_foreign_characters(text, 0, 9, LOCALE));
    REQUIRE(has_foreign_characters(text, 0, content.size(), LOCALE));
    REQUIRE(has_foreign_characters(text, 9, 10, LOCALE));
    REQUIRE(!has_foreign_characters(text, 3, 6, LOCALE));
  }

  TEST_CASE("named_faces") {
    auto face = [] (std::string style) {
      return find_named_face(Font("Family", std::move(style), "", 12));
    };
    REQUIRE(face("Regular").m_weight == 400);
    REQUIRE(!face("Regular").m_is_italic);
    REQUIRE(face("Bold Italic").m_weight == 700);
    REQUIRE(face("Bold Italic").m_is_italic);
    REQUIRE(face("ExtraLight").m_weight == 200);
    REQUIRE(face("Semi Bold").m_weight == 600);
    REQUIRE(face("ExtraBold").m_weight == 800);
    REQUIRE(face("Heavy").m_weight == 900);
    REQUIRE(face("Thin Oblique").m_weight == 100);
    REQUIRE(face("Thin Oblique").m_is_italic);
  }
}

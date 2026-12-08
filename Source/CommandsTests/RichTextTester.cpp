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
    auto content = std::u16string(
      u"Spaced Upper sup sub link \u00e9{\\}\tend \u4e2d\U0001F600");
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
    REQUIRE(write_rich_text(text, 0, content.size(), LOCALE) == terminate(
      "{\\rtf1\\fbidis\\ansi\\ansicpg1252\\deff0\\nouicompat\\deflang1033"
      "{\\fonttbl{\\f0\\fnil Roboto;}}\r\n"
      "{\\colortbl ;\\red10\\green120\\blue40;}\r\n"
      "{\\*\\generator Riched20 10.0.26100}\\viewkind4\\uc1 \r\n"
      "\\pard\\sl-600\\slmult0\\qc\\cf1\\expndtw60\\fweight500\\f0\\fs30"
      "\\lang4105\\fstretch5 Spaced \\expndtw0\\caps Upper \\super\\caps0"
      "\\fs26 sup \\sub sub \\nosupersub\\fs30 link \\'e9\\{\\\\\\}\\tab end "
      "\\u20013?\\u-10179?\\u-8704?\\par\r\n}\r\n"));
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

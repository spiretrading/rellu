#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "Rellu/Commands/RichText.hpp"
#include "Rellu/Commands/TextCommands.hpp"

using namespace Rellu;

namespace {
  constexpr auto BOLD_WEIGHT = 700;
  constexpr auto REGULAR_WEIGHT = 400;
  constexpr auto BOLD_THRESHOLD = 600;
  constexpr auto HALF_POINTS = 1.5;
  constexpr auto SCRIPT_HALF_POINTS = 1.3;
  constexpr auto TWIPS = 15.0;
  constexpr auto SPACING_TWIPS = 0.015;
  constexpr auto GENERATOR =
    std::string_view("{\\*\\generator Riched20 10.0.26100}\\viewkind4");

  constexpr auto WINDOWS_1252 = std::array<char16_t, 32>({u'\u20ac', 0,
    u'\u201a', u'\u0192', u'\u201e', u'\u2026', u'\u2020', u'\u2021',
    u'\u02c6', u'\u2030', u'\u0160', u'\u2039', u'\u0152', 0, u'\u017d', 0,
    0, u'\u2018', u'\u2019', u'\u201c', u'\u201d', u'\u2022', u'\u2013',
    u'\u2014', u'\u02dc', u'\u2122', u'\u0161', u'\u203a', u'\u0153', 0,
    u'\u017e', u'\u0178'});

  struct Format {
    std::size_t m_color = 0;
    bool m_is_underlined = false;
    int m_spacing = 0;
    int m_weight = REGULAR_WEIGHT;
    bool m_is_italic = false;
    bool m_is_struck_through = false;
    TextScript m_script = TextScript::NORMAL;
    bool m_is_capitalized = false;
    std::optional<std::size_t> m_font;
    std::optional<int> m_size;
  };

  std::optional<unsigned char> to_windows_1252(char16_t character) {
    if(character >= 0xA0 && character <= 0xFF) {
      return static_cast<unsigned char>(character);
    }
    for(auto i = std::size_t(0); i != WINDOWS_1252.size(); ++i) {
      if(WINDOWS_1252[i] != 0 && WINDOWS_1252[i] == character) {
        return static_cast<unsigned char>(0x80 + i);
      }
    }
    return std::nullopt;
  }

  void append_hex(std::string& out, unsigned char value) {
    constexpr auto DIGITS = std::string_view("0123456789abcdef");
    out += "\\'";
    out += DIGITS[value >> 4];
    out += DIGITS[value & 0xF];
  }

  void append_text(std::string& out, std::u16string_view text,
      const RichTextLocale& locale) {
    for(auto character : text) {
      if(character == u'\\' || character == u'{' || character == u'}') {
        out += '\\';
        out += static_cast<char>(character);
      } else if(character == u'\t') {
        out += "\\tab ";
      } else if(character < 0x80) {
        out += static_cast<char>(character);
      } else if(auto code = locale.m_code_page == 1252 ?
          to_windows_1252(character) : std::nullopt) {
        append_hex(out, *code);
      } else {
        out += "\\u";
        out += std::to_string(static_cast<std::int16_t>(character));
        out += '?';
      }
    }
  }

  int to_channel(double value) {
    return static_cast<int>(std::round(std::clamp(value, 0.0, 1.0) * 255));
  }

  int get_size(const TextStyle& style) {
    auto factor = style.m_script == TextScript::NORMAL ? HALF_POINTS :
      SCRIPT_HALF_POINTS;
    return static_cast<int>(std::round(style.m_font.m_size * factor));
  }

  void append_word(std::string& out, std::string_view word, int value) {
    out += word;
    out += std::to_string(value);
  }

  void append_changes(std::string& out, const Format& previous,
      const Format& next) {
    if(next.m_color != previous.m_color) {
      append_word(out, "\\cf", static_cast<int>(next.m_color));
    }
    if(next.m_is_underlined != previous.m_is_underlined) {
      out += next.m_is_underlined ? "\\ul" : "\\ulnone";
    }
    if(next.m_spacing != previous.m_spacing) {
      append_word(out, "\\expndtw", next.m_spacing);
    }
    auto was_bold = previous.m_weight >= BOLD_THRESHOLD;
    auto is_bold = next.m_weight >= BOLD_THRESHOLD;
    if(next.m_weight != previous.m_weight && (was_bold == is_bold ||
        next.m_weight != (is_bold ? BOLD_WEIGHT : REGULAR_WEIGHT))) {
      append_word(out, "\\fweight", next.m_weight);
    }
    if(is_bold != was_bold) {
      out += is_bold ? "\\b" : "\\b0";
    }
    if(next.m_is_italic != previous.m_is_italic) {
      out += next.m_is_italic ? "\\i" : "\\i0";
    }
    if(next.m_is_struck_through != previous.m_is_struck_through) {
      out += next.m_is_struck_through ? "\\strike" : "\\strike0";
    }
    if(next.m_script != previous.m_script) {
      if(next.m_script == TextScript::SUPERSCRIPT) {
        out += "\\super";
      } else if(next.m_script == TextScript::SUBSCRIPT) {
        out += "\\sub";
      } else {
        out += "\\nosupersub";
      }
    }
    if(next.m_is_capitalized != previous.m_is_capitalized) {
      out += next.m_is_capitalized ? "\\caps" : "\\caps0";
    }
    if(next.m_font != previous.m_font) {
      append_word(out, "\\f", static_cast<int>(*next.m_font));
    }
    if(next.m_size != previous.m_size) {
      append_word(out, "\\fs", *next.m_size);
    }
  }
}

RichTextFace Rellu::find_named_face(const Font& font) {
  auto style = std::string();
  for(auto character : font.m_style) {
    if(character != ' ' && character != '-') {
      style += static_cast<char>(
        std::tolower(static_cast<unsigned char>(character)));
    }
  }
  auto contains = [&] (std::string_view part) {
    return style.find(part) != std::string::npos;
  };
  auto face = RichTextFace();
  face.m_is_italic = contains("italic") || contains("oblique");
  if(contains("thin") || contains("hairline")) {
    face.m_weight = 100;
  } else if(contains("extralight") || contains("ultralight")) {
    face.m_weight = 200;
  } else if(contains("light")) {
    face.m_weight = 300;
  } else if(contains("medium")) {
    face.m_weight = 500;
  } else if(contains("semibold") || contains("demibold")) {
    face.m_weight = 600;
  } else if(contains("extrabold") || contains("ultrabold")) {
    face.m_weight = 800;
  } else if(contains("black") || contains("heavy")) {
    face.m_weight = 900;
  } else if(contains("bold")) {
    face.m_weight = BOLD_WEIGHT;
  }
  return face;
}

std::string Rellu::write_rich_text(const Text& text, std::size_t start,
    std::size_t end, const RichTextLocale& locale,
    const RichTextFaceFinder& finder) {
  auto& content = *text.m_content;
  end = std::min(end, content.size());
  start = std::min(start, end);
  auto runs = get_runs(text);
  auto fonts = std::vector<std::string>();
  auto colors = std::vector<std::array<int, 3>>();
  auto formats = std::vector<std::pair<Format, std::u16string_view>>();
  auto offset = std::size_t(0);
  for(auto& run : runs) {
    auto first = std::max(offset, start);
    auto last = std::min(offset + run.m_length, end);
    offset += run.m_length;
    if(first >= last) {
      continue;
    }
    auto& style = run.m_style;
    auto format = Format();
    auto color = std::array<int, 3>({to_channel(style.m_color.m_red),
      to_channel(style.m_color.m_green), to_channel(style.m_color.m_blue)});
    auto entry = std::find(colors.begin(), colors.end(), color);
    if(entry == colors.end()) {
      colors.push_back(color);
      entry = colors.end() - 1;
    }
    format.m_color = static_cast<std::size_t>(entry - colors.begin()) + 1;
    auto font = std::find(
      fonts.begin(), fonts.end(), style.m_font.m_family);
    if(font == fonts.end()) {
      fonts.push_back(style.m_font.m_family);
      font = fonts.end() - 1;
    }
    format.m_font = static_cast<std::size_t>(font - fonts.begin());
    format.m_size = get_size(style);
    auto face = finder(style.m_font);
    format.m_weight = face.m_weight;
    format.m_is_italic = face.m_is_italic;
    format.m_is_underlined = style.m_is_underlined;
    format.m_is_struck_through = style.m_is_struck_through;
    format.m_script = style.m_script;
    format.m_is_capitalized = style.m_transform == TextTransform::UPPERCASE;
    format.m_spacing = static_cast<int>(std::round(
      style.m_letter_spacing * style.m_font.m_size * SPACING_TWIPS));
    formats.emplace_back(format,
      std::u16string_view(content).substr(first, last - first));
  }
  auto is_whole = start == 0 && end == content.size() && end != 0;
  auto has_paragraph = is_whole ||
    std::u16string_view(content).substr(start, end - start).find(u'\n') !=
      std::u16string_view::npos;
  auto out = std::string("{\\rtf1\\fbidis\\ansi\\ansicpg");
  out += std::to_string(locale.m_code_page);
  out += "\\deff0\\nouicompat\\deflang";
  out += std::to_string(locale.m_default_language);
  out += "{\\fonttbl";
  for(auto i = std::size_t(0); i != fonts.size(); ++i) {
    out += "{\\f" + std::to_string(i) + "\\fnil " + fonts[i] + ";}";
  }
  out += "}\r\n{\\colortbl ;";
  for(auto& color : colors) {
    out += "\\red" + std::to_string(color[0]) + "\\green" +
      std::to_string(color[1]) + "\\blue" + std::to_string(color[2]) + ';';
  }
  out += "}\r\n";
  if(has_paragraph) {
    out += GENERATOR;
  }
  out += "\\uc1 \r\n\\pard";
  auto& paragraph = text.m_paragraph_style;
  if(paragraph.m_paragraph_spacing != 0) {
    append_word(out, "\\sa", static_cast<int>(
      std::round(paragraph.m_paragraph_spacing * TWIPS)));
  }
  if(paragraph.m_line_height) {
    append_word(out, "\\sl",
      -static_cast<int>(std::round(*paragraph.m_line_height * TWIPS)));
    out += "\\slmult0";
  }
  if(paragraph.m_alignment == TextAlignment::CENTER) {
    out += "\\qc";
  } else if(paragraph.m_alignment == TextAlignment::RIGHT) {
    out += "\\qr";
  }
  auto previous = Format();
  auto is_first = true;
  for(auto& [format, part] : formats) {
    auto changes = std::string();
    append_changes(changes, previous, format);
    if(is_first) {
      append_word(changes, "\\lang", locale.m_language);
      changes += "\\fstretch5";
      is_first = false;
    }
    if(!changes.empty()) {
      out += changes;
      out += ' ';
    }
    previous = format;
    auto line = std::size_t(0);
    while(true) {
      auto next = part.find(u'\n', line);
      append_text(out, part.substr(line, next - line), locale);
      if(next == std::u16string_view::npos) {
        break;
      }
      out += "\\par\r\n";
      line = next + 1;
    }
  }
  if(is_whole) {
    out += "\\par\r\n";
  }
  out += "}\r\n";
  out += '\0';
  return out;
}

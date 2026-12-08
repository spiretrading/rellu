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
  constexpr auto WINDOWS_1252_PAGE = 1252;
  constexpr auto LATIN_1_PAGE = 28591;
  constexpr auto NO_CHARSET = -1;
  constexpr auto GENERATOR =
    std::string_view("{\\*\\generator Riched20 10.0.26100}\\viewkind4");

  constexpr auto WINDOWS_1252 = std::array<char16_t, 32>({u'\u20ac', 0,
    u'\u201a', u'\u0192', u'\u201e', u'\u2026', u'\u2020', u'\u2021',
    u'\u02c6', u'\u2030', u'\u0160', u'\u2039', u'\u0152', 0, u'\u017d', 0,
    0, u'\u2018', u'\u2019', u'\u201c', u'\u201d', u'\u2022', u'\u2013',
    u'\u2014', u'\u02dc', u'\u2122', u'\u0161', u'\u203a', u'\u0153', 0,
    u'\u017e', u'\u0178'});

  struct Binding {
    char32_t m_first;
    char32_t m_last;
    std::string_view m_family;
    int m_charset;
    int m_code_page;
    int m_language;
  };

  constexpr auto BINDINGS = std::array<Binding, 11>({
    Binding(0x0370, 0x03FF, "", 161, 1253, 1032),
    Binding(0x0400, 0x04FF, "", 204, 1251, 1049),
    Binding(0x0900, 0x097F, "Nirmala UI", 1, 0, 1081),
    Binding(0x0E00, 0x0E7F, "Leelawadee UI", 222, 874, 1054),
    Binding(0x1100, 0x11FF, "Malgun Gothic", 129, 949, 0),
    Binding(0x3040, 0x30FF, "Yu Gothic UI", 128, 932, 0),
    Binding(0x3130, 0x318F, "Malgun Gothic", 129, 949, 0),
    Binding(0x3400, 0x4DBF, "Yu Gothic UI", 136, 950, 0),
    Binding(0x4E00, 0x9FFF, "Yu Gothic UI", 136, 950, 0),
    Binding(0xAC00, 0xD7AF, "Malgun Gothic", 129, 949, 0),
    Binding(0xF900, 0xFAFF, "Yu Gothic UI", 136, 950, 0)});

  struct FontEntry {
    std::string m_family;
    int m_charset;

    bool operator ==(const FontEntry&) const = default;
  };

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
    int m_language = 0;

    bool operator ==(const Format&) const = default;
  };

  struct Piece {
    Format m_format;
    std::string m_family;
    std::u16string_view m_text;
  };

  class Writer {
    public:
      const std::string& get_output() const {
        return m_out;
      }

      void write_control(std::string_view words) {
        if(words.empty()) {
          return;
        }
        m_out += words;
        m_is_pending = true;
      }

      void write_symbol(std::string_view symbol) {
        m_out += symbol;
        m_is_pending = false;
      }

      void write_literal(std::string_view text) {
        if(m_is_pending) {
          m_out += ' ';
          m_is_pending = false;
        }
        m_out += text;
      }

      void write_paragraph() {
        m_out += "\\par\r\n";
        m_is_pending = false;
      }

    private:
      std::string m_out;
      bool m_is_pending = false;
  };

  std::optional<unsigned char> to_windows_1252(char32_t character) {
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

  const Binding* find_binding(char32_t character) {
    for(auto& binding : BINDINGS) {
      if(character >= binding.m_first && character <= binding.m_last) {
        return &binding;
      }
    }
    return nullptr;
  }

  bool is_neutral(char32_t character) {
    return character < 0x80 &&
      std::ispunct(static_cast<unsigned char>(character));
  }

  bool is_right_to_left(char32_t character) {
    return (character >= 0x0590 && character <= 0x08FF) ||
      (character >= 0xFB1D && character <= 0xFDFF) ||
      (character >= 0xFE70 && character <= 0xFEFF);
  }

  char32_t decode(std::u16string_view text, std::size_t& index) {
    auto unit = static_cast<char32_t>(text[index]);
    ++index;
    if(unit >= 0xD800 && unit <= 0xDBFF && index != text.size()) {
      auto next = static_cast<char32_t>(text[index]);
      if(next >= 0xDC00 && next <= 0xDFFF) {
        ++index;
        return 0x10000 + ((unit - 0xD800) << 10) + (next - 0xDC00);
      }
    }
    return unit;
  }

  std::string to_utf8(char32_t character) {
    auto out = std::string();
    if(character < 0x80) {
      out += static_cast<char>(character);
    } else if(character < 0x800) {
      out += static_cast<char>(0xC0 | (character >> 6));
      out += static_cast<char>(0x80 | (character & 0x3F));
    } else if(character < 0x10000) {
      out += static_cast<char>(0xE0 | (character >> 12));
      out += static_cast<char>(0x80 | ((character >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (character & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (character >> 18));
      out += static_cast<char>(0x80 | ((character >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((character >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (character & 0x3F));
    }
    return out;
  }

  std::vector<int> to_units(char32_t character) {
    if(character < 0x10000) {
      return {static_cast<std::int16_t>(character)};
    }
    auto value = character - 0x10000;
    return {static_cast<std::int16_t>(0xD800 + (value >> 10)),
      static_cast<std::int16_t>(0xDC00 + (value & 0x3FF))};
  }

  void append_hex(std::string& out, unsigned char value) {
    constexpr auto DIGITS = std::string_view("0123456789abcdef");
    out += "\\'";
    out += DIGITS[value >> 4];
    out += DIGITS[value & 0xF];
  }

  std::string to_hex(std::string_view bytes) {
    auto out = std::string();
    for(auto byte : bytes) {
      append_hex(out, static_cast<unsigned char>(byte));
    }
    return out;
  }

  std::string to_unicode_escapes(char32_t character) {
    auto out = std::string();
    for(auto unit : to_units(character)) {
      out += "\\u" + std::to_string(unit) + '?';
    }
    return out;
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
    if(next.m_language != previous.m_language) {
      append_word(out, "\\lang", next.m_language);
    }
  }

  std::string encode_ansi(char32_t character, const RichTextLocale& locale,
      const RichTextEncoder& encoder) {
    if(locale.m_code_page == WINDOWS_1252_PAGE) {
      return encode_known_code_page(character, WINDOWS_1252_PAGE);
    }
    return encoder(character, locale.m_code_page);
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

std::string Rellu::encode_known_code_page(char32_t character, int code_page) {
  if(character < 0x80) {
    return std::string(1, static_cast<char>(character));
  } else if(code_page == WINDOWS_1252_PAGE) {
    if(auto code = to_windows_1252(character)) {
      return std::string(1, static_cast<char>(*code));
    }
  } else if(code_page == LATIN_1_PAGE && character <= 0xFF) {
    return std::string(1, static_cast<char>(character));
  }
  return std::string();
}

bool Rellu::has_foreign_characters(const Text& text, std::size_t start,
    std::size_t end, const RichTextLocale& locale,
    const RichTextEncoder& encoder) {
  auto content = std::u16string_view(*text.m_content);
  end = std::min(end, content.size());
  start = std::min(start, end);
  auto part = content.substr(start, end - start);
  for(auto i = std::size_t(0); i != part.size();) {
    auto character = decode(part, i);
    if(character >= 0x80 && encode_ansi(character, locale, encoder).empty()) {
      return true;
    }
  }
  return false;
}

std::string Rellu::write_rich_text(const Text& text, std::size_t start,
    std::size_t end, const RichTextLocale& locale,
    const RichTextFaceFinder& finder, const RichTextEncoder& encoder,
    RichTextEncoding encoding) {
  auto& content = *text.m_content;
  end = std::min(end, content.size());
  start = std::min(start, end);
  auto runs = get_runs(text);
  auto colors = std::vector<std::array<int, 3>>();
  auto pieces = std::vector<Piece>();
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
    format.m_language = locale.m_language;
    pieces.push_back(Piece(format, style.m_font.m_family,
      std::u16string_view(content).substr(first, last - first)));
  }
  auto fonts = std::vector<FontEntry>();
  auto get_font = [&] (std::string_view family, int charset) {
    auto font = FontEntry(std::string(family), charset);
    auto entry = std::find(fonts.begin(), fonts.end(), font);
    if(entry == fonts.end()) {
      fonts.push_back(std::move(font));
      entry = fonts.end() - 1;
    }
    return static_cast<std::size_t>(entry - fonts.begin());
  };
  auto writer = Writer();
  auto previous = Format();
  auto is_first = true;
  auto unicode_skip = 0;
  auto apply = [&] (const Format& format) {
    auto changes = std::string();
    append_changes(changes, previous, format);
    if(is_first) {
      changes += "\\fstretch5";
      is_first = false;
    }
    writer.write_control(changes);
    previous = format;
  };
  auto write_reference = [&] (char32_t character, const Binding* binding) {
    auto code_page = binding ? binding->m_code_page : LATIN_1_PAGE;
    auto bytes = std::string();
    if(code_page == LATIN_1_PAGE) {
      bytes = encode_known_code_page(character, LATIN_1_PAGE);
    } else if(code_page != 0) {
      bytes = encoder(character, code_page);
    }
    auto count = bytes.empty() ? 1 : static_cast<int>(bytes.size());
    auto symbol = std::string();
    if(count != unicode_skip) {
      symbol += "\\uc" + std::to_string(count);
      unicode_skip = count;
    }
    auto units = to_units(character);
    for(auto i = std::size_t(0); i != units.size(); ++i) {
      symbol += "\\u" + std::to_string(units[i]);
      if(bytes.empty() || i + 1 != units.size()) {
        symbol += '?';
      } else {
        symbol += to_hex(bytes);
      }
    }
    writer.write_symbol(symbol);
  };
  auto write_character = [&] (char32_t character, const Binding* binding) {
    if(character == u'\\' || character == u'{' || character == u'}') {
      writer.write_symbol(std::string({'\\', static_cast<char>(character)}));
    } else if(character == u'\t') {
      writer.write_control("\\tab");
    } else if(character < 0x80) {
      writer.write_literal(std::string(1, static_cast<char>(character)));
    } else if(encoding == RichTextEncoding::UTF8) {
      writer.write_literal(to_utf8(character));
    } else if(encoding == RichTextEncoding::REFERENCES) {
      write_reference(character, binding);
    } else {
      auto bytes = std::string();
      if(!binding) {
        bytes = encode_ansi(character, locale, encoder);
      } else if(binding->m_code_page != 0) {
        bytes = encoder(character, binding->m_code_page);
      }
      if(bytes.empty()) {
        writer.write_symbol(to_unicode_escapes(character));
      } else {
        writer.write_symbol(to_hex(bytes));
      }
    }
  };
  auto base = Format();
  auto family = std::string_view();
  auto get_base = [&] {
    if(!base.m_font) {
      base.m_font = get_font(family, NO_CHARSET);
    }
    return base;
  };
  auto end_paragraph = [&] {
    if(previous != get_base()) {
      apply(base);
    }
    writer.write_paragraph();
  };
  for(auto& piece : pieces) {
    base = piece.m_format;
    family = piece.m_family;
    auto last = static_cast<const Binding*>(nullptr);
    for(auto i = std::size_t(0); i != piece.m_text.size();) {
      auto character = decode(piece.m_text, i);
      if(character == u'\n') {
        end_paragraph();
        last = nullptr;
        continue;
      }
      auto binding = static_cast<const Binding*>(nullptr);
      if(character >= 0x80 &&
          encode_ansi(character, locale, encoder).empty()) {
        binding = find_binding(character);
      } else if(is_neutral(character)) {
        binding = last;
      }
      last = binding;
      auto format = Format();
      if(binding) {
        format = base;
        format.m_font = get_font(binding->m_family.empty() ? family :
          binding->m_family, binding->m_charset);
        if(binding->m_language != 0) {
          format.m_language = binding->m_language;
        }
      } else {
        format = get_base();
      }
      if(is_first || previous != format) {
        apply(format);
      }
      write_character(character, binding);
    }
  }
  auto is_whole = start == 0 && end == content.size() && end != 0;
  if(is_whole) {
    end_paragraph();
  }
  auto has_paragraph = is_whole ||
    std::u16string_view(content).substr(start, end - start).find(u'\n') !=
      std::u16string_view::npos;
  auto is_right_to_left_text = false;
  for(auto i = std::size_t(0); i != content.size();) {
    if(is_right_to_left(decode(content, i))) {
      is_right_to_left_text = true;
      break;
    }
  }
  auto out = std::string(encoding == RichTextEncoding::UTF8 ? "{\\urtf1" :
    "{\\rtf1");
  out += "\\fbidis\\ansi\\ansicpg";
  out += std::to_string(locale.m_code_page);
  out += "\\deff0\\nouicompat\\deflang";
  out += std::to_string(locale.m_default_language);
  out += "{\\fonttbl";
  for(auto i = std::size_t(0); i != fonts.size(); ++i) {
    out += "{\\f" + std::to_string(i) + "\\fnil";
    if(fonts[i].m_charset != NO_CHARSET) {
      out += "\\fcharset" + std::to_string(fonts[i].m_charset);
    }
    out += ' ' + fonts[i].m_family + ";}";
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
  if(is_right_to_left_text) {
    out += "\\ltrpar";
  }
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
  out += writer.get_output();
  out += "}\r\n";
  out += '\0';
  return out;
}

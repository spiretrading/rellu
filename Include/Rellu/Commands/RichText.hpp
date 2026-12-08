#ifndef RELLU_COMMANDS_RICH_TEXT_HPP
#define RELLU_COMMANDS_RICH_TEXT_HPP
#include <cstddef>
#include <functional>
#include <string>
#include "Rellu/Model/Text.hpp"

namespace Rellu {

  /** The locale Windows records in the rich text Adobe XD copies. */
  struct RichTextLocale {

    /** The ANSI code page. */
    int m_code_page = 1252;

    /** The system's default language identifier. */
    int m_default_language = 1033;

    /** The user's locale identifier. */
    int m_language = 1033;
  };

  /** The weight and slant rich text gives a font. */
  struct RichTextFace {

    /** The weight, 400 being regular. */
    int m_weight = 400;

    /** Whether the font is italic. */
    bool m_is_italic = false;
  };

  /** The type of function finding the weight and slant of a font. */
  using RichTextFaceFinder = std::function<RichTextFace (const Font& font)>;

  /**
   * Returns the weight and slant a font's style names, such as 700 for Bold
   * and 300 for Light Italic.
   * @param font The font.
   */
  RichTextFace find_named_face(const Font& font);

  /**
   * Writes part of a text in the Rich Text Format Adobe XD puts on the
   * clipboard when text being edited is copied.
   * @param text The text.
   * @param start The index of the first character written.
   * @param end The index past the last character written.
   * @param locale The locale recorded.
   * @param finder The function finding the weight and slant of fonts.
   * @return The rich text, terminated by a null character.
   */
  std::string write_rich_text(const Text& text, std::size_t start,
    std::size_t end, const RichTextLocale& locale = {},
    const RichTextFaceFinder& finder = find_named_face);
}

#endif

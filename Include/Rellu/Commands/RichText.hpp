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
   * The type of function encoding a character in a Windows code page,
   * returning no bytes if the code page lacks the character.
   */
  using RichTextEncoder =
    std::function<std::string (char32_t character, int code_page)>;

  /** Lists the encodings of the rich text Adobe XD puts on the clipboard. */
  enum class RichTextEncoding : unsigned char {

    /** The Rich Text Format in the system's code pages. */
    ANSI,

    /** The RTF in UTF8 format, writing characters in UTF-8. */
    UTF8,

    /**
     * The RTF with NCRs for nonASCII format, writing characters as numeric
     * references.
     */
    REFERENCES
  };

  /**
   * Returns the weight and slant a font's style names, such as 700 for Bold
   * and 300 for Light Italic.
   * @param font The font.
   */
  RichTextFace find_named_face(const Font& font);

  /**
   * Encodes a character in Windows-1252 or ISO-8859-1, the code pages known
   * on every platform, returning no bytes for other code pages.
   * @param character The character.
   * @param code_page The code page.
   */
  std::string encode_known_code_page(char32_t character, int code_page);

  /**
   * Returns <code>true</code> iff part of a text holds a character outside
   * the locale's code page, which makes Adobe XD's text editor also offer
   * the UTF8 and REFERENCES encodings.
   * @param text The text.
   * @param start The index of the first character tested.
   * @param end The index past the last character tested.
   * @param locale The locale.
   * @param encoder The function encoding characters in code pages.
   */
  bool has_foreign_characters(const Text& text, std::size_t start,
    std::size_t end, const RichTextLocale& locale = {},
    const RichTextEncoder& encoder = encode_known_code_page);

  /**
   * Writes part of a text in the Rich Text Format Adobe XD puts on the
   * clipboard when text being edited is copied.
   * @param text The text.
   * @param start The index of the first character written.
   * @param end The index past the last character written.
   * @param locale The locale recorded.
   * @param finder The function finding the weight and slant of fonts.
   * @param encoder The function encoding characters in code pages.
   * @param encoding The encoding written.
   * @return The rich text, terminated by a null character.
   */
  std::string write_rich_text(const Text& text, std::size_t start,
    std::size_t end, const RichTextLocale& locale = {},
    const RichTextFaceFinder& finder = find_named_face,
    const RichTextEncoder& encoder = encode_known_code_page,
    RichTextEncoding encoding = RichTextEncoding::ANSI);
}

#endif

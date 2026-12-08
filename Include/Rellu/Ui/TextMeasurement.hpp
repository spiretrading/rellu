#ifndef RELLU_UI_TEXT_MEASUREMENT_HPP
#define RELLU_UI_TEXT_MEASUREMENT_HPP
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/PathCommands.hpp"
#include "Rellu/Commands/RichText.hpp"
#include "Rellu/Io/XdGenerator.hpp"
#include "Rellu/Text/FontLibrary.hpp"

namespace Rellu {

  /**
   * Makes a TextMeasurer measuring text as it is laid out for display.
   * @param library The fonts to resolve the text's fonts with, which must
   *        outlive the measurer.
   */
  TextMeasurer make_text_measurer(const FontLibrary& library);

  /**
   * Makes a TextMeasurer measuring the region text paints, as Adobe XD
   * measures draw bounds.
   * @param library The fonts to resolve the text's fonts with, which must
   *        outlive the measurer.
   */
  TextMeasurer make_painted_text_measurer(const FontLibrary& library);

  /**
   * Makes a TextOutliner outlining the glyphs and decorations of text as
   * they are drawn, mirrored within the text's bounds when it is flipped.
   * @param library The fonts to resolve the text's fonts with, which must
   *        outlive the outliner.
   */
  TextOutliner make_text_outliner(const FontLibrary& library);

  /**
   * Makes the layout an Adobe XD package stores for text without a stored
   * layout, from the text as it is laid out for display.
   * @param library The fonts to resolve the text's fonts with, which must
   *        outlive the layout.
   */
  XdTextLayout make_xd_text_layout(const FontLibrary& library);

  /**
   * Makes the function finding the weight and slant rich text copied from
   * text gives a font: those of the face of its family and style, or
   * regular and upright when the family lacks that style.
   * @param library The fonts to find faces in, which must outlive the
   *        function.
   */
  RichTextFaceFinder make_rich_text_face_finder(const FontLibrary& library);

  /**
   * Returns the locale Windows records in rich text: the ANSI code page,
   * the system's default language and the user's locale, or the defaults of
   * RichTextLocale off the Windows platform.
   */
  RichTextLocale get_rich_text_locale();

  /**
   * Returns the function encoding characters in Windows code pages as
   * Windows does, or encode_known_code_page off the Windows platform.
   */
  RichTextEncoder get_rich_text_encoder();
}

#endif

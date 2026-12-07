#ifndef RELLU_UI_FONT_CHOICES_HPP
#define RELLU_UI_FONT_CHOICES_HPP
#include <QComboBox>
#include <QString>
#include <QStringList>

namespace Rellu {

  /**
   * Fills a combo box with the font families or styles Adobe XD's font
   * fields offer, an empty name showing as the hyphen XD separates groups of
   * families with, each other item holding its name as its data.
   * @param box The combo box, whose items are replaced.
   * @param names The names, an empty one separating groups.
   */
  void set_font_choices(QComboBox& box, const QStringList& names);

  /**
   * Finds the item of a combo box filled by set_font_choices whose name
   * matches a text, ignoring case.
   * @param box The combo box.
   * @param text The text.
   * @return The index of the item, or -1 if no name matches.
   */
  int find_font_choice(const QComboBox& box, const QString& text);

  /**
   * Makes an editable combo box filled by set_font_choices complete the
   * text typed at its end with the first name starting with it, ignoring
   * case, as Adobe XD's font fields do: the field shows the name with the
   * part not typed selected.
   * @param box The combo box.
   */
  void complete_font_choices(QComboBox& box);

  /**
   * Makes a combo box filled by set_font_choices list its items as Adobe
   * XD's font fields do: in the user interface font, twelve rows at a time,
   * the current item marked and opened over the field.
   * @param box The combo box.
   */
  void present_font_choices(QComboBox& box);
}

#endif

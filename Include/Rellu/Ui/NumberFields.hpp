#ifndef RELLU_UI_NUMBER_FIELDS_HPP
#define RELLU_UI_NUMBER_FIELDS_HPP
#include <optional>
#include <QString>

namespace Rellu {

  /**
   * Evaluates the text typed into a numeric field as Adobe XD does: a
   * number or an arithmetic expression of numbers, parentheses, unary plus
   * and minus, and the operators +, -, * and /, with a comma read as a
   * decimal point and the field's unit ignored.
   * @param text The text typed.
   * @param suffix The unit the field shows after its value, such as %.
   * @return The value, or <code>std::nullopt</code> if the text is not a
   *         finite number.
   */
  std::optional<double> evaluate_number(
    const QString& text, const QString& suffix = QString());

  /**
   * Formats a value as a numeric field shows it, rounded to a number of
   * decimals without trailing zeros.
   * @param value The value.
   * @param decimals The most decimals shown, 0 or 2.
   */
  QString format_field_number(double value, int decimals = 2);
}

#endif

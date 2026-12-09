#include <cmath>
#include <cstdlib>
#include <string>
#include "Rellu/Ui/NumberFields.hpp"

using namespace Rellu;

namespace {
  constexpr auto ARABIC_ZERO = 0x0660;
  constexpr auto PERSIAN_ZERO = 0x06F0;

  class Parser {
    public:
      explicit Parser(const QString& text)
        : m_text(&text),
          m_position(0) {}

      std::optional<double> parse() {
        auto value = parse_sum();
        skip_spaces();
        if(!value || m_position != m_text->size()) {
          return std::nullopt;
        }
        return value;
      }

    private:
      const QString* m_text;
      qsizetype m_position;

      QChar peek() const {
        if(m_position < m_text->size()) {
          return (*m_text)[m_position];
        }
        return QChar();
      }

      void skip_spaces() {
        while(peek() == ' ' || peek() == '\t' || peek() == '\n' ||
            peek() == '\r') {
          ++m_position;
        }
      }

      std::optional<double> parse_sum() {
        auto value = parse_product();
        while(value) {
          skip_spaces();
          auto operation = peek();
          if(operation != '+' && operation != '-') {
            break;
          }
          ++m_position;
          auto right = parse_product();
          if(!right) {
            return std::nullopt;
          } else if(operation == '+') {
            *value += *right;
          } else {
            *value -= *right;
          }
        }
        return value;
      }

      std::optional<double> parse_product() {
        auto value = parse_unary();
        while(value) {
          skip_spaces();
          auto operation = peek();
          if(operation != '*' && operation != '/') {
            break;
          }
          ++m_position;
          auto right = parse_unary();
          if(!right) {
            return std::nullopt;
          } else if(operation == '*') {
            *value *= *right;
          } else {
            *value /= *right;
          }
        }
        return value;
      }

      std::optional<double> parse_unary() {
        skip_spaces();
        auto operation = peek();
        if(operation == '+' || operation == '-') {
          ++m_position;
          auto value = parse_unary();
          if(value && operation == '-') {
            *value = -*value;
          }
          return value;
        }
        return parse_term();
      }

      std::optional<double> parse_term() {
        skip_spaces();
        if(peek() == '(') {
          ++m_position;
          auto value = parse_sum();
          skip_spaces();
          if(!value || peek() != ')') {
            return std::nullopt;
          }
          ++m_position;
          return value;
        }
        return parse_literal();
      }

      std::optional<double> parse_literal() {
        auto literal = std::string();
        auto read_digits = [&] {
          auto count = 0;
          while(peek().isDigit() && peek().unicode() < 128) {
            literal += static_cast<char>(peek().unicode());
            ++m_position;
            ++count;
          }
          return count;
        };
        auto count = read_digits();
        if(peek() == '.') {
          literal += '.';
          ++m_position;
          count += read_digits();
        }
        if(count == 0) {
          return std::nullopt;
        }
        if(peek() == 'e' || peek() == 'E') {
          literal += 'e';
          ++m_position;
          if(peek() == '+' || peek() == '-') {
            literal += static_cast<char>(peek().unicode());
            ++m_position;
          }
          if(read_digits() == 0) {
            return std::nullopt;
          }
        }
        if(peek().isLetter() || peek() == '_' || peek() == '$') {
          return std::nullopt;
        }
        return std::strtod(literal.c_str(), nullptr);
      }
  };

  std::optional<double> compute(const QString& text) {
    auto value = Parser(text).parse();
    if(!value || !std::isfinite(*value)) {
      return std::nullopt;
    }
    return value;
  }

  QString translate_digits(QString text) {
    for(auto& character : text) {
      auto code = character.unicode();
      if(code >= ARABIC_ZERO && code < ARABIC_ZERO + 10) {
        character = QChar('0' + (code - ARABIC_ZERO));
      } else if(code >= PERSIAN_ZERO && code < PERSIAN_ZERO + 10) {
        character = QChar('0' + (code - PERSIAN_ZERO));
      }
    }
    return text;
  }
}

std::optional<double> Rellu::evaluate_number(
    const QString& text, const QString& suffix) {
  auto expression = text.trimmed();
  expression.replace(',', '.');
  if(!suffix.isEmpty()) {
    expression.remove(suffix);
  }
  if(expression.isEmpty()) {
    return std::nullopt;
  }
  if(auto value = compute(expression)) {
    return value;
  }
  return compute(translate_digits(expression));
}

QString Rellu::format_field_number(double value, int decimals) {
  if(!std::isfinite(value)) {
    return QString();
  }
  auto text = QString::number(value, 'f', 2);
  if(decimals <= 0) {
    auto is_negative = text.startsWith('-');
    auto digits = text.mid(is_negative ? 1 : 0);
    digits.remove('.');
    auto hundredths = digits.toLongLong();
    auto whole = (hundredths + 50) / 100;
    if(whole == 0) {
      return "0";
    }
    return (is_negative ? "-" : "") + QString::number(whole);
  }
  while(text.endsWith('0')) {
    text.chop(1);
  }
  if(text.endsWith('.')) {
    text.chop(1);
  }
  if(text == "-0") {
    return "0";
  }
  return text;
}

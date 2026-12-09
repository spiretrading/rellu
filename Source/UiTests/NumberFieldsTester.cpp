#include <doctest/doctest.h>
#include <QChar>
#include "Rellu/Ui/NumberFields.hpp"

using namespace Rellu;

TEST_SUITE("NumberFields") {
  TEST_CASE("evaluate_number") {
    REQUIRE(evaluate_number("42") == 42);
    REQUIRE(evaluate_number("  -7.5 ") == -7.5);
    REQUIRE(evaluate_number(".5") == 0.5);
    REQUIRE(evaluate_number("5.") == 5);
    REQUIRE(evaluate_number("1e3") == 1000);
    REQUIRE(evaluate_number("1,5") == 1.5);
    REQUIRE(evaluate_number("100+20*2") == 140);
    REQUIRE(evaluate_number("(10 + 5) / 3") == 5);
    REQUIRE(evaluate_number("2--3") == 5);
    REQUIRE(evaluate_number("-(2+3)*2") == -10);
    REQUIRE(evaluate_number("+4") == 4);
    REQUIRE(evaluate_number("10-2-3") == 5);
    REQUIRE(evaluate_number("8/2/2") == 2);
    REQUIRE(!evaluate_number(""));
    REQUIRE(!evaluate_number("   "));
    REQUIRE(!evaluate_number("abc"));
    REQUIRE(!evaluate_number("5px"));
    REQUIRE(!evaluate_number("5+"));
    REQUIRE(!evaluate_number("1 2"));
    REQUIRE(!evaluate_number("2(3)"));
    REQUIRE(!evaluate_number("(2"));
    REQUIRE(!evaluate_number("."));
    REQUIRE(!evaluate_number("10/0"));
    REQUIRE(!evaluate_number("5%2"));
    REQUIRE(!evaluate_number("2^3"));
  }

  TEST_CASE("evaluate_number_suffix") {
    REQUIRE(evaluate_number("50%", "%") == 50);
    REQUIRE(evaluate_number("%25", "%") == 25);
    REQUIRE(evaluate_number("50%+10%", "%") == 60);
    REQUIRE(!evaluate_number("%", "%"));
    REQUIRE(!evaluate_number("50%"));
    auto degree = QString(QChar(0x00B0));
    REQUIRE(evaluate_number("45" + degree, degree) == 45);
  }

  TEST_CASE("evaluate_number_digits") {
    auto arabic = QString(QChar(0x0661)) + QChar(0x0662);
    REQUIRE(evaluate_number(arabic) == 12);
    auto persian = QString(QChar(0x06F3)) + "+1";
    REQUIRE(evaluate_number(persian) == 4);
  }

  TEST_CASE("format_field_number") {
    REQUIRE(format_field_number(10) == "10");
    REQUIRE(format_field_number(28.6479) == "28.65");
    REQUIRE(format_field_number(1.5) == "1.5");
    REQUIRE(format_field_number(-0.001) == "0");
    REQUIRE(format_field_number(-2.25) == "-2.25");
    REQUIRE(format_field_number(55.5, 0) == "56");
    REQUIRE(format_field_number(55.49, 0) == "55");
    REQUIRE(format_field_number(-0.4, 0) == "0");
    REQUIRE(format_field_number(-2.5, 0) == "-3");
    REQUIRE(format_field_number(100, 0) == "100");
  }
}

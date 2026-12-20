#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>
#include <doctest/doctest.h>
#include <QByteArray>
#include "Rellu/Rendering/DisplayProfile.hpp"

using namespace Rellu;

namespace {
  using Primary = std::array<double, 3>;

  const auto P3_RED = Primary({0.515102, 0.241196, -0.001053});
  const auto P3_GREEN = Primary({0.291965, 0.692236, 0.041884});
  const auto P3_BLUE = Primary({0.157153, 0.066568, 0.784070});
  const auto ADOBE_RED = Primary({0.6097412, 0.3111267, 0.0194702});
  const auto ADOBE_GREEN = Primary({0.2052765, 0.6256714, 0.0608673});
  const auto ADOBE_BLUE = Primary({0.1492310, 0.0632019, 0.7445679});
  const auto SRGB_RED = Primary({0.4360657, 0.2224884, 0.0139160});
  const auto SRGB_GREEN = Primary({0.3851471, 0.7168732, 0.0970764});
  const auto SRGB_BLUE = Primary({0.1430664, 0.0606079, 0.7140961});

  void append_u32(QByteArray& data, std::uint32_t value) {
    data.append(static_cast<char>(value >> 24));
    data.append(static_cast<char>(value >> 16));
    data.append(static_cast<char>(value >> 8));
    data.append(static_cast<char>(value));
  }

  void append_u16(QByteArray& data, std::uint16_t value) {
    data.append(static_cast<char>(value >> 8));
    data.append(static_cast<char>(value));
  }

  void append_fixed(QByteArray& data, double value) {
    append_u32(data, static_cast<std::uint32_t>(
      static_cast<std::int32_t>(std::lround(value * 65536))));
  }

  QByteArray make_xyz(const Primary& primary) {
    auto data = QByteArray("XYZ ");
    append_u32(data, 0);
    for(auto coordinate : primary) {
      append_fixed(data, coordinate);
    }
    return data;
  }

  QByteArray make_parametric(int function, const std::vector<double>& values) {
    auto data = QByteArray("para");
    append_u32(data, 0);
    append_u16(data, static_cast<std::uint16_t>(function));
    append_u16(data, 0);
    for(auto value : values) {
      append_fixed(data, value);
    }
    return data;
  }

  QByteArray make_curve(const std::vector<std::uint16_t>& values) {
    auto data = QByteArray("curv");
    append_u32(data, 0);
    append_u32(data, static_cast<std::uint32_t>(values.size()));
    for(auto value : values) {
      append_u16(data, value);
    }
    return data;
  }

  QByteArray make_srgb_curve() {
    return make_parametric(
      3, {2.4, 1 / 1.055, 0.055 / 1.055, 1 / 12.92, 0.04045});
  }

  QByteArray make_profile(const Primary& red, const Primary& green,
      const Primary& blue, const QByteArray& curve,
      const QByteArray& space = "RGB ", const QByteArray& connection = "XYZ ",
      int tag_count = 6) {
    auto tags = std::vector<std::pair<QByteArray, QByteArray>>({
      std::pair(QByteArray("rXYZ"), make_xyz(red)),
      std::pair(QByteArray("gXYZ"), make_xyz(green)),
      std::pair(QByteArray("bXYZ"), make_xyz(blue)),
      std::pair(QByteArray("rTRC"), curve),
      std::pair(QByteArray("gTRC"), curve),
      std::pair(QByteArray("bTRC"), curve)});
    tags.resize(static_cast<std::size_t>(tag_count));
    auto header = QByteArray(128, '\0');
    header.replace(12, 4, "mntr");
    header.replace(16, 4, space);
    header.replace(20, 4, connection);
    header.replace(36, 4, "acsp");
    auto table = QByteArray();
    append_u32(table, static_cast<std::uint32_t>(tags.size()));
    auto contents = QByteArray();
    auto offset = 128 + 4 + 12 * static_cast<int>(tags.size());
    for(auto& tag : tags) {
      table.append(tag.first);
      append_u32(table, static_cast<std::uint32_t>(offset + contents.size()));
      append_u32(table, static_cast<std::uint32_t>(tag.second.size()));
      contents.append(tag.second);
      while(contents.size() % 4 != 0) {
        contents.append('\0');
      }
    }
    auto data = header + table + contents;
    auto size = QByteArray();
    append_u32(size, static_cast<std::uint32_t>(data.size()));
    data.replace(0, 4, size);
    return data;
  }

  DisplayConversion make_p3() {
    return DisplayConversion(*read_icc_profile(
      make_profile(P3_RED, P3_GREEN, P3_BLUE, make_srgb_curve())));
  }

  DisplayConversion make_adobe() {
    return DisplayConversion(*read_icc_profile(make_profile(
      ADOBE_RED, ADOBE_GREEN, ADOBE_BLUE, make_curve({563}))));
  }

  QColor convert(const DisplayConversion& conversion, QColor color) {
    auto converted = conversion.convert(color);
    return QColor(converted.red(), converted.green(), converted.blue(),
      converted.alpha());
  }
}

TEST_SUITE("DisplayProfile") {
  TEST_CASE("tone_curve") {
    REQUIRE(ToneCurve()(0.3) == doctest::Approx(0.3));
    REQUIRE(ToneCurve()(1.5) == 1);
    REQUIRE(ToneCurve(2)(0.5) == doctest::Approx(0.25));
    REQUIRE(ToneCurve(2).invert(0.25) == doctest::Approx(0.5));
    auto srgb = ToneCurve(std::array<double, 7>(
      {2.4, 1 / 1.055, 0.055 / 1.055, 1 / 12.92, 0.04045, 0, 0}));
    REQUIRE(srgb(0.5) == doctest::Approx(0.214041));
    REQUIRE(srgb(0.02) == doctest::Approx(0.02 / 12.92));
    REQUIRE(srgb.invert(0.214041) == doctest::Approx(0.5));
    auto sampled = ToneCurve(std::vector<double>({0, 0.25, 1}));
    REQUIRE(sampled(0.25) == doctest::Approx(0.125));
    REQUIRE(sampled(0.75) == doctest::Approx(0.625));
    REQUIRE(sampled.invert(0.625) == doctest::Approx(0.75));
    REQUIRE(sampled.invert(2) == 1);
    REQUIRE(sampled.invert(-1) == 0);
  }

  TEST_CASE("read_icc_profile") {
    auto profile = read_icc_profile(
      make_profile(P3_RED, P3_GREEN, P3_BLUE, make_srgb_curve()));
    REQUIRE(profile);
    REQUIRE(profile->m_primaries[0][0] == doctest::Approx(0.515102).epsilon(
      1e-4));
    REQUIRE(profile->m_primaries[1][1] == doctest::Approx(0.692236).epsilon(
      1e-4));
    REQUIRE(profile->m_primaries[2][0] == doctest::Approx(-0.001053).epsilon(
      1e-2));
    REQUIRE(profile->m_primaries[2][2] == doctest::Approx(0.784070).epsilon(
      1e-4));
    for(auto& curve : profile->m_curves) {
      REQUIRE(curve(0.5) == doctest::Approx(0.214041).epsilon(1e-4));
      REQUIRE(curve(0.02) == doctest::Approx(0.02 / 12.92).epsilon(1e-3));
    }
    auto gamma = read_icc_profile(make_profile(
      ADOBE_RED, ADOBE_GREEN, ADOBE_BLUE, make_curve({563})));
    REQUIRE(gamma);
    REQUIRE(gamma->m_curves[1](0.5) ==
      doctest::Approx(std::pow(0.5, 563 / 256.0)));
    auto identity = read_icc_profile(
      make_profile(SRGB_RED, SRGB_GREEN, SRGB_BLUE, make_curve({})));
    REQUIRE(identity);
    REQUIRE(identity->m_curves[2](0.3) == doctest::Approx(0.3));
    auto sampled = read_icc_profile(make_profile(
      SRGB_RED, SRGB_GREEN, SRGB_BLUE, make_curve({0, 16384, 65535})));
    REQUIRE(sampled);
    REQUIRE(sampled->m_curves[0](0.25) ==
      doctest::Approx(8192 / 65535.0));
    auto first = read_icc_profile(make_profile(
      SRGB_RED, SRGB_GREEN, SRGB_BLUE, make_parametric(1, {2, 2, -1})));
    REQUIRE(first);
    REQUIRE(first->m_curves[0](0.25) == 0);
    REQUIRE(first->m_curves[0](0.75) == doctest::Approx(0.25));
    auto second = read_icc_profile(make_profile(SRGB_RED, SRGB_GREEN,
      SRGB_BLUE, make_parametric(2, {1, 1, -0.5, 0.25})));
    REQUIRE(second);
    REQUIRE(second->m_curves[0](0.25) == doctest::Approx(0.25));
    REQUIRE(second->m_curves[0](0.75) == doctest::Approx(0.5));
    auto fourth = read_icc_profile(make_profile(SRGB_RED, SRGB_GREEN,
      SRGB_BLUE, make_parametric(4, {1, 0.5, 0, 2, 0.5, 0.25, -0.5})));
    REQUIRE(fourth);
    REQUIRE(fourth->m_curves[0](0.25) == 0);
    REQUIRE(fourth->m_curves[0](0.4) == doctest::Approx(0.3));
    REQUIRE(fourth->m_curves[0](0.8) == doctest::Approx(0.65));
  }

  TEST_CASE("read_unsupported_profile") {
    auto curve = make_srgb_curve();
    auto profile = make_profile(P3_RED, P3_GREEN, P3_BLUE, curve);
    REQUIRE(!read_icc_profile(QByteArray()));
    REQUIRE(!read_icc_profile(profile.first(130)));
    REQUIRE(!read_icc_profile(profile.first(profile.size() - 4)));
    REQUIRE(!read_icc_profile(
      make_profile(P3_RED, P3_GREEN, P3_BLUE, curve, "CMYK")));
    REQUIRE(!read_icc_profile(
      make_profile(P3_RED, P3_GREEN, P3_BLUE, curve, "RGB ", "Lab ")));
    REQUIRE(!read_icc_profile(make_profile(
      P3_RED, P3_GREEN, P3_BLUE, curve, "RGB ", "XYZ ", 5)));
    REQUIRE(!read_icc_profile(make_profile(P3_RED, P3_RED, P3_BLUE, curve)));
    REQUIRE(!read_icc_profile(
      make_profile(P3_RED, P3_GREEN, P3_BLUE, make_parametric(5, {1}))));
    REQUIRE(!read_icc_profile(
      make_profile(P3_RED, P3_GREEN, P3_BLUE, make_parametric(4, {1}))));
    REQUIRE(!read_icc_profile(make_profile(
      P3_RED, P3_GREEN, P3_BLUE, QByteArray("mft2").append(12, '\0'))));
  }

  TEST_CASE("convert_to_display_p3") {
    auto conversion = make_p3();
    REQUIRE(!conversion.is_identity());
    REQUIRE(convert(conversion, QColor(255, 0, 0)) == QColor(234, 51, 35));
    REQUIRE(convert(conversion, QColor(0, 255, 0)) == QColor(117, 251, 76));
    REQUIRE(convert(conversion, QColor(0, 0, 255)) == QColor(0, 0, 245));
    REQUIRE(
      convert(conversion, QColor(89, 131, 103)) == QColor(98, 130, 105));
    REQUIRE(
      convert(conversion, QColor(255, 255, 255)) == QColor(255, 255, 255));
    REQUIRE(
      convert(conversion, QColor(228, 228, 228)) == QColor(228, 228, 228));
    REQUIRE(convert(conversion, QColor(0, 0, 0)) == QColor(0, 0, 0));
    REQUIRE(convert(conversion, QColor(153, 0, 0, 153)) ==
      QColor(140, 31, 21, 153));
    REQUIRE(convert(conversion, QColor(0, 0, 0, 0)) == QColor(0, 0, 0, 0));
    auto& matrix = conversion.get_matrix();
    REQUIRE(matrix[0] == doctest::Approx(0.822461).epsilon(1e-3));
    REQUIRE(matrix[1] == doctest::Approx(0.177655).epsilon(1e-3));
    REQUIRE(matrix[4] == doctest::Approx(0.966828).epsilon(1e-3));
    REQUIRE(matrix[8] == doctest::Approx(0.910534).epsilon(1e-3));
    auto& table = conversion.get_table();
    REQUIRE(table.size() == 4 * DisplayConversion::TABLE_SIZE);
    REQUIRE(static_cast<float>(table[0]) == 0);
    REQUIRE(static_cast<float>(table[3]) == 1);
    REQUIRE(static_cast<float>(table[table.size() - 2]) == 1);
  }

  TEST_CASE("convert_to_adobe_rgb") {
    auto conversion = make_adobe();
    REQUIRE(!conversion.is_identity());
    REQUIRE(convert(conversion, QColor(255, 0, 0)) == QColor(219, 0, 0));
    REQUIRE(convert(conversion, QColor(0, 255, 0)) == QColor(144, 255, 60));
    REQUIRE(convert(conversion, QColor(0, 0, 255)) == QColor(0, 3, 250));
    REQUIRE(
      convert(conversion, QColor(89, 131, 103)) == QColor(103, 130, 104));
    REQUIRE(
      convert(conversion, QColor(228, 228, 228)) == QColor(227, 227, 227));
    REQUIRE(
      convert(conversion, QColor(255, 255, 255)) == QColor(255, 255, 255));
  }

  TEST_CASE("convert_image") {
    auto conversion = make_adobe();
    auto image = QImage(4, 1, QImage::Format_RGBA8888);
    image.setPixelColor(0, 0, QColor(255, 0, 0));
    image.setPixelColor(1, 0, QColor(255, 0, 0));
    image.setPixelColor(2, 0, QColor(89, 131, 103));
    image.setPixelColor(3, 0, QColor(255, 0, 0, 0));
    conversion.convert(image);
    REQUIRE(image.format() == QImage::Format_ARGB32_Premultiplied);
    REQUIRE(image.pixelColor(0, 0) == QColor(219, 0, 0));
    REQUIRE(image.pixelColor(1, 0) == QColor(219, 0, 0));
    REQUIRE(image.pixelColor(2, 0) == QColor(103, 130, 104));
    REQUIRE(image.pixelColor(3, 0).alpha() == 0);
    auto translucent = QImage(1, 1, QImage::Format_ARGB32_Premultiplied);
    translucent.setPixel(0, 0, qRgba(153, 0, 0, 153));
    conversion.convert(translucent);
    auto expected = conversion.convert(QColor(153, 0, 0, 153));
    REQUIRE(translucent.pixel(0, 0) == qRgba(expected.red(), expected.green(),
      expected.blue(), 153));
    auto opaque = QImage(1, 1, QImage::Format_RGB32);
    opaque.fill(QColor(228, 228, 228));
    conversion.convert(opaque);
    REQUIRE(opaque.format() == QImage::Format_RGB32);
    REQUIRE(opaque.pixelColor(0, 0) == QColor(227, 227, 227));
  }

  TEST_CASE("srgb_identity") {
    REQUIRE(DisplayConversion(get_srgb_profile()).is_identity());
    auto samples = std::vector<std::uint16_t>();
    for(auto i = 0; i != 1024; ++i) {
      auto value = i / 1023.0;
      auto intensity = value <= 0.04045 ? value / 12.92 :
        std::pow((value + 0.055) / 1.055, 2.4);
      samples.push_back(
        static_cast<std::uint16_t>(std::lround(intensity * 65535)));
    }
    auto profile = read_icc_profile(
      make_profile(SRGB_RED, SRGB_GREEN, SRGB_BLUE, make_curve(samples)));
    REQUIRE(profile);
    REQUIRE(DisplayConversion(*profile).is_identity());
    auto gamma = read_icc_profile(
      make_profile(SRGB_RED, SRGB_GREEN, SRGB_BLUE, make_curve({563})));
    REQUIRE(!DisplayConversion(*gamma).is_identity());
  }
}

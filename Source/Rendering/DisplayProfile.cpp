#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>
#include "Rellu/Rendering/DisplayProfile.hpp"

using namespace Rellu;

namespace {
  using Matrix3 = std::array<std::array<double, 3>, 3>;

  constexpr auto HEADER_SIZE = qsizetype(128);
  constexpr auto TAG_ENTRY_SIZE = qsizetype(12);
  constexpr auto BISECTIONS = 48;
  constexpr auto MATRIX_TOLERANCE = 5e-4;
  constexpr auto MINIMUM_DETERMINANT = 1e-6;

  constexpr std::uint32_t to_signature(const char (&name)[5]) {
    return (static_cast<std::uint32_t>(static_cast<unsigned char>(name[0])) <<
      24) | (static_cast<std::uint32_t>(static_cast<unsigned char>(name[1])) <<
      16) | (static_cast<std::uint32_t>(static_cast<unsigned char>(name[2])) <<
      8) | static_cast<std::uint32_t>(static_cast<unsigned char>(name[3]));
  }

  std::optional<std::uint32_t> read_u32(QByteArrayView data, qsizetype offset) {
    if(offset < 0 || offset > data.size() - 4) {
      return std::nullopt;
    }
    auto bytes = reinterpret_cast<const unsigned char*>(data.data()) + offset;
    return (static_cast<std::uint32_t>(bytes[0]) << 24) |
      (static_cast<std::uint32_t>(bytes[1]) << 16) |
      (static_cast<std::uint32_t>(bytes[2]) << 8) |
      static_cast<std::uint32_t>(bytes[3]);
  }

  std::optional<std::uint16_t> read_u16(QByteArrayView data, qsizetype offset) {
    if(offset < 0 || offset > data.size() - 2) {
      return std::nullopt;
    }
    auto bytes = reinterpret_cast<const unsigned char*>(data.data()) + offset;
    return static_cast<std::uint16_t>((bytes[0] << 8) | bytes[1]);
  }

  std::optional<double> read_fixed(QByteArrayView data, qsizetype offset) {
    if(auto value = read_u32(data, offset)) {
      return static_cast<std::int32_t>(*value) / 65536.0;
    }
    return std::nullopt;
  }

  std::optional<QByteArrayView> find_tag(
      QByteArrayView data, std::uint32_t signature) {
    auto count = read_u32(data, HEADER_SIZE);
    if(!count) {
      return std::nullopt;
    }
    for(auto i = qsizetype(0); i != static_cast<qsizetype>(*count); ++i) {
      auto entry = HEADER_SIZE + 4 + i * TAG_ENTRY_SIZE;
      auto name = read_u32(data, entry);
      auto offset = read_u32(data, entry + 4);
      auto size = read_u32(data, entry + 8);
      if(!name || !offset || !size) {
        return std::nullopt;
      }
      if(*name != signature) {
        continue;
      }
      if(*offset > data.size() || *size > data.size() - *offset) {
        return std::nullopt;
      }
      return data.sliced(*offset, *size);
    }
    return std::nullopt;
  }

  std::optional<std::array<double, 3>> read_xyz(QByteArrayView data) {
    if(read_u32(data, 0) != to_signature("XYZ ")) {
      return std::nullopt;
    }
    auto x = read_fixed(data, 8);
    auto y = read_fixed(data, 12);
    auto z = read_fixed(data, 16);
    if(!x || !y || !z) {
      return std::nullopt;
    }
    return std::array<double, 3>({*x, *y, *z});
  }

  std::optional<ToneCurve> read_curve(QByteArrayView data) {
    auto type = read_u32(data, 0);
    if(type == to_signature("curv")) {
      auto count = read_u32(data, 8);
      if(!count) {
        return std::nullopt;
      }
      if(*count == 0) {
        return ToneCurve();
      }
      if(*count == 1) {
        if(auto gamma = read_u16(data, 12)) {
          return ToneCurve(*gamma / 256.0);
        }
        return std::nullopt;
      }
      if(*count > static_cast<std::uint32_t>((data.size() - 12) / 2)) {
        return std::nullopt;
      }
      auto samples = std::vector<double>();
      samples.reserve(*count);
      for(auto i = qsizetype(0); i != static_cast<qsizetype>(*count); ++i) {
        samples.push_back(*read_u16(data, 12 + 2 * i) / 65535.0);
      }
      return ToneCurve(std::move(samples));
    } else if(type == to_signature("para")) {
      static constexpr auto COUNTS = std::array<int, 5>({1, 3, 4, 5, 7});
      auto function = read_u16(data, 8);
      if(!function || *function >= COUNTS.size()) {
        return std::nullopt;
      }
      auto values = std::array<double, 7>();
      for(auto i = 0; i != COUNTS[*function]; ++i) {
        auto value = read_fixed(data, 12 + 4 * i);
        if(!value) {
          return std::nullopt;
        }
        values[i] = *value;
      }
      if(*function == 0) {
        return ToneCurve(values[0]);
      } else if(*function == 3 || *function == 4) {
        return ToneCurve(values);
      } else if(values[1] == 0) {
        return std::nullopt;
      }
      auto threshold = -values[2] / values[1];
      if(*function == 1) {
        return ToneCurve(std::array<double, 7>(
          {values[0], values[1], values[2], 0, threshold, 0, 0}));
      }
      return ToneCurve(std::array<double, 7>({values[0], values[1], values[2],
        0, threshold, values[3], values[3]}));
    }
    return std::nullopt;
  }

  double get_determinant(const Matrix3& matrix) {
    return matrix[0][0] * (matrix[1][1] * matrix[2][2] -
      matrix[1][2] * matrix[2][1]) - matrix[0][1] * (matrix[1][0] *
      matrix[2][2] - matrix[1][2] * matrix[2][0]) + matrix[0][2] *
      (matrix[1][0] * matrix[2][1] - matrix[1][1] * matrix[2][0]);
  }

  Matrix3 invert(const Matrix3& matrix) {
    auto determinant = get_determinant(matrix);
    auto inverse = Matrix3();
    for(auto row = 0; row != 3; ++row) {
      for(auto column = 0; column != 3; ++column) {
        auto& first = matrix[(column + 1) % 3];
        auto& second = matrix[(column + 2) % 3];
        inverse[row][column] = (first[(row + 1) % 3] * second[(row + 2) % 3] -
          first[(row + 2) % 3] * second[(row + 1) % 3]) / determinant;
      }
    }
    return inverse;
  }

  Matrix3 multiply(const Matrix3& left, const Matrix3& right) {
    auto product = Matrix3();
    for(auto row = 0; row != 3; ++row) {
      for(auto column = 0; column != 3; ++column) {
        for(auto i = 0; i != 3; ++i) {
          product[row][column] += left[row][i] * right[i][column];
        }
      }
    }
    return product;
  }

  double decode_srgb(double value) {
    if(value <= 0.04045) {
      return value / 12.92;
    }
    return std::pow((value + 0.055) / 1.055, 2.4);
  }
}

ToneCurve::ToneCurve() noexcept
  : ToneCurve(1) {}

ToneCurve::ToneCurve(double gamma) noexcept
  : ToneCurve(std::array<double, 7>({gamma, 1, 0, 0, 0, 0, 0})) {}

ToneCurve::ToneCurve(const std::array<double, 7>& parameters) noexcept
  : m_parameters(parameters) {}

ToneCurve::ToneCurve(std::vector<double> samples)
  : m_parameters(),
    m_samples(std::move(samples)) {}

double ToneCurve::operator ()(double value) const {
  value = std::clamp(value, 0.0, 1.0);
  if(m_samples.size() >= 2) {
    auto position = value * static_cast<double>(m_samples.size() - 1);
    auto index = std::min(static_cast<std::size_t>(position),
      m_samples.size() - 2);
    auto fraction = position - static_cast<double>(index);
    return std::clamp(m_samples[index] +
      fraction * (m_samples[index + 1] - m_samples[index]), 0.0, 1.0);
  }
  auto& [gamma, scale, offset, slope, threshold, power_offset, linear_offset] =
    m_parameters;
  if(value < threshold) {
    return std::clamp(slope * value + linear_offset, 0.0, 1.0);
  }
  auto base = scale * value + offset;
  if(base <= 0) {
    return std::clamp(power_offset, 0.0, 1.0);
  }
  return std::clamp(std::pow(base, gamma) + power_offset, 0.0, 1.0);
}

double ToneCurve::invert(double intensity) const {
  auto low = 0.0;
  auto high = 1.0;
  if((*this)(low) >= intensity) {
    return low;
  }
  if((*this)(high) < intensity) {
    return high;
  }
  for(auto i = 0; i != BISECTIONS; ++i) {
    auto middle = (low + high) / 2;
    if((*this)(middle) < intensity) {
      low = middle;
    } else {
      high = middle;
    }
  }
  return high;
}

const DisplayProfile& Rellu::get_srgb_profile() {
  static const auto profile = [] {
    auto profile = DisplayProfile();
    profile.m_primaries = Matrix3({
      std::array<double, 3>({0.4360657, 0.3851471, 0.1430664}),
      std::array<double, 3>({0.2224884, 0.7168732, 0.0606079}),
      std::array<double, 3>({0.0139160, 0.0970764, 0.7140961})});
    auto curve = ToneCurve(std::array<double, 7>(
      {2.4, 1 / 1.055, 0.055 / 1.055, 1 / 12.92, 0.04045, 0, 0}));
    profile.m_curves = std::array<ToneCurve, 3>({curve, curve, curve});
    return profile;
  }();
  return profile;
}

std::optional<DisplayProfile> Rellu::read_icc_profile(QByteArrayView data) {
  if(data.size() < HEADER_SIZE + 4 ||
      read_u32(data, 16) != to_signature("RGB ") ||
      read_u32(data, 20) != to_signature("XYZ ")) {
    return std::nullopt;
  }
  static constexpr auto PRIMARIES = std::array<std::uint32_t, 3>(
    {to_signature("rXYZ"), to_signature("gXYZ"), to_signature("bXYZ")});
  static constexpr auto CURVES = std::array<std::uint32_t, 3>(
    {to_signature("rTRC"), to_signature("gTRC"), to_signature("bTRC")});
  auto profile = DisplayProfile();
  for(auto i = 0; i != 3; ++i) {
    auto primary_tag = find_tag(data, PRIMARIES[i]);
    auto curve_tag = find_tag(data, CURVES[i]);
    if(!primary_tag || !curve_tag) {
      return std::nullopt;
    }
    auto primary = read_xyz(*primary_tag);
    auto curve = read_curve(*curve_tag);
    if(!primary || !curve) {
      return std::nullopt;
    }
    for(auto row = 0; row != 3; ++row) {
      profile.m_primaries[row][i] = (*primary)[row];
    }
    profile.m_curves[i] = std::move(*curve);
  }
  if(std::abs(get_determinant(profile.m_primaries)) < MINIMUM_DETERMINANT) {
    return std::nullopt;
  }
  return profile;
}

DisplayConversion::DisplayConversion(DisplayProfile profile)
    : m_profile(std::move(profile)),
      m_table(4 * TABLE_SIZE) {
  auto matrix = multiply(
    invert(m_profile.m_primaries), get_srgb_profile().m_primaries);
  auto is_diagonal = true;
  for(auto row = 0; row != 3; ++row) {
    auto sum = matrix[row][0] + matrix[row][1] + matrix[row][2];
    for(auto column = 0; column != 3; ++column) {
      if(sum > 0) {
        matrix[row][column] /= sum;
      }
      m_matrix[3 * row + column] = static_cast<float>(matrix[row][column]);
      if(std::abs(matrix[row][column] - (row == column ? 1 : 0)) >
          MATRIX_TOLERANCE) {
        is_diagonal = false;
      }
    }
  }
  for(auto i = 0; i != TABLE_SIZE; ++i) {
    auto intensity = std::pow(i / (TABLE_SIZE - 1.0), 3.0);
    for(auto channel = 0; channel != 3; ++channel) {
      m_table[4 * i + channel] =
        qfloat16(m_profile.m_curves[channel].invert(intensity));
    }
    m_table[4 * i + 3] = qfloat16(1);
  }
  for(auto value = 0; value != 256; ++value) {
    m_intensities[value] = static_cast<float>(decode_srgb(value / 255.0));
  }
  m_is_identity = is_diagonal;
  for(auto value = 0; value != 256 && m_is_identity; ++value) {
    for(auto color : {QColor(value, 0, 0), QColor(0, value, 0),
        QColor(0, 0, value), QColor(value, value, value)}) {
      if(convert(color).rgba() != color.rgba()) {
        m_is_identity = false;
        break;
      }
    }
  }
}

const DisplayProfile& DisplayConversion::get_profile() const {
  return m_profile;
}

bool DisplayConversion::is_identity() const {
  return m_is_identity;
}

const std::array<float, 9>& DisplayConversion::get_matrix() const {
  return m_matrix;
}

const std::vector<qfloat16>& DisplayConversion::get_table() const {
  return m_table;
}

QColor DisplayConversion::convert(const QColor& color) const {
  auto alpha = color.alphaF();
  if(alpha <= 0) {
    return color;
  }
  auto intensities = std::array<float, 3>();
  auto components = std::array<float, 3>(
    {color.redF(), color.greenF(), color.blueF()});
  for(auto i = 0; i != 3; ++i) {
    intensities[i] = static_cast<float>(
      decode_srgb(std::clamp(components[i] / alpha, 0.0f, 1.0f)));
  }
  auto result = encode(intensities);
  return QColor::fromRgbF(result[0] * alpha, result[1] * alpha,
    result[2] * alpha, alpha);
}

void DisplayConversion::convert(QImage& image) const {
  if(image.format() != QImage::Format_ARGB32_Premultiplied &&
      image.format() != QImage::Format_RGB32) {
    image.convertTo(QImage::Format_ARGB32_Premultiplied);
  }
  auto last = std::optional<std::pair<QRgb, QRgb>>();
  for(auto y = 0; y != image.height(); ++y) {
    auto line = reinterpret_cast<QRgb*>(image.scanLine(y));
    for(auto x = 0; x != image.width(); ++x) {
      auto pixel = line[x];
      if(last && last->first == pixel) {
        line[x] = last->second;
        continue;
      }
      auto alpha = qAlpha(pixel);
      auto converted = pixel;
      if(alpha == 255) {
        auto result = encode({m_intensities[qRed(pixel)],
          m_intensities[qGreen(pixel)], m_intensities[qBlue(pixel)]});
        auto to_byte = [] (float value) {
          return static_cast<int>(std::lround(255 * value));
        };
        converted = qRgba(to_byte(result[0]), to_byte(result[1]),
          to_byte(result[2]), 255);
      } else if(alpha != 0) {
        auto color = convert(
          QColor(qRed(pixel), qGreen(pixel), qBlue(pixel), alpha));
        converted = qRgba(color.red(), color.green(), color.blue(), alpha);
      }
      last.emplace(pixel, converted);
      line[x] = converted;
    }
  }
}

std::array<float, 3> DisplayConversion::encode(
    const std::array<float, 3>& intensities) const {
  auto result = std::array<float, 3>();
  for(auto channel = 0; channel != 3; ++channel) {
    auto intensity = std::clamp(
      m_matrix[3 * channel] * intensities[0] +
      m_matrix[3 * channel + 1] * intensities[1] +
      m_matrix[3 * channel + 2] * intensities[2], 0.0f, 1.0f);
    auto position = std::cbrt(intensity) * (TABLE_SIZE - 1);
    auto index = std::min(static_cast<int>(position), TABLE_SIZE - 2);
    auto fraction = static_cast<float>(position - index);
    auto low = static_cast<float>(m_table[4 * index + channel]);
    auto high = static_cast<float>(m_table[4 * (index + 1) + channel]);
    result[channel] = low + fraction * (high - low);
  }
  return result;
}

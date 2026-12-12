#include <cstddef>
#include <cstring>
#include <memory>
#include <vector>
#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QImage>
#include <doctest/doctest.h>
#include "Rellu/Rendering/ImageSource.hpp"

using namespace Rellu;

namespace {
  auto encode(const QImage& image) {
    auto bytes = QByteArray();
    auto buffer = QBuffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    auto data = std::make_shared<std::vector<std::byte>>(bytes.size());
    std::memcpy(data->data(), bytes.constData(), bytes.size());
    return std::shared_ptr<const std::vector<std::byte>>(std::move(data));
  }
}

TEST_SUITE("ImageSource") {
  TEST_CASE("encoded_image") {
    auto image = QImage(5, 3, QImage::Format_ARGB32);
    image.fill(QColor(10, 20, 30, 40));
    image.setPixelColor(4, 2, QColor(200, 100, 50));
    auto data = encode(image);
    auto source = ImageSource(data);
    REQUIRE(source.get_size() == QSize(5, 3));
    auto& decoded = source.get_image();
    REQUIRE(decoded);
    REQUIRE(*decoded == QImage::fromData(
      reinterpret_cast<const uchar*>(data->data()),
      static_cast<int>(data->size())));
    REQUIRE(source.get_image() == decoded);
  }

  TEST_CASE("prefetch") {
    auto image = QImage(7, 5, QImage::Format_ARGB32);
    image.fill(QColor(50, 60, 70));
    auto data = encode(image);
    auto source = ImageSource(data);
    source.prefetch();
    source.prefetch();
    auto& decoded = source.get_image();
    REQUIRE(decoded);
    REQUIRE(*decoded == QImage::fromData(
      reinterpret_cast<const uchar*>(data->data()),
      static_cast<int>(data->size())));
    auto undecodable = ImageSource(
      std::make_shared<const std::vector<std::byte>>(
        std::vector<std::byte>(16, std::byte(7))));
    undecodable.prefetch();
    REQUIRE(!undecodable.get_image());
  }

  TEST_CASE("undecodable_data") {
    auto data = std::make_shared<const std::vector<std::byte>>(
      std::vector<std::byte>(16, std::byte(7)));
    auto source = ImageSource(data);
    REQUIRE(source.get_size().isEmpty());
    REQUIRE(!source.get_image());
  }

  TEST_CASE("decoded_image") {
    auto image = QImage(2, 4, QImage::Format_RGBA8888);
    image.fill(QColor(1, 2, 3));
    auto source = ImageSource(image);
    REQUIRE(source.get_size() == QSize(2, 4));
    REQUIRE(*source.get_image() == image);
    REQUIRE(!ImageSource(QImage()).get_image());
  }
}

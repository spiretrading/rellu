#include <future>
#include <system_error>
#include <utility>
#include <QBuffer>
#include <QByteArray>
#include <QImageReader>
#include "Rellu/Rendering/ImageSource.hpp"

using namespace Rellu;

namespace {
  QImage decode(const std::vector<std::byte>& data) {
    return QImage::fromData(reinterpret_cast<const uchar*>(data.data()),
      static_cast<int>(data.size()));
  }
}

ImageSource::ImageSource(QImage image)
    : m_size(image.size()) {
  if(!image.isNull()) {
    m_image = std::make_shared<const QImage>(std::move(image));
  }
  std::call_once(m_decoding, [] {});
}

ImageSource::ImageSource(std::shared_ptr<const std::vector<std::byte>> data)
    : m_data(std::move(data)) {
  auto bytes = QByteArray::fromRawData(
    reinterpret_cast<const char*>(m_data->data()),
    static_cast<qsizetype>(m_data->size()));
  auto buffer = QBuffer(&bytes);
  buffer.open(QIODevice::ReadOnly);
  m_size = QImageReader(&buffer).effectiveSize();
  if(m_size.isEmpty()) {
    auto image = decode(*m_data);
    m_size = image.size();
    if(!image.isNull()) {
      m_image = std::make_shared<const QImage>(std::move(image));
    }
    std::call_once(m_decoding, [] {});
  }
}

QSize ImageSource::get_size() const {
  return m_size;
}

const std::shared_ptr<const QImage>& ImageSource::get_image() const {
  std::call_once(m_decoding, [&] {
    auto image = decode(*m_data);
    if(!image.isNull() && image.size() == m_size) {
      m_image = std::make_shared<const QImage>(std::move(image));
    }
  });
  return m_image;
}

void ImageSource::prefetch() const {
  std::call_once(m_prefetching, [&] {
    try {
      m_prefetch = std::async(std::launch::async, [this] {
        get_image();
      });
    } catch(const std::system_error&) {
    }
  });
}

#ifndef RELLU_RENDERING_IMAGE_SOURCE_HPP
#define RELLU_RENDERING_IMAGE_SOURCE_HPP
#include <cstddef>
#include <future>
#include <memory>
#include <mutex>
#include <vector>
#include <QImage>
#include <QSize>

namespace Rellu {

  /** An image whose pixels are decoded from its encoded data when needed. */
  class ImageSource {
    public:

      /**
       * Constructs an ImageSource holding decoded pixels.
       * @param image The image.
       */
      explicit ImageSource(QImage image);

      /**
       * Constructs an ImageSource decoding encoded data.
       * @param data The encoded data, which must remain unchanged.
       */
      explicit ImageSource(std::shared_ptr<const std::vector<std::byte>> data);

      /** Returns the size in pixels of the decoded image. */
      QSize get_size() const;

      /** Returns the decoded image, null if the data can not be decoded. */
      std::shared_ptr<const QImage> get_image() const;

      /**
       * Returns the decoded image in Format_RGBA8888_Premultiplied, null if
       * the data can not be decoded.
       */
      std::shared_ptr<const QImage> get_premultiplied() const;

      /** Starts decoding the image on another thread. */
      void prefetch() const;

    private:
      std::shared_ptr<const std::vector<std::byte>> m_data;
      QSize m_size;
      mutable std::mutex m_mutex;
      mutable bool m_is_decoded;
      mutable bool m_is_premultiplied;
      mutable std::shared_ptr<const QImage> m_image;
      mutable std::shared_ptr<const QImage> m_premultiplied;
      mutable std::once_flag m_prefetching;
      mutable std::future<void> m_prefetch;

      ImageSource(const ImageSource&) = delete;
      ImageSource& operator =(const ImageSource&) = delete;
  };
}

#endif

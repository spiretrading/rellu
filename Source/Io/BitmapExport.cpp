#include <algorithm>
#include <array>
#include <csetjmp>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
#include <QByteArray>
#include <QColor>
#include <QFile>
#include <QPainter>
#include <QString>
#include <QtJpeg/jpeglib.h>
#include <QtZlib/zlib.h>
#include "Rellu/Io/BitmapExport.hpp"
#include "Parallel.hpp"

using namespace Rellu;

namespace {
  constexpr auto PNG_SIGNATURE = "\x89PNG\r\n\x1a\n";
  constexpr auto PNG_SIGNATURE_SIZE = 8;
  constexpr auto PNG_PIXEL_SIZE = std::size_t(4);
  constexpr auto PNG_CHUNK_SIZE = qsizetype(8192);
  constexpr auto PNG_SEGMENT_SIZE = std::size_t(1) << 20;
  constexpr auto PNG_WINDOW_SIZE = std::size_t(1) << 15;
  constexpr auto PNG_WINDOW_BITS = 15;
  constexpr auto PNG_COMPRESSION = 6;
  constexpr auto PNG_MEMORY_LEVEL = 8;

  std::uint32_t compute_crc(const char* data, qsizetype size) {
    static const auto TABLE = [] {
      auto table = std::array<std::uint32_t, 256>();
      for(auto i = std::uint32_t(0); i != 256; ++i) {
        auto value = i;
        for(auto bit = 0; bit != 8; ++bit) {
          if(value & 1) {
            value = 0xEDB88320u ^ (value >> 1);
          } else {
            value >>= 1;
          }
        }
        table[i] = value;
      }
      return table;
    }();
    auto crc = 0xFFFFFFFFu;
    for(auto i = qsizetype(0); i != size; ++i) {
      crc = TABLE[(crc ^ static_cast<std::uint8_t>(data[i])) & 0xFF] ^
        (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
  }

  void append_number(QByteArray& bytes, std::uint32_t value) {
    bytes.append(static_cast<char>(value >> 24));
    bytes.append(static_cast<char>(value >> 16));
    bytes.append(static_cast<char>(value >> 8));
    bytes.append(static_cast<char>(value));
  }

  void append_chunk(
      QByteArray& bytes, const QByteArray& type, const QByteArray& data) {
    append_number(bytes, static_cast<std::uint32_t>(data.size()));
    auto body = type + data;
    bytes.append(body);
    append_number(bytes, compute_crc(body.constData(), body.size()));
  }

  template<int F>
  std::size_t apply_filter(const std::uint8_t* row,
      const std::uint8_t* previous, std::size_t length,
      std::uint8_t* output) {
    auto cost = std::size_t(0);
    for(auto i = std::size_t(0); i != length; ++i) {
      auto a = 0;
      auto c = 0;
      if(i >= PNG_PIXEL_SIZE) {
        a = row[i - PNG_PIXEL_SIZE];
        c = previous[i - PNG_PIXEL_SIZE];
      }
      auto b = static_cast<int>(previous[i]);
      auto prediction = 0;
      if constexpr(F == 1) {
        prediction = a;
      } else if constexpr(F == 2) {
        prediction = b;
      } else if constexpr(F == 3) {
        prediction = (a + b) / 2;
      } else if constexpr(F == 4) {
        auto p = b - c;
        auto q = a - c;
        auto distance_a = std::abs(p);
        auto distance_b = std::abs(q);
        auto distance_c = std::abs(p + q);
        if(distance_a <= distance_b && distance_a <= distance_c) {
          prediction = a;
        } else if(distance_b <= distance_c) {
          prediction = b;
        } else {
          prediction = c;
        }
      }
      auto value = static_cast<std::uint8_t>(row[i] - prediction);
      output[i] = value;
      cost += value < 128 ? value : 256 - value;
    }
    return cost;
  }

  void filter_rows(const QImage& image, int first, int last,
      std::vector<std::uint8_t>& output) {
    auto length = PNG_PIXEL_SIZE * static_cast<std::size_t>(image.width());
    output.resize(static_cast<std::size_t>(last - first) * (length + 1));
    auto zeros = std::vector<std::uint8_t>(length, 0);
    auto candidates = std::vector<std::uint8_t>(4 * length);
    auto is_sub = image.width() != 1;
    auto is_up = image.height() != 1;
    auto is_predicted = is_sub && is_up;
    for(auto y = first; y != last; ++y) {
      auto row = image.constScanLine(y);
      auto previous = y == 0 ? zeros.data() : image.constScanLine(y - 1);
      auto line = output.data() + static_cast<std::size_t>(y - first) *
        (length + 1);
      auto best = 0;
      auto cost = std::size_t(0);
      for(auto i = std::size_t(0); i != length; ++i) {
        cost += row[i] < 128 ? row[i] : 256 - row[i];
      }
      auto consider = [&] (int filter, std::size_t candidate) {
        if(candidate < cost) {
          cost = candidate;
          best = filter;
        }
      };
      if(is_sub) {
        consider(1, apply_filter<1>(row, previous, length, candidates.data()));
      }
      if(is_up) {
        consider(2,
          apply_filter<2>(row, previous, length, candidates.data() + length));
      }
      if(is_predicted) {
        consider(3, apply_filter<3>(
          row, previous, length, candidates.data() + 2 * length));
        consider(4, apply_filter<4>(
          row, previous, length, candidates.data() + 3 * length));
      }
      line[0] = static_cast<std::uint8_t>(best);
      if(best == 0) {
        std::memcpy(line + 1, row, length);
      } else {
        std::memcpy(line + 1,
          candidates.data() + static_cast<std::size_t>(best - 1) * length,
          length);
      }
    }
  }

  struct PngSegment {
    std::string m_data;
    uLong m_checksum = 0;
    std::size_t m_size = 0;
  };

  void compress_rows(const QImage& image, int first, int last, bool is_last,
      PngSegment& segment) {
    auto length = PNG_PIXEL_SIZE * static_cast<std::size_t>(image.width()) +
      1;
    auto history = static_cast<int>(std::min<std::size_t>(first,
      (PNG_WINDOW_SIZE + length - 1) / length));
    auto rows = std::vector<std::uint8_t>();
    filter_rows(image, first - history, last, rows);
    auto data = rows.data() + static_cast<std::size_t>(history) * length;
    segment.m_size = static_cast<std::size_t>(last - first) * length;
    segment.m_checksum = adler32(adler32(0, nullptr, 0), data,
      static_cast<uInt>(segment.m_size));
    auto stream = z_stream();
    if(deflateInit2(&stream, PNG_COMPRESSION, Z_DEFLATED, -PNG_WINDOW_BITS,
        PNG_MEMORY_LEVEL, Z_FILTERED) != Z_OK) {
      throw std::runtime_error("The PNG encoding failed.");
    }
    if(history != 0) {
      auto dictionary = std::min(PNG_WINDOW_SIZE,
        static_cast<std::size_t>(history) * length);
      deflateSetDictionary(
        &stream, data - dictionary, static_cast<uInt>(dictionary));
    }
    segment.m_data.resize(
      deflateBound(&stream, static_cast<uLong>(segment.m_size)) + 16);
    stream.next_in = data;
    stream.avail_in = static_cast<uInt>(segment.m_size);
    auto flush = is_last ? Z_FINISH : Z_SYNC_FLUSH;
    auto written = std::size_t(0);
    while(true) {
      stream.next_out =
        reinterpret_cast<Bytef*>(segment.m_data.data() + written);
      stream.avail_out = static_cast<uInt>(segment.m_data.size() - written);
      auto result = deflate(&stream, flush);
      written = segment.m_data.size() - stream.avail_out;
      if(result == Z_STREAM_END ||
          (!is_last && stream.avail_in == 0 && stream.avail_out != 0)) {
        break;
      } else if(result != Z_OK && result != Z_BUF_ERROR) {
        deflateEnd(&stream);
        throw std::runtime_error("The PNG encoding failed.");
      }
      segment.m_data.resize(2 * segment.m_data.size());
    }
    deflateEnd(&stream);
    segment.m_data.resize(written);
  }

  QByteArray compress_image(const QImage& image) {
    auto length = PNG_PIXEL_SIZE * static_cast<std::size_t>(image.width()) +
      1;
    auto rows = static_cast<int>(
      std::max<std::size_t>(1, PNG_SEGMENT_SIZE / length));
    auto count = (image.height() + rows - 1) / rows;
    auto segments = std::vector<PngSegment>(static_cast<std::size_t>(count));
    parallel_for(segments.size(), [&] (std::size_t index) {
      auto first = static_cast<int>(index) * rows;
      compress_rows(image, first, std::min(image.height(), first + rows),
        index + 1 == segments.size(), segments[index]);
    });
    auto stream = QByteArray();
    stream.append(char(0x78));
    stream.append(char(0x9C));
    auto checksum = segments.front().m_checksum;
    for(auto i = std::size_t(0); i != segments.size(); ++i) {
      auto& segment = segments[i];
      stream.append(segment.m_data.data(),
        static_cast<qsizetype>(segment.m_data.size()));
      if(i != 0) {
        checksum = adler32_combine(checksum, segment.m_checksum,
          static_cast<z_off_t>(segment.m_size));
      }
    }
    append_number(stream, static_cast<std::uint32_t>(checksum));
    return stream;
  }

  QByteArray make_png(const QImage& image) {
    auto png = QByteArray(PNG_SIGNATURE, PNG_SIGNATURE_SIZE);
    auto header = QByteArray();
    append_number(header, static_cast<std::uint32_t>(image.width()));
    append_number(header, static_cast<std::uint32_t>(image.height()));
    header.append(char(8));
    header.append(char(6));
    header.append(QByteArray(3, char(0)));
    append_chunk(png, "IHDR", header);
    append_chunk(png, "sBIT", QByteArray(4, char(8)));
    auto stream = compress_image(image);
    for(auto position = qsizetype(0); position < stream.size();
        position += PNG_CHUNK_SIZE) {
      append_chunk(png, "IDAT", stream.mid(position, PNG_CHUNK_SIZE));
    }
    append_chunk(png, "IEND", QByteArray());
    return png;
  }

  void write_file(const QByteArray& bytes, const std::filesystem::path& path) {
    auto file = QFile(QString::fromStdU16String(path.u16string()));
    if(!file.open(QIODevice::WriteOnly) ||
        file.write(bytes) != bytes.size()) {
      throw std::runtime_error(file.errorString().toStdString());
    }
  }

  struct JpegError {
    jpeg_error_mgr m_manager;
    std::jmp_buf m_jump;
  };

  void exit_on_error(j_common_ptr info) {
    std::longjmp(reinterpret_cast<JpegError*>(info->err)->m_jump, 1);
  }

  bool compress(const QImage& image, int quality, unsigned char** buffer,
      unsigned long* size) {
    auto info = jpeg_compress_struct();
    auto error = JpegError();
    info.err = jpeg_std_error(&error.m_manager);
    error.m_manager.error_exit = exit_on_error;
    if(setjmp(error.m_jump)) {
      jpeg_destroy_compress(&info);
      return false;
    }
    jpeg_create_compress(&info);
    jpeg_mem_dest(&info, buffer, size);
    info.image_width = static_cast<JDIMENSION>(image.width());
    info.image_height = static_cast<JDIMENSION>(image.height());
    info.input_components = 3;
    info.in_color_space = JCS_RGB;
    jpeg_set_defaults(&info);
    jpeg_set_quality(&info, quality, TRUE);
    info.optimize_coding = TRUE;
    jpeg_start_compress(&info, TRUE);
    while(info.next_scanline < info.image_height) {
      auto row = const_cast<JSAMPROW>(reinterpret_cast<const JSAMPLE*>(
        image.constScanLine(static_cast<int>(info.next_scanline))));
      jpeg_write_scanlines(&info, &row, 1);
    }
    jpeg_finish_compress(&info);
    jpeg_destroy_compress(&info);
    return true;
  }
}

QByteArray Rellu::encode_jpg(const QImage& image, int quality) {
  auto source = image.convertToFormat(QImage::Format_RGB888);
  auto buffer = static_cast<unsigned char*>(nullptr);
  auto size = 0ul;
  auto is_compressed = compress(source, quality, &buffer, &size);
  auto bytes = QByteArray();
  if(is_compressed) {
    bytes = QByteArray(reinterpret_cast<const char*>(buffer),
      static_cast<qsizetype>(size));
  }
  std::free(buffer);
  if(!is_compressed) {
    throw std::runtime_error("The JPG encoding failed.");
  }
  return bytes;
}

QByteArray Rellu::encode_png(const QImage& image) {
  if(image.isNull()) {
    throw std::runtime_error("The image is empty.");
  }
  return make_png(image.convertToFormat(QImage::Format_RGBA8888));
}

void Rellu::write_png_export(
    const QImage& image, const std::filesystem::path& path) {
  write_file(encode_png(image), path);
}

void Rellu::write_jpg_export(
    const QImage& image, const std::filesystem::path& path, int quality) {
  if(image.isNull()) {
    throw std::runtime_error("The image is empty.");
  }
  auto opaque = QImage(image.size(), QImage::Format_RGB32);
  opaque.fill(QColor(255, 255, 255));
  auto painter = QPainter(&opaque);
  painter.drawImage(0, 0, image);
  painter.end();
  write_file(encode_jpg(opaque, std::clamp(quality, 0, 100)), path);
}

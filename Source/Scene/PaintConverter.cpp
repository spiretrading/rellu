#include <algorithm>
#include <cstddef>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>
#include "Rellu/Scene/PaintConverter.hpp"

using namespace Rellu;

namespace {
  constexpr auto PRUNED_SIZE = std::size_t(64);

  struct Decoded {
    std::weak_ptr<const std::vector<std::byte>> m_data;
    std::weak_ptr<const ImageSource> m_image;
  };

  std::mutex& get_decoded_mutex() {
    static auto mutex = std::mutex();
    return mutex;
  }

  std::unordered_map<const void*, Decoded>& get_decoded() {
    static auto decoded = std::unordered_map<const void*, Decoded>();
    return decoded;
  }

  std::shared_ptr<const ImageSource> find_decoded(
      const std::shared_ptr<const std::vector<std::byte>>& data) {
    auto lock = std::lock_guard(get_decoded_mutex());
    auto& decoded = get_decoded();
    auto entry = decoded.find(data.get());
    if(entry == decoded.end() || entry->second.m_data.lock() != data) {
      return nullptr;
    }
    return entry->second.m_image.lock();
  }

  void add_decoded(const std::shared_ptr<const std::vector<std::byte>>& data,
      const std::shared_ptr<const ImageSource>& image) {
    auto lock = std::lock_guard(get_decoded_mutex());
    auto& decoded = get_decoded();
    if(decoded.size() >= PRUNED_SIZE) {
      std::erase_if(decoded, [] (const auto& entry) {
        return entry.second.m_image.expired() ||
          entry.second.m_data.expired();
      });
    }
    decoded.insert_or_assign(data.get(), Decoded(data, image));
  }

  Size get_size(const ImageFill& fill, QSize size) {
    if(fill.m_size.m_width > 0 && fill.m_size.m_height > 0) {
      return fill.m_size;
    }
    return Size(size.width(), size.height());
  }
}

PaintConverter::PaintConverter(const Document& document)
  : m_document(&document) {}

std::optional<Paint> PaintConverter::convert(
    const Fill& fill, const Path& outline) {
  if(auto solid = std::get_if<SolidFill>(&fill)) {
    return SolidPaint(solid->m_color);
  } else if(auto gradient = std::get_if<GradientFill>(&fill)) {
    if(gradient->m_stops.empty()) {
      return std::nullopt;
    }
    auto transform = gradient->m_transform;
    auto geometry = gradient->m_geometry;
    if(gradient->m_units == GradientUnits::OBJECT_BOUNDING_BOX) {
      auto bounds = get_bounds(outline);
      if(std::holds_alternative<RadialGradient>(geometry) &&
          bounds.m_width > 0 && bounds.m_height > 0) {
        return GradientPaint(std::move(geometry), gradient->m_stops,
          get_radial_transform(*gradient, bounds));
      }
      transform = make_translation(bounds.m_x, bounds.m_y) *
        make_scale(bounds.m_width, bounds.m_height) * transform;
      if(auto linear = std::get_if<LinearGradient>(&geometry)) {
        linear->m_start = transform.map(linear->m_start);
        linear->m_end = transform.map(linear->m_end);
        transform = Matrix();
      }
    }
    return GradientPaint(std::move(geometry), gradient->m_stops, transform);
  } else if(auto image_fill = std::get_if<ImageFill>(&fill)) {
    auto image = get_image(image_fill->m_image);
    if(!image) {
      return std::nullopt;
    }
    return ImagePaint(image,
      get_image_transform(*image_fill, get_bounds(outline), image->get_size()));
  }
  return std::nullopt;
}

std::shared_ptr<const ImageSource> PaintConverter::get_image(
    const ImageId& id) {
  auto& images = m_document->get_resources().m_images;
  auto resource = images.find(id);
  if(resource == images.end()) {
    m_images.erase(id);
    return nullptr;
  }
  auto& data = resource->second.m_data.get_pointer();
  auto& entry = m_images[id];
  if(entry.m_data != data) {
    entry.m_data = data;
    entry.m_image = find_decoded(data);
    if(!entry.m_image) {
      auto image = std::make_shared<const ImageSource>(data);
      if(!image->get_size().isEmpty()) {
        image->prefetch();
        entry.m_image = std::move(image);
        add_decoded(data, entry.m_image);
      }
    }
  }
  return entry.m_image;
}

Rect Rellu::get_default_image_bounds(
    const ImageFill& fill, const Rect& bounds, QSize size) {
  if(fill.m_scale_behavior != ScaleBehavior::COVER) {
    return bounds;
  }
  auto image = get_size(fill, size);
  if(!(image.m_width > 0) || !(image.m_height > 0)) {
    return bounds;
  }
  auto scale = std::max(
    bounds.m_width / image.m_width, bounds.m_height / image.m_height);
  auto center = bounds.get_center();
  auto width = image.m_width * scale;
  auto height = image.m_height * scale;
  return Rect(
    center.m_x - width / 2, center.m_y - height / 2, width, height);
}

Matrix Rellu::get_image_transform(
    const ImageFill& fill, const Rect& bounds, QSize size) {
  auto [width, height] = get_size(fill, size);
  if(!(width > 0) || !(height > 0) || size.isEmpty()) {
    return Matrix();
  }
  auto image = get_default_image_bounds(fill, bounds, size);
  auto horizontal =
    image.m_width / width * fill.m_scale * fill.m_horizontal_scale;
  auto vertical =
    image.m_height / height * fill.m_scale * fill.m_vertical_scale;
  if(fill.m_is_flipped_horizontally) {
    horizontal = -horizontal;
  }
  if(fill.m_is_flipped_vertically) {
    vertical = -vertical;
  }
  auto center = bounds.get_center() + Point(
    fill.m_offset.m_x * image.m_width, fill.m_offset.m_y * image.m_height);
  return make_translation(center.m_x, center.m_y) *
    make_scale(horizontal, vertical) *
    make_translation(-width / 2, -height / 2) *
    make_scale(width / size.width(), height / size.height());
}

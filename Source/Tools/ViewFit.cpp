#include <algorithm>
#include <cmath>
#include <limits>
#include "Rellu/Tools/ViewFit.hpp"

using namespace Rellu;

namespace {
  constexpr auto SNAP_TOLERANCE = 1e-6;
  constexpr auto TOP_RESIZE_HEIGHT = 4.0;
  constexpr auto TOP_CORNER_HEIGHT = 6.0;
  constexpr auto TOP_CORNER_LENGTH = 12.0;
  constexpr auto BOTTOM_CORNER_LENGTH = 18.0;

  Size get_fitted_size(Size size) {
    return Size(std::max(size.m_width - 2 * FIT_PADDING_X, 1.0),
      std::max(size.m_height - 2 * FIT_PADDING_Y, 1.0));
  }
}

ViewFit Rellu::fit_view(const Rect& region, Size size, double maximum) {
  auto fit = ViewFit();
  auto fitted = get_fitted_size(size);
  auto zoom = std::numeric_limits<double>::infinity();
  if(region.m_width > 0) {
    zoom = fitted.m_width / region.m_width;
  }
  if(region.m_height > 0) {
    zoom = std::min(zoom, fitted.m_height / region.m_height);
  }
  if(std::isfinite(zoom)) {
    fit.m_zoom = std::clamp(zoom, MINIMUM_ZOOM, maximum);
  }
  auto center = region.get_center();
  fit.m_offset = Point(size.m_width / 2 - fit.m_zoom * center.m_x,
    size.m_height / 2 - fit.m_zoom * center.m_y);
  return fit;
}

double Rellu::fit_pane_width(double stored, double available) {
  auto width = std::max(
    std::min(stored, available - PANE_CANVAS_WIDTH), MINIMUM_PANE_WIDTH);
  if(available - width < MINIMUM_CANVAS_WIDTH) {
    width = std::max(available - MINIMUM_CANVAS_WIDTH, 0.0);
  }
  return width;
}

Size Rellu::get_minimum_client_size(double ratio, double border) {
  return Size(std::round(MINIMUM_CLIENT_WIDTH * ratio),
    std::round(MINIMUM_WINDOW_HEIGHT * ratio) - border);
}

FramePart Rellu::get_frame_part(
    const Rect& bounds, Point point, double border, double ratio) {
  auto left = point.m_x - bounds.get_left();
  auto right = bounds.get_right() - point.m_x;
  auto top = point.m_y - bounds.get_top();
  auto is_left = left < border;
  auto is_right = right <= border;
  if(bounds.get_bottom() - point.m_y <= border) {
    auto corner = std::round(BOTTOM_CORNER_LENGTH * ratio);
    if(is_left || left < corner) {
      return FramePart::BOTTOM_LEFT;
    } else if(is_right || right < corner) {
      return FramePart::BOTTOM_RIGHT;
    }
    return FramePart::BOTTOM;
  } else if(is_left || is_right) {
    if(top < std::round(TOP_CORNER_HEIGHT * ratio)) {
      return is_left ? FramePart::TOP_LEFT : FramePart::TOP_RIGHT;
    }
    return is_left ? FramePart::LEFT : FramePart::RIGHT;
  } else if(top < 1) {
    return FramePart::TOP_EDGE;
  } else if(top < 1 + std::round(TOP_RESIZE_HEIGHT * ratio)) {
    auto corner = std::round(TOP_CORNER_LENGTH * ratio);
    if(left < corner) {
      return FramePart::TOP_LEFT;
    } else if(right < corner) {
      return FramePart::TOP_RIGHT;
    }
    return FramePart::TOP;
  }
  return FramePart::INTERIOR;
}

Point Rellu::snap_view_offset(Point offset, Point origin, double ratio) {
  if(!(ratio > 0)) {
    return offset;
  }
  auto snap = [&] (double value, double corner) {
    auto device = (value - corner) * ratio;
    auto nearest = std::round(device);
    if(std::abs(device - nearest) < SNAP_TOLERANCE) {
      return corner + nearest / ratio;
    }
    return corner + std::trunc(device) / ratio;
  };
  return Point(snap(offset.m_x, origin.m_x), snap(offset.m_y, origin.m_y));
}

Rect Rellu::get_fitted_region(Point center, double zoom, Size size) {
  auto fitted = get_fitted_size(size);
  auto width = fitted.m_width / zoom;
  auto height = fitted.m_height / zoom;
  return Rect(center.m_x - width / 2, center.m_y - height / 2, width, height);
}

std::optional<Point> Rellu::find_scroll_center(
    const Rect& region, const Rect& visible) {
  if(region.get_left() >= visible.get_left() &&
      region.get_top() >= visible.get_top() &&
      region.get_right() <= visible.get_right() &&
      region.get_bottom() <= visible.get_bottom()) {
    return std::nullopt;
  }
  return region.get_center();
}

bool Rellu::is_settled(
    bool is_restored_expanded, bool is_expanded, Size size, Size area) {
  return !is_restored_expanded || (is_expanded &&
    size.m_width >= area.m_width - 1 && size.m_height >= area.m_height - 1);
}

Rect Rellu::center_window(Size size, const Rect& area) {
  auto width = std::min(size.m_width, area.m_width);
  auto height = std::min(size.m_height, area.m_height);
  return Rect(area.m_x + std::floor((area.m_width - width) / 2),
    area.m_y + std::floor((area.m_height - height) / 2), width, height);
}

Rect Rellu::fit_window(const Rect& bounds, const Rect& area) {
  auto width = std::min(bounds.m_width, area.m_width);
  auto height = std::min(bounds.m_height, area.m_height);
  return Rect(
    std::clamp(bounds.m_x, area.m_x, area.get_right() - width),
    std::clamp(bounds.m_y, area.m_y, area.get_bottom() - height), width,
    height);
}
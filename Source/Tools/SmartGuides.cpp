#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <unordered_set>
#include <utility>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/ArtboardCommands.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Tools/SmartGuides.hpp"

using namespace Rellu;

namespace {
  constexpr auto TOLERANCE = 1e-6;
  constexpr auto SCREEN_TOLERANCE = 1e-6;
  constexpr auto LINE_TOLERANCE = 0.001;
  constexpr auto LINE_THRESHOLD = 4.0;
  constexpr auto ALIGNMENT_DISTANCE = 0.5;
  constexpr auto MAXIMUM_LABELS = std::size_t(256);
  constexpr auto OBJECTS_PER_BIN = std::size_t(4);
  constexpr auto MAXIMUM_BINS = std::size_t(4096);
  constexpr auto MINIMUM_WIDE_BINS = std::size_t(4);
  constexpr auto DASH_LENGTH = 2.0;

  std::optional<std::pair<double, double>> clip_line(
      Point start, Point end, const Rect& rect) {
    auto low = 0.0;
    auto high = 1.0;
    auto delta = end - start;
    auto clip = [&] (double p, double q) {
      if(p == 0) {
        return q >= 0;
      }
      auto ratio = q / p;
      if(p < 0) {
        if(ratio > high) {
          return false;
        }
        low = std::max(low, ratio);
      } else {
        if(ratio < low) {
          return false;
        }
        high = std::min(high, ratio);
      }
      return true;
    };
    if(!clip(-delta.m_x, start.m_x - rect.get_left()) ||
        !clip(delta.m_x, rect.get_right() - start.m_x) ||
        !clip(-delta.m_y, start.m_y - rect.get_top()) ||
        !clip(delta.m_y, rect.get_bottom() - start.m_y)) {
      return std::nullopt;
    }
    return std::pair(low, high);
  }
  constexpr auto MINIMUM_SQUARE_SPACING = 2.0;
  constexpr auto MINIMUM_COLUMN_WIDTH = 1.0;

  struct Interval {
    double m_start;
    double m_end;
  };

  Interval get_along(const Rect& rect, bool is_x) {
    if(is_x) {
      return Interval(rect.get_left(), rect.get_right());
    }
    return Interval(rect.get_top(), rect.get_bottom());
  }

  Interval get_across(const Rect& rect, bool is_x) {
    return get_along(rect, !is_x);
  }

  double get_middle(Interval interval) {
    return (interval.m_start + interval.m_end) / 2;
  }

  Point make_point(bool is_x, double along, double across) {
    if(is_x) {
      return Point(along, across);
    }
    return Point(across, along);
  }

  Rect translate(const Rect& rect, Point delta) {
    return Rect(rect.m_x + delta.m_x, rect.m_y + delta.m_y, rect.m_width,
      rect.m_height);
  }

  Rect make_rect(bool is_x, Interval along, Interval across) {
    if(is_x) {
      return Rect(along.m_start, across.m_start, along.m_end - along.m_start,
        across.m_end - across.m_start);
    }
    return Rect(across.m_start, along.m_start, across.m_end - across.m_start,
      along.m_end - along.m_start);
  }

  bool is_touching(const Rect& left, const Rect& right) {
    return left.get_left() <= right.get_right() &&
      right.get_left() <= left.get_right() &&
      left.get_top() <= right.get_bottom() &&
      right.get_top() <= left.get_bottom();
  }

  bool is_covering(const Rect& outer, const Rect& inner) {
    return outer.get_left() <= inner.get_left() &&
      outer.get_right() >= inner.get_right() &&
      outer.get_top() <= inner.get_top() &&
      outer.get_bottom() >= inner.get_bottom();
  }

  double round_half_up(double value) {
    return std::floor(value + 0.5);
  }

  bool is_whole(double value) {
    return std::abs(value - std::round(value)) <= TOLERANCE;
  }

  QColor to_qcolor(Color color) {
    return QColor::fromRgbF(static_cast<float>(color.m_red),
      static_cast<float>(color.m_green), static_cast<float>(color.m_blue),
      static_cast<float>(color.m_alpha));
  }

  double find_closest(const std::vector<double>& values, double value) {
    auto i = std::lower_bound(values.begin(), values.end(), value);
    if(i == values.end()) {
      return values.back();
    } else if(i == values.begin()) {
      return *i;
    }
    auto previous = *std::prev(i);
    if(value - previous <= *i - value) {
      return previous;
    }
    return *i;
  }

  enum class Cardinal : unsigned char {
    NW,
    N,
    NE,
    E,
    SE,
    S,
    SW,
    W
  };

  struct Measurement {
    Rect m_bounds;
    Cardinal m_start;
    Cardinal m_direction;
    double m_length;
    std::optional<Cardinal> m_projection;
    double m_projection_length = 0;
  };

  Point get_point(const Rect& bounds, Cardinal cardinal) {
    auto center = bounds.get_center();
    switch(cardinal) {
      case Cardinal::NW:
        return bounds.get_top_left();
      case Cardinal::N:
        return Point(center.m_x, bounds.get_top());
      case Cardinal::NE:
        return Point(bounds.get_right(), bounds.get_top());
      case Cardinal::E:
        return Point(bounds.get_right(), center.m_y);
      case Cardinal::SE:
        return Point(bounds.get_right(), bounds.get_bottom());
      case Cardinal::S:
        return Point(center.m_x, bounds.get_bottom());
      case Cardinal::SW:
        return Point(bounds.get_left(), bounds.get_bottom());
      default:
        return Point(bounds.get_left(), center.m_y);
    }
  }

  Point get_direction(Cardinal cardinal) {
    if(cardinal == Cardinal::N) {
      return Point(0, -1);
    } else if(cardinal == Cardinal::E) {
      return Point(1, 0);
    } else if(cardinal == Cardinal::S) {
      return Point(0, 1);
    }
    return Point(-1, 0);
  }

  LabelSide get_side(const Measurement& measurement) {
    auto start = measurement.m_start;
    if(measurement.m_direction == Cardinal::N ||
        measurement.m_direction == Cardinal::S) {
      if(start == Cardinal::NE || start == Cardinal::SE) {
        return LabelSide::TRAILING;
      }
      return LabelSide::LEADING;
    }
    if(start == Cardinal::SW || start == Cardinal::SE) {
      return LabelSide::TRAILING;
    }
    return LabelSide::LEADING;
  }

  bool contains(const Rect& outer, const Rect& inner) {
    return inner.get_left() >= outer.get_left() &&
      inner.get_right() <= outer.get_right() &&
      inner.get_top() >= outer.get_top() &&
      inner.get_bottom() <= outer.get_bottom();
  }

  std::vector<Measurement> measure_inner(const Rect& inner, const Rect& outer) {
    if(inner == outer) {
      return {};
    }
    return {
      Measurement(inner, Cardinal::N, Cardinal::N,
        inner.get_top() - outer.get_top()),
      Measurement(inner, Cardinal::E, Cardinal::E,
        outer.get_right() - inner.get_right()),
      Measurement(inner, Cardinal::S, Cardinal::S,
        outer.get_bottom() - inner.get_bottom()),
      Measurement(inner, Cardinal::W, Cardinal::W,
        inner.get_left() - outer.get_left())};
  }

  std::vector<Measurement> measure_corners(
      const Rect& selection, const Rect& target) {
    auto measurements = std::vector<Measurement>();
    auto all = unite(selection, target);
    auto corners = std::vector<Point>();
    for(auto& rect : {selection, target}) {
      for(auto cardinal : {Cardinal::NW, Cardinal::NE, Cardinal::SE,
          Cardinal::SW}) {
        corners.push_back(get_point(rect, cardinal));
      }
    }
    for(auto cardinal : {Cardinal::NW, Cardinal::NE, Cardinal::SE,
        Cardinal::SW}) {
      auto corner = get_point(all, cardinal);
      if(std::find(corners.begin(), corners.end(), corner) != corners.end()) {
        continue;
      }
      auto is_upper = selection.get_top() < target.get_top();
      auto& upper = is_upper ? selection : target;
      auto& lower = is_upper ? target : selection;
      auto is_deeper = selection.get_bottom() > target.get_bottom();
      auto& deeper = is_deeper ? selection : target;
      auto& shallower = is_deeper ? target : selection;
      if(cardinal == Cardinal::NW) {
        measurements.push_back(Measurement(upper, cardinal, Cardinal::W,
          upper.get_left() - corner.m_x));
        measurements.push_back(Measurement(lower, cardinal, Cardinal::N,
          lower.get_top() - corner.m_y));
      } else if(cardinal == Cardinal::NE) {
        measurements.push_back(Measurement(upper, cardinal, Cardinal::E,
          corner.m_x - upper.get_right()));
        measurements.push_back(Measurement(lower, cardinal, Cardinal::N,
          lower.get_top() - corner.m_y));
      } else if(cardinal == Cardinal::SE) {
        measurements.push_back(Measurement(deeper, cardinal, Cardinal::E,
          corner.m_x - deeper.get_right()));
        measurements.push_back(Measurement(shallower, cardinal, Cardinal::S,
          corner.m_y - shallower.get_bottom()));
      } else {
        measurements.push_back(Measurement(deeper, cardinal, Cardinal::W,
          deeper.get_left() - corner.m_x));
        measurements.push_back(Measurement(shallower, cardinal, Cardinal::S,
          corner.m_y - shallower.get_bottom()));
      }
    }
    return measurements;
  }

  Measurement measure_across(
      const Rect& selection, const Rect& target, bool is_vertical) {
    auto along = [&] (const Rect& rect) {
      return is_vertical ? get_along(rect, false) : get_along(rect, true);
    };
    auto across = [&] (const Rect& rect) {
      return is_vertical ? get_along(rect, true) : get_along(rect, false);
    };
    auto before = is_vertical ? Cardinal::N : Cardinal::W;
    auto after = is_vertical ? Cardinal::S : Cardinal::E;
    auto measurement = Measurement(selection, before, before, 0);
    auto from = along(selection);
    auto to = along(target);
    if(is_vertical ? from.m_end <= to.m_start : from.m_end < to.m_start) {
      measurement.m_direction = after;
      measurement.m_length = to.m_start - from.m_end;
    } else {
      measurement.m_length = from.m_start - to.m_end;
    }
    auto from_across = across(selection);
    auto to_across = across(target);
    auto from_center = get_middle(from_across);
    auto to_center = get_middle(to_across);
    if(from_center >= to_across.m_start && from_center <= to_across.m_end) {
      measurement.m_start = measurement.m_direction;
    } else if(to_center >= from_across.m_start &&
        to_center <= from_across.m_end) {
      measurement.m_bounds = target;
      measurement.m_direction =
        measurement.m_direction == before ? after : before;
      measurement.m_start = measurement.m_direction;
    } else {
      auto is_lower = to_across.m_start < from_across.m_start;
      if(is_vertical) {
        if(measurement.m_direction == Cardinal::N) {
          measurement.m_start = is_lower ? Cardinal::NW : Cardinal::NE;
        } else {
          measurement.m_start = is_lower ? Cardinal::SW : Cardinal::SE;
        }
      } else if(measurement.m_direction == Cardinal::W) {
        measurement.m_start = is_lower ? Cardinal::NW : Cardinal::SW;
      } else {
        measurement.m_start = is_lower ? Cardinal::NE : Cardinal::SE;
      }
    }
    return measurement;
  }

  std::vector<Measurement> measure_apart(
      const Rect& selection, const Rect& target) {
    auto center = selection.get_center();
    auto horizontal = Measurement(selection, Cardinal::W, Cardinal::W,
      selection.get_left() - target.get_right());
    if(selection.get_right() < target.get_left()) {
      horizontal.m_start = Cardinal::E;
      horizontal.m_direction = Cardinal::E;
      horizontal.m_length = target.get_left() - selection.get_right();
    }
    auto vertical = Measurement(selection, Cardinal::S, Cardinal::S,
      target.get_top() - selection.get_bottom());
    if(target.get_bottom() < selection.get_top()) {
      vertical.m_start = Cardinal::N;
      vertical.m_direction = Cardinal::N;
      vertical.m_length = selection.get_top() - target.get_bottom();
    }
    horizontal.m_projection = vertical.m_direction;
    horizontal.m_projection_length =
      vertical.m_length + (center.m_y - selection.get_top());
    vertical.m_projection = horizontal.m_direction;
    vertical.m_projection_length =
      horizontal.m_length + (center.m_x - selection.get_left());
    return {horizontal, vertical};
  }

  std::vector<Measurement> measure_selection(
      const Rect& selection, const Rect& target) {
    auto is_overlapping_x =
      std::max(selection.get_left(), target.get_left()) <=
        std::min(selection.get_right(), target.get_right());
    auto is_overlapping_y =
      std::max(selection.get_top(), target.get_top()) <=
        std::min(selection.get_bottom(), target.get_bottom());
    if(contains(selection, target)) {
      return measure_inner(target, selection);
    } else if(contains(target, selection)) {
      return measure_inner(selection, target);
    } else if(selection.get_left() < target.get_right() &&
        selection.get_right() > target.get_left() &&
        selection.get_top() < target.get_bottom() &&
        selection.get_bottom() > target.get_top()) {
      return measure_corners(selection, target);
    } else if(is_overlapping_x) {
      return {measure_across(selection, target, true)};
    } else if(is_overlapping_y) {
      return {measure_across(selection, target, false)};
    }
    return measure_apart(selection, target);
  }
}

double GuideDistance::get_length() const {
  return distance(m_start, m_end);
}

SmartGuides::SmartGuides(const ToolContext& context)
  : m_context(&context),
    m_is_active(false),
    m_is_within(false),
    m_is_collected(false),
    m_is_grid_snapped(false),
    m_has_artboard_nodes(false),
    m_revision(0),
    m_zoom(0),
    m_square_size(0, 0),
    m_is_grid_shown(false),
    m_mark(0),
    m_label_scale(0) {}

const std::vector<GuideLine>& SmartGuides::get_lines() const {
  return m_lines;
}

const std::vector<GuideDistance>& SmartGuides::get_distances() const {
  return m_distances;
}

const std::vector<GuideSpacing>& SmartGuides::get_spacings() const {
  return m_spacings;
}

const std::vector<GuideLine>& SmartGuides::get_measured_lines() const {
  return m_measured_lines;
}

const std::vector<GuideLine>& SmartGuides::get_measured_edges() const {
  return m_measured_edges;
}

const std::vector<GuideDistance>&
    SmartGuides::get_measured_distances() const {
  return m_measured_distances;
}

const std::vector<Rect>& SmartGuides::get_measured_outlines() const {
  return m_measured_outlines;
}

void SmartGuides::begin(
    const NodeId& container, const std::vector<NodeId>& nodes) {
  if(m_is_active && !m_is_within && m_is_collected &&
      container == m_container &&
      nodes == m_nodes && m_included.empty() &&
      m_revision == m_context->get_revision()) {
    m_is_grid_snapped = false;
    clear_guides();
    return;
  }
  m_is_active = true;
  m_is_within = false;
  m_is_collected = false;
  m_is_grid_snapped = false;
  m_container = container;
  m_nodes = nodes;
  m_included.clear();
  clear_guides();
}

void SmartGuides::begin_within(const NodeId& node) {
  begin(node, {});
  m_is_within = true;
  m_is_collected = false;
}

void SmartGuides::include(const std::vector<NodeId>& nodes) {
  m_included.insert(m_included.end(), nodes.begin(), nodes.end());
  m_is_collected = false;
}

Point SmartGuides::snap_move(
    const Rect& bounds, Point delta, Qt::KeyboardModifiers modifiers) {
  clear_guides();
  auto is_forced = is_whole(bounds.m_x) && is_whole(bounds.m_y) &&
    is_whole(bounds.m_width) && is_whole(bounds.m_height);
  auto pixel = Suppress::NONE;
  auto round = [&] (Point value) {
    if(m_is_within) {
      return value;
    }
    if(is_forced || (pixel != Suppress::X && pixel != Suppress::ALL)) {
      value.m_x = round_half_up(value.m_x);
    }
    if(is_forced || (pixel != Suppress::Y && pixel != Suppress::ALL)) {
      value.m_y = round_half_up(value.m_y);
    }
    return value;
  };
  if(!m_is_active || modifiers.testFlag(Qt::ControlModifier)) {
    return round(delta);
  }
  prepare();
  auto suppress_snapped = [] (const Snap& snap, Suppress suppress) {
    auto is_x = snap.m_x.m_is_snapped || suppress == Suppress::ALL ||
      suppress == Suppress::X;
    auto is_y = snap.m_y.m_is_snapped || suppress == Suppress::ALL ||
      suppress == Suppress::Y;
    if(is_x && is_y) {
      return Suppress::ALL;
    } else if(is_x) {
      return Suppress::X;
    } else if(is_y) {
      return Suppress::Y;
    }
    return Suppress::NONE;
  };
  auto exact = [] (const Snap& snap, std::optional<double>& x,
      std::optional<double>& y) {
    if(snap.m_x.m_is_snapped) {
      x = 0;
    }
    if(snap.m_y.m_is_snapped) {
      y = 0;
    }
  };
  auto apply = [] (const Snap& snap, Point& value, Rect& rect) {
    value.m_x += snap.m_x.m_delta;
    value.m_y += snap.m_y.m_delta;
    rect.m_x += snap.m_x.m_delta;
    rect.m_y += snap.m_y.m_delta;
  };
  auto moving = translate(bounds, delta);
  auto guides = Suppress::NONE;
  auto grid = Suppress::NONE;
  auto spacing = Suppress::NONE;
  auto objects = Suppress::NONE;
  if(m_has_artboard_nodes && m_context->get_zoom() <= CENTER_ZOOM) {
    objects = Suppress::CENTER;
  }
  auto object_x = std::optional<double>();
  auto object_y = std::optional<double>();
  auto spacing_x = std::optional<double>();
  auto spacing_y = std::optional<double>();
  if(modifiers.testFlag(Qt::ShiftModifier)) {
    if(delta.m_x == 0) {
      guides = grid = spacing = Suppress::X;
      object_x = 0;
    } else if(delta.m_y == 0) {
      guides = grid = spacing = Suppress::Y;
      object_y = 0;
    }
  }
  if(m_artboard) {
    auto artboard = *m_artboard;
    auto snap = snap_objects(moving, false, [&] (std::size_t target) {
      return target == artboard;
    }, Suppress::NONE, object_x, object_y);
    if(snap.m_x.m_is_snapped || snap.m_y.m_is_snapped) {
      apply(snap, delta, moving);
      guides = suppress_snapped(snap, guides);
      grid = suppress_snapped(snap, grid);
      if(is_grid_snapping() || is_guide_snapping()) {
        pixel = suppress_snapped(snap, pixel);
      }
    }
  }
  if(auto snap = snap_guides(moving, false, guides);
      snap.m_x.m_is_snapped || snap.m_y.m_is_snapped) {
    apply(snap, delta, moving);
    grid = suppress_snapped(snap, grid);
    pixel = suppress_snapped(snap, pixel);
    exact(snap, object_x, object_y);
    exact(snap, spacing_x, spacing_y);
  }
  if(auto snap = snap_grid(moving, false, grid);
      snap.m_x.m_is_snapped || snap.m_y.m_is_snapped) {
    apply(snap, delta, moving);
    pixel = suppress_snapped(snap, pixel);
    exact(snap, object_x, object_y);
    exact(snap, spacing_x, spacing_y);
  }
  if(spacing != Suppress::ALL && spacing != Suppress::X) {
    m_x_spacing = snap_spacing(true, moving, spacing_x);
  }
  if(spacing != Suppress::ALL && spacing != Suppress::Y) {
    m_y_spacing = snap_spacing(false, moving, spacing_y);
  }
  auto distributed = Snap();
  if(!m_x_spacing.empty()) {
    distributed.m_x.m_is_snapped = true;
    distributed.m_x.m_delta = m_x_spacing.front().m_delta;
  }
  if(!m_y_spacing.empty()) {
    distributed.m_y.m_is_snapped = true;
    distributed.m_y.m_delta = m_y_spacing.front().m_delta;
  }
  if(distributed.m_x.m_is_snapped || distributed.m_y.m_is_snapped) {
    apply(distributed, delta, moving);
    pixel = suppress_snapped(distributed, pixel);
    exact(distributed, object_x, object_y);
  }
  m_snap = snap_objects(moving, false, [&] (std::size_t target) {
    return is_on_screen(target);
  }, objects, object_x, object_y);
  if(m_snap.m_x.m_is_snapped || m_snap.m_y.m_is_snapped) {
    auto unused = moving;
    apply(m_snap, delta, unused);
    pixel = suppress_snapped(m_snap, pixel);
  }
  delta = round(delta);
  show(translate(bounds, delta), false);
  return delta;
}

Point SmartGuides::snap_point(
    Point point, SnapAxes axes, Qt::KeyboardModifiers modifiers) {
  clear_guides();
  m_is_grid_snapped = false;
  if(!m_is_active || modifiers.testFlag(Qt::ControlModifier) ||
      axes == SnapAxes::NONE) {
    return point;
  }
  prepare();
  auto suppress = Suppress::NONE;
  if(axes == SnapAxes::HORIZONTAL) {
    suppress = Suppress::Y;
  } else if(axes == SnapAxes::VERTICAL) {
    suppress = Suppress::X;
  }
  m_snap = snap_aligned(point, suppress, std::nullopt);
  m_is_grid_snapped = m_snap.m_x.m_is_grid || m_snap.m_y.m_is_grid;
  auto snapped =
    Point(point.m_x + m_snap.m_x.m_delta, point.m_y + m_snap.m_y.m_delta);
  if(m_snap.m_x.m_is_snapped) {
    snapped.m_x = m_snap.m_x.m_target;
  }
  if(m_snap.m_y.m_is_snapped) {
    snapped.m_y = m_snap.m_y.m_target;
  }
  show(Rect(snapped.m_x, snapped.m_y, 0, 0), true);
  return snapped;
}

LineEnds SmartGuides::snap_line(Point start, Point end, bool is_angle_kept,
    bool is_mirrored, Qt::KeyboardModifiers modifiers) {
  clear_guides();
  m_is_grid_snapped = false;
  if(!m_is_active || modifiers.testFlag(Qt::ControlModifier)) {
    return LineEnds(start, end);
  }
  prepare();
  auto end_snap = Snap();
  auto end_offset = find_line_offset(end, start, is_angle_kept, end_snap);
  auto start_snap = Snap();
  auto start_offset = std::optional<Point>();
  if(is_mirrored) {
    start_offset = find_line_offset(start, end, is_angle_kept, start_snap);
  }
  auto is_end = static_cast<bool>(end_offset);
  if(end_offset && start_offset) {
    is_end = dot(*end_offset, *end_offset) <=
      dot(*start_offset, *start_offset);
  } else if(!end_offset && !start_offset) {
    return LineEnds(start, end);
  }
  auto ends = LineEnds(start, end);
  if(is_end) {
    ends.m_end = end + *end_offset;
    if(is_mirrored) {
      ends.m_start = start - *end_offset;
    }
    m_snap = end_snap;
    m_line_end = ends.m_end;
  } else {
    ends.m_start = start + *start_offset;
    ends.m_end = end - *start_offset;
    m_snap = start_snap;
    m_line_end = ends.m_start;
  }
  m_is_grid_snapped = m_snap.m_x.m_is_grid || m_snap.m_y.m_is_grid;
  auto rect = Rect(std::min(ends.m_start.m_x, ends.m_end.m_x),
    std::min(ends.m_start.m_y, ends.m_end.m_y),
    std::abs(ends.m_end.m_x - ends.m_start.m_x),
    std::abs(ends.m_end.m_y - ends.m_start.m_y));
  show(rect, false);
  return ends;
}

Rect SmartGuides::snap_box(const Rect& box, SnapSide horizontal,
    SnapSide vertical, const std::optional<Size>& aspect,
    Qt::KeyboardModifiers modifiers) {
  clear_guides();
  m_is_grid_snapped = false;
  if(!m_is_active || modifiers.testFlag(Qt::ControlModifier)) {
    return box;
  }
  prepare();
  auto first = snap_aligned(box.get_top_left(), Suppress::NONE, std::nullopt);
  auto last =
    snap_aligned(box.get_bottom_right(), Suppress::NONE, std::nullopt);
  struct Choice {
    Side m_side;
    double m_delta;
    AxisSnap m_axis;
  };
  auto choose = [&] (bool is_x) -> std::optional<Choice> {
    auto& start = is_x ? first.m_x : first.m_y;
    auto& end = is_x ? last.m_x : last.m_y;
    auto side = is_x ? horizontal : vertical;
    auto is_allowed = !aspect ||
      (is_x ? aspect->m_width != 0 : aspect->m_height != 0);
    auto is_start = start.m_is_snapped && is_allowed &&
      side != SnapSide::NONE && side != SnapSide::END;
    auto is_end = end.m_is_snapped && is_allowed &&
      side != SnapSide::NONE && side != SnapSide::START;
    if(is_start && (!is_end ||
        std::abs(start.m_delta) < std::abs(end.m_delta))) {
      return Choice(Side::START, start.m_delta, start);
    } else if(is_end) {
      return Choice(Side::END, end.m_delta, end);
    }
    return std::nullopt;
  };
  auto x = choose(true);
  auto y = choose(false);
  if(aspect) {
    if(is_grid_snapping()) {
      if(vertical == SnapSide::CENTER) {
        y = std::nullopt;
      } else if(horizontal == SnapSide::CENTER) {
        x = std::nullopt;
      } else if(box.m_width >= box.m_height) {
        y = std::nullopt;
      } else {
        x = std::nullopt;
      }
    } else if(y && (!x || std::abs(x->m_delta) >= std::abs(y->m_delta))) {
      x = std::nullopt;
    } else {
      y = std::nullopt;
    }
  }
  if(!x && !y) {
    return box;
  }
  auto left = box.get_left();
  auto top = box.get_top();
  auto right = box.get_right();
  auto bottom = box.get_bottom();
  auto is_centered_x = horizontal == SnapSide::CENTER;
  auto is_centered_y = vertical == SnapSide::CENTER;
  if(x) {
    if(x->m_side == Side::START) {
      left += x->m_delta;
      if(is_centered_x) {
        right -= x->m_delta;
      }
    } else {
      right += x->m_delta;
      if(is_centered_x) {
        left -= x->m_delta;
      }
    }
  }
  if(y) {
    if(y->m_side == Side::START) {
      top += y->m_delta;
      if(is_centered_y) {
        bottom -= y->m_delta;
      }
    } else {
      bottom += y->m_delta;
      if(is_centered_y) {
        top -= y->m_delta;
      }
    }
  }
  if(aspect && x) {
    auto height = 0.0;
    if(aspect->m_width != 0) {
      height = (right - left) * aspect->m_height / aspect->m_width;
    }
    if(is_centered_y) {
      top = (top + bottom - height) / 2;
      bottom = top + height;
    } else if(vertical == SnapSide::START) {
      top = bottom - height;
    } else {
      bottom = top + height;
    }
  } else if(aspect && y) {
    auto width = 0.0;
    if(aspect->m_height != 0) {
      width = (bottom - top) * aspect->m_width / aspect->m_height;
    }
    if(is_centered_x) {
      left = (left + right - width) / 2;
      right = left + width;
    } else if(horizontal == SnapSide::START) {
      left = right - width;
    } else {
      right = left + width;
    }
  }
  if(x) {
    m_snap.m_x = x->m_axis;
    for(auto& alignment : m_snap.m_x.m_alignments) {
      alignment.m_side = x->m_side;
    }
  }
  if(y) {
    m_snap.m_y = y->m_axis;
    for(auto& alignment : m_snap.m_y.m_alignments) {
      alignment.m_side = y->m_side;
    }
  }
  m_is_grid_snapped = m_snap.m_x.m_is_grid || m_snap.m_y.m_is_grid;
  auto snapped = Rect(left, top, right - left, bottom - top);
  show(snapped, false);
  return snapped;
}

void SmartGuides::place(const Rect& bounds) {
  if(!m_is_active || m_line_end) {
    return;
  }
  show(bounds, false);
}

void SmartGuides::show_alignment(const Rect& bounds) {
  clear_guides();
  if(!m_is_active) {
    return;
  }
  prepare();
  auto initial = -ALIGNMENT_DISTANCE * m_context->get_zoom();
  m_snap = snap_objects(bounds, false, [&] (std::size_t target) {
    return is_on_screen(target);
  }, Suppress::NONE, initial, initial);
  show(bounds, false);
}

bool SmartGuides::is_grid_snapped() const {
  return m_is_grid_snapped;
}

void SmartGuides::end() {
  m_is_active = false;
  m_is_collected = false;
  m_is_grid_snapped = false;
  m_has_artboard_nodes = false;
  m_nodes.clear();
  m_included.clear();
  m_targets.clear();
  m_objects.clear();
  m_artboard = std::nullopt;
  m_x_entries.clear();
  m_y_entries.clear();
  m_x_guides.clear();
  m_y_guides.clear();
  m_columns = std::nullopt;
  m_square_frame = std::nullopt;
  m_viewport = std::nullopt;
  m_on_screen.clear();
  m_row_index = RowIndex();
  m_column_index = RowIndex();
  m_marks.clear();
  clear_guides();
}

void SmartGuides::measure(const std::optional<Rect>& selection,
    const Rect& target, const std::vector<Rect>& outlines) {
  m_measured_lines.clear();
  m_measured_edges.clear();
  m_measured_distances.clear();
  m_measured_outlines.clear();
  if(!selection) {
    return;
  }
  m_measured_outlines = outlines;
  for(auto is_x : {true, false}) {
    auto from = get_along(*selection, is_x);
    auto to = get_along(target, is_x);
    auto from_across = get_across(*selection, is_x);
    auto to_across = get_across(target, is_x);
    auto shared = std::vector<double>();
    for(auto edge : {from.m_start, from.m_end}) {
      if((std::abs(edge - to.m_start) <= TOLERANCE ||
          std::abs(edge - to.m_end) <= TOLERANCE) &&
          std::none_of(shared.begin(), shared.end(), [&] (const auto& other) {
            return std::abs(other - edge) <= TOLERANCE;
          })) {
        shared.push_back(edge);
        m_measured_edges.push_back(GuideLine(make_point(is_x, edge,
          std::min(from_across.m_start, to_across.m_start)),
          make_point(is_x, edge,
            std::max(from_across.m_end, to_across.m_end))));
      }
    }
  }
  for(auto& measurement : measure_selection(*selection, target)) {
    if(!(measurement.m_length > TOLERANCE)) {
      continue;
    }
    auto start = get_point(measurement.m_bounds, measurement.m_start);
    auto end = start +
      get_direction(measurement.m_direction) * measurement.m_length;
    m_measured_distances.push_back(
      GuideDistance(start, end, get_side(measurement)));
    if(measurement.m_projection && measurement.m_projection_length > 0) {
      m_measured_lines.push_back(GuideLine(end, end +
        get_direction(*measurement.m_projection) *
          measurement.m_projection_length));
    }
  }
}

void SmartGuides::prepare() {
  if(!m_is_collected || m_zoom != m_context->get_zoom() ||
      !(m_grid_settings == m_context->get_grid_settings()) ||
      !(m_guide_settings == m_context->get_guide_settings())) {
    collect();
  }
  update_viewport();
}

void SmartGuides::collect() {
  m_is_collected = true;
  m_revision = m_context->get_revision();
  m_zoom = m_context->get_zoom();
  m_grid_settings = m_context->get_grid_settings();
  m_guide_settings = m_context->get_guide_settings();
  m_has_artboard_nodes = false;
  m_targets.clear();
  m_objects.clear();
  m_artboard = std::nullopt;
  m_x_entries.clear();
  m_y_entries.clear();
  m_x_guides.clear();
  m_y_guides.clear();
  m_columns = std::nullopt;
  m_square_frame = std::nullopt;
  m_viewport = std::nullopt;
  auto& document = m_context->get_document();
  auto& measurer = m_context->get_text_measurer();
  auto sort = [&] {
    auto order = [] (const auto& left, const auto& right) {
      return left.m_value < right.m_value;
    };
    std::stable_sort(m_x_entries.begin(), m_x_entries.end(), order);
    std::stable_sort(m_y_entries.begin(), m_y_entries.end(), order);
    std::sort(m_x_guides.begin(), m_x_guides.end());
    std::sort(m_y_guides.begin(), m_y_guides.end());
    index(true);
    index(false);
    m_marks.assign(m_targets.size(), 0);
  };
  if(m_is_within) {
    if(auto bounds = get_world_bounds(
        document, m_container, BoundsType::GEOMETRY, measurer)) {
      add_target(*bounds, false, false);
    }
    sort();
    return;
  }
  auto excluded = std::unordered_set<NodeId>();
  for(auto& id : m_nodes) {
    if(auto node = document.find(id); node && node->get_artboard()) {
      m_has_artboard_nodes = true;
    }
    auto current = id;
    while(auto node = document.find(current)) {
      if(!excluded.insert(current).second || node->m_parent.is_nil()) {
        break;
      }
      current = node->m_parent;
    }
  }
  auto container = document.find(m_container);
  auto& children =
    container ? container->m_children : document.get_canvas();
  for(auto& child : children) {
    if(excluded.contains(child)) {
      continue;
    }
    auto node = document.find(child);
    if(!node || !node->m_header.m_is_visible) {
      continue;
    }
    if(auto bounds = get_world_bounds(
        document, child, BoundsType::GEOMETRY, measurer)) {
      add_target(*bounds, static_cast<bool>(node->get_artboard()), true);
    }
  }
  for(auto& id : m_included) {
    auto node = document.find(id);
    if(!node || !node->m_header.m_is_visible) {
      continue;
    }
    if(auto bounds =
        get_world_bounds(document, id, BoundsType::GEOMETRY, measurer)) {
      add_target(*bounds, false, false);
    }
  }
  if(container) {
    if(auto artboard = find_artboard(document, m_container);
        !artboard.is_nil()) {
      add_artboard(artboard);
    }
  }
  sort();
}

void SmartGuides::add_target(
    const Rect& bounds, bool is_artboard, bool is_object) {
  auto index = m_targets.size();
  m_targets.push_back(Target(bounds, is_artboard, is_object));
  if(is_object) {
    m_objects.push_back(index);
  }
  for(auto is_x : {true, false}) {
    auto along = get_along(bounds, is_x);
    auto& entries = is_x ? m_x_entries : m_y_entries;
    entries.push_back(Entry(along.m_start, index, Side::START));
    entries.push_back(Entry(get_middle(along), index, Side::CENTER));
    entries.push_back(Entry(along.m_end, index, Side::END));
  }
}

void SmartGuides::add_artboard(const NodeId& id) {
  auto& document = m_context->get_document();
  auto& artboard = *document.get(id).get_artboard();
  auto& frame = artboard.m_frame;
  m_artboard = m_targets.size();
  add_target(frame, true, false);
  if(m_context->get_guide_settings().m_is_visible) {
    for(auto& guide : artboard.m_guides) {
      if(guide.m_orientation == Orientation::HORIZONTAL) {
        m_y_guides.push_back(frame.m_y + guide.m_position);
      } else {
        m_x_guides.push_back(frame.m_x + guide.m_position);
      }
    }
  }
  auto& settings = m_context->get_grid_settings();
  if(!is_grid_visible(settings)) {
    return;
  }
  auto grid = artboard.m_layout_grid.value_or(make_initial_grid(
    artboard, document.get_resources().m_grid_defaults));
  auto zoom = m_context->get_zoom();
  auto& margins = grid.m_margins;
  if(settings.m_is_layout_visible && grid.m_column_count > 0) {
    auto count = grid.m_column_count;
    auto room = frame.m_width - margins.m_left - margins.m_right -
      grid.m_gutter * (count - 1);
    auto shown = std::max(MINIMUM_COLUMN_WIDTH, room / count);
    auto height = frame.m_height - margins.m_top - margins.m_bottom;
    if(zoom >= 1 || std::min(shown, height) * zoom >= MINIMUM_COLUMN_WIDTH) {
      auto width = std::floor(room / count);
      auto right = frame.m_width - margins.m_left -
        (count * width + (count - 1) * grid.m_gutter);
      m_columns = LayoutColumns(frame, margins.m_left, width, grid.m_gutter,
        count, right, margins.m_top, margins.m_bottom);
    }
  }
  if(settings.m_is_square_visible && grid.m_square_size.m_width > 0 &&
      grid.m_square_size.m_height > 0 && (zoom >= 1 ||
        grid.m_square_size.m_width * zoom > MINIMUM_SQUARE_SPACING)) {
    m_square_frame = frame;
    m_square_size = grid.m_square_size;
  }
}

void SmartGuides::clear_guides() {
  m_line_end = std::nullopt;
  m_snap = Snap();
  m_x_spacing.clear();
  m_y_spacing.clear();
  m_lines.clear();
  m_distances.clear();
  m_spacings.clear();
}

void SmartGuides::update_viewport() const {
  auto size = m_context->get_size();
  auto inverse = invert(m_context->get_view());
  auto viewport = std::optional<Rect>();
  if(inverse && size.m_width > 0 && size.m_height > 0) {
    viewport = inverse->map(Rect(0, 0, size.m_width, size.m_height));
  }
  if(viewport == m_viewport && m_on_screen.size() == m_targets.size()) {
    return;
  }
  m_viewport = viewport;
  m_on_screen.assign(m_targets.size(), 1);
  if(!m_viewport) {
    return;
  }
  for(auto i = std::size_t(0); i != m_targets.size(); ++i) {
    auto& bounds = m_targets[i].m_bounds;
    m_on_screen[i] = is_touching(bounds, *m_viewport) &&
      !is_covering(bounds, *m_viewport);
  }
}

bool SmartGuides::is_on_screen(std::size_t target) const {
  return target < m_on_screen.size() && m_on_screen[target];
}

void SmartGuides::index(bool is_x) {
  auto& rows = is_x ? m_row_index : m_column_index;
  rows.m_bins.clear();
  rows.m_wide.clear();
  if(m_objects.empty()) {
    return;
  }
  auto start = get_across(m_targets[m_objects.front()].m_bounds, is_x).m_start;
  auto end = start;
  for(auto object : m_objects) {
    auto across = get_across(m_targets[object].m_bounds, is_x);
    start = std::min(start, across.m_start);
    end = std::max(end, across.m_end);
  }
  auto count = std::clamp(
    m_objects.size() / OBJECTS_PER_BIN, std::size_t(1), MAXIMUM_BINS);
  rows.m_origin = start;
  rows.m_bin_width = (end - start) / static_cast<double>(count);
  if(!(rows.m_bin_width > 0)) {
    rows.m_bin_width = 1;
    count = 1;
  }
  rows.m_bins.resize(count);
  auto wide = std::max(MINIMUM_WIDE_BINS, count / 8);
  auto get_bin = [&] (double value) {
    auto bin = std::floor((value - rows.m_origin) / rows.m_bin_width);
    return static_cast<std::size_t>(
      std::clamp(bin, 0.0, static_cast<double>(count - 1)));
  };
  for(auto object : m_objects) {
    auto across = get_across(m_targets[object].m_bounds, is_x);
    auto first = get_bin(across.m_start);
    auto last = get_bin(across.m_end);
    if(last - first + 1 > wide) {
      rows.m_wide.push_back(object);
      continue;
    }
    for(auto bin = first; bin <= last; ++bin) {
      rows.m_bins[bin].push_back(object);
    }
  }
}

std::vector<std::size_t> SmartGuides::find_row(
    bool is_x, double start, double end) const {
  auto& rows = is_x ? m_row_index : m_column_index;
  auto row = std::vector<std::size_t>();
  if(rows.m_bins.empty()) {
    return row;
  }
  ++m_mark;
  auto add = [&] (std::size_t object) {
    if(m_marks[object] == m_mark) {
      return;
    }
    m_marks[object] = m_mark;
    auto across = get_across(m_targets[object].m_bounds, is_x);
    if(across.m_start <= end && across.m_end >= start) {
      row.push_back(object);
    }
  };
  auto count = static_cast<double>(rows.m_bins.size());
  auto first = std::floor((start - rows.m_origin) / rows.m_bin_width);
  auto last = std::floor((end - rows.m_origin) / rows.m_bin_width);
  if(last >= 0 && first < count) {
    auto bin = static_cast<std::size_t>(std::max(first, 0.0));
    auto bound = static_cast<std::size_t>(std::min(last, count - 1));
    for(; bin <= bound; ++bin) {
      for(auto object : rows.m_bins[bin]) {
        add(object);
      }
    }
  }
  for(auto object : rows.m_wide) {
    add(object);
  }
  return row;
}

bool SmartGuides::is_guide_snapping() const {
  return m_artboard && (!m_x_guides.empty() || !m_y_guides.empty());
}

bool SmartGuides::is_grid_snapping() const {
  return is_grid_visible(m_context->get_grid_settings());
}

SmartGuides::Snap SmartGuides::snap_objects(const Rect& moving,
    bool is_point, const std::function<bool (std::size_t)>& filter,
    Suppress suppress, std::optional<double> initial_x,
    std::optional<double> initial_y) const {
  auto snap = Snap();
  auto zoom = m_context->get_zoom();
  if(suppress == Suppress::ALL || !(zoom > 0)) {
    return snap;
  }
  auto is_center = suppress != Suppress::CENTER;
  for(auto is_x : {true, false}) {
    if((is_x && suppress == Suppress::X) ||
        (!is_x && suppress == Suppress::Y)) {
      continue;
    }
    auto& entries = is_x ? m_x_entries : m_y_entries;
    auto& axis = is_x ? snap.m_x : snap.m_y;
    auto best = is_x ? initial_x : initial_y;
    auto delta = 0.0;
    auto radius = std::max(THRESHOLD, best ? std::abs(*best) : 0.0) / zoom +
      TOLERANCE;
    auto along = get_along(moving, is_x);
    auto features = std::vector<std::pair<std::optional<Side>, double>>();
    if(is_point) {
      features.emplace_back(std::nullopt, along.m_start);
    } else {
      features.emplace_back(Side::START, along.m_start);
      if(is_center) {
        features.emplace_back(Side::CENTER, get_middle(along));
      }
      features.emplace_back(Side::END, along.m_end);
    }
    for(auto& [side, value] : features) {
      auto i = std::lower_bound(entries.begin(), entries.end(),
        value - radius, [] (const auto& entry, auto bound) {
          return entry.m_value < bound;
        });
      for(; i != entries.end() && i->m_value <= value + radius; ++i) {
        if((!is_center && i->m_side == Side::CENTER) ||
            !filter(i->m_target)) {
          continue;
        }
        auto offset = (i->m_value - value) * zoom;
        auto alignment = Alignment(i->m_target, side, i->m_side, i->m_value);
        if(!best) {
          if(std::abs(offset) < THRESHOLD) {
            best = offset;
            delta = i->m_value - value;
            axis.m_target = i->m_value;
            axis.m_alignments.assign(1, alignment);
          }
        } else if(std::abs(offset) < std::abs(*best) - SCREEN_TOLERANCE) {
          best = offset;
          delta = i->m_value - value;
          axis.m_target = i->m_value;
          axis.m_alignments.assign(1, alignment);
        } else if(std::abs(offset - *best) <= SCREEN_TOLERANCE) {
          if(axis.m_alignments.empty()) {
            delta = i->m_value - value;
            axis.m_target = i->m_value;
          }
          axis.m_alignments.push_back(alignment);
        }
      }
    }
    if(!axis.m_alignments.empty()) {
      axis.m_is_snapped = true;
      axis.m_delta = delta;
    }
  }
  return snap;
}

SmartGuides::Snap SmartGuides::snap_guides(
    const Rect& moving, bool is_point, Suppress suppress) const {
  auto snap = Snap();
  auto zoom = m_context->get_zoom();
  if(!is_guide_snapping() || suppress == Suppress::ALL || !(zoom > 0)) {
    return snap;
  }
  auto threshold = GUIDE_THRESHOLD / zoom + TOLERANCE;
  for(auto is_x : {true, false}) {
    auto& guides = is_x ? m_x_guides : m_y_guides;
    if(guides.empty() || (is_x && suppress == Suppress::X) ||
        (!is_x && suppress == Suppress::Y)) {
      continue;
    }
    auto along = get_along(moving, is_x);
    auto offset = find_closest(guides, along.m_start) - along.m_start;
    if(!is_point) {
      auto end = find_closest(guides, along.m_end) - along.m_end;
      if(std::abs(end) < std::abs(offset)) {
        offset = end;
      }
    }
    if(std::abs(offset) <= threshold) {
      auto& axis = is_x ? snap.m_x : snap.m_y;
      axis.m_is_snapped = true;
      axis.m_delta = offset;
      axis.m_target = find_closest(guides, along.m_start);
    }
  }
  return snap;
}

SmartGuides::Snap SmartGuides::snap_grid(
    const Rect& moving, bool is_point, Suppress suppress) const {
  auto snap = Snap();
  auto zoom = m_context->get_zoom();
  if(!is_grid_snapping() || suppress == Suppress::ALL || !(zoom > 0)) {
    return snap;
  }
  auto threshold = GUIDE_THRESHOLD / zoom + TOLERANCE;
  auto snap_axes = [&] (auto snap_coordinate, const Rect& frame) {
    auto result = Snap();
    for(auto is_x : {true, false}) {
      if((is_x && suppress == Suppress::X) ||
          (!is_x && suppress == Suppress::Y)) {
        continue;
      }
      auto along = get_along(moving, is_x);
      auto origin = is_x ? frame.m_x : frame.m_y;
      auto start = along.m_start - origin;
      auto offset = snap_coordinate(is_x, start) - start;
      if(!is_point) {
        auto end = along.m_end - origin;
        auto end_offset = snap_coordinate(is_x, end) - end;
        if(std::abs(end_offset) < std::abs(offset)) {
          offset = end_offset;
        }
      }
      if(std::abs(offset) <= threshold) {
        auto& axis = is_x ? result.m_x : result.m_y;
        axis.m_is_snapped = true;
        axis.m_is_grid = true;
        axis.m_delta = offset;
        axis.m_target = origin + snap_coordinate(is_x, start);
      }
    }
    return result;
  };
  if(m_columns) {
    auto& columns = *m_columns;
    snap = snap_axes([&] (bool is_x, double value) {
      auto& frame = columns.m_frame;
      if(!is_x) {
        auto bottom = frame.m_height - columns.m_bottom;
        if(std::abs(value - columns.m_top) <= std::abs(value - bottom)) {
          return columns.m_top;
        }
        return bottom;
      }
      if(value <= columns.m_left) {
        return columns.m_left;
      } else if(value >= frame.m_width - columns.m_right) {
        return frame.m_width - columns.m_right;
      }
      auto step = columns.m_width + columns.m_gutter;
      auto start = std::floor((value - columns.m_left) / step) * step +
        columns.m_left;
      if(value < start + columns.m_width / 2) {
        return start;
      } else if(value <= start + columns.m_width + columns.m_gutter / 2) {
        return start + columns.m_width;
      }
      return start + step;
    }, columns.m_frame);
    if(snap.m_x.m_is_snapped || snap.m_y.m_is_snapped) {
      return snap;
    }
  }
  if(m_square_frame) {
    snap = snap_axes([&] (bool is_x, double value) {
      auto spacing = is_x ? m_square_size.m_height : m_square_size.m_width;
      return round_half_up(value / spacing) * spacing;
    }, *m_square_frame);
  }
  return snap;
}

std::vector<SmartGuides::SpacingMatch> SmartGuides::snap_spacing(bool is_x,
    const Rect& moving, std::optional<double> initial) const {
  auto zoom = m_context->get_zoom();
  if(!(zoom > 0)) {
    return {};
  }
  auto along = get_along(moving, is_x);
  auto across = get_across(moving, is_x);
  auto row = std::vector<Rect>();
  for(auto index : find_row(is_x, across.m_start, across.m_end)) {
    if(!is_on_screen(index)) {
      continue;
    }
    auto& bounds = m_targets[index].m_bounds;
    auto extent = get_along(bounds, is_x);
    if(extent.m_start > along.m_end || extent.m_end < along.m_start) {
      row.push_back(bounds);
    }
  }
  std::sort(row.begin(), row.end(), [&] (const auto& left, const auto& right) {
    auto first = get_along(left, is_x).m_start;
    auto second = get_along(right, is_x).m_start;
    if(first != second) {
      return first < second;
    }
    return get_across(left, is_x).m_start < get_across(right, is_x).m_start;
  });
  auto last_before = -1;
  auto first_after = static_cast<int>(row.size());
  for(auto i = 0; i != static_cast<int>(row.size()); ++i) {
    auto extent = get_along(row[i], is_x);
    if(extent.m_end < along.m_start) {
      last_before = i;
    } else if(extent.m_start > along.m_end) {
      first_after = i;
      break;
    }
  }
  struct SideMatch {
    double m_delta;
    std::vector<Gap> m_gaps;
  };
  auto tolerance = THRESHOLD / zoom;
  auto check = [&] (int first, int last, double gap,
      std::optional<double> best) -> std::optional<SideMatch> {
    if(first >= last) {
      return std::nullopt;
    }
    auto offset = best.value_or(tolerance);
    auto gaps = std::vector<Gap>();
    for(auto i = first; i < last; ++i) {
      auto& left = row[i];
      auto& right = row[i + 1];
      auto space = get_along(right, is_x).m_start - get_along(left, is_x).m_end;
      if(space <= 0) {
        continue;
      }
      auto difference = space - gap;
      if(std::abs(difference) < std::abs(offset) - TOLERANCE) {
        gaps.assign(1, Gap(left, right));
        offset = difference;
      } else if(std::abs(difference - offset) <= TOLERANCE) {
        gaps.push_back(Gap(left, right));
      }
    }
    if(gaps.empty() || std::abs(offset - tolerance) <= TOLERANCE) {
      return std::nullopt;
    }
    return SideMatch(offset, std::move(gaps));
  };
  auto before = std::optional<SideMatch>();
  auto before_gap = 0.0;
  if(last_before > 0) {
    before_gap = along.m_start - get_along(row[last_before], is_x).m_end;
    before = check(0, last_before, before_gap, initial);
  }
  auto after = std::optional<SideMatch>();
  auto after_gap = 0.0;
  if(first_after < static_cast<int>(row.size()) - 1) {
    after_gap = get_along(row[first_after], is_x).m_start - along.m_end;
    auto best = initial;
    if(before) {
      best = -before->m_delta;
    }
    after = check(first_after, static_cast<int>(row.size()) - 1, after_gap,
      best);
  }
  auto matches = std::vector<SpacingMatch>();
  if(before && (!after ||
      std::abs(after->m_delta + before->m_delta) <= TOLERANCE)) {
    matches.push_back(SpacingMatch(row[last_before], true,
      before_gap + before->m_delta, before->m_delta,
      std::move(before->m_gaps)));
  }
  if(after) {
    matches.push_back(SpacingMatch(row[first_after], false,
      after_gap + after->m_delta, -after->m_delta,
      std::move(after->m_gaps)));
  }
  return matches;
}

SmartGuides::Snap SmartGuides::snap_aligned(
    Point point, Suppress suppress, std::optional<double> initial) const {
  auto moving = Rect(point.m_x, point.m_y, 0, 0);
  auto on_screen = [&] (std::size_t target) {
    return is_on_screen(target);
  };
  if(!is_grid_snapping() && !is_guide_snapping()) {
    return snap_objects(moving, true, on_screen, suppress, initial, initial);
  }
  auto result = Snap();
  auto merge = [&] (const Snap& snap) {
    for(auto is_x : {true, false}) {
      auto& from = is_x ? snap.m_x : snap.m_y;
      auto& to = is_x ? result.m_x : result.m_y;
      if(from.m_is_snapped && !to.m_is_snapped) {
        to.m_is_snapped = true;
        to.m_delta = from.m_delta;
        to.m_target = from.m_target;
        to.m_is_grid = from.m_is_grid;
      }
    }
    moving.m_x = point.m_x + result.m_x.m_delta;
    moving.m_y = point.m_y + result.m_y.m_delta;
  };
  auto suppress_snapped = [&] {
    auto is_x = result.m_x.m_is_snapped || suppress == Suppress::ALL ||
      suppress == Suppress::X;
    auto is_y = result.m_y.m_is_snapped || suppress == Suppress::ALL ||
      suppress == Suppress::Y;
    if(is_x && is_y) {
      return Suppress::ALL;
    } else if(is_x) {
      return Suppress::X;
    } else if(is_y) {
      return Suppress::Y;
    }
    return Suppress::NONE;
  };
  merge(snap_objects(moving, true, [&] (std::size_t target) {
    return m_targets[target].m_is_artboard && is_on_screen(target);
  }, suppress, initial, initial));
  merge(snap_guides(moving, true, suppress_snapped()));
  merge(snap_grid(moving, true, suppress_snapped()));
  auto initial_x = result.m_x.m_is_snapped ? std::optional(0.0) : initial;
  auto initial_y = result.m_y.m_is_snapped ? std::optional(0.0) : initial;
  auto objects =
    snap_objects(moving, true, on_screen, suppress, initial_x, initial_y);
  merge(objects);
  result.m_x.m_alignments = std::move(objects.m_x.m_alignments);
  result.m_y.m_alignments = std::move(objects.m_y.m_alignments);
  return result;
}

std::optional<Point> SmartGuides::find_line_offset(
    Point point, Point anchor, bool is_angle_kept, Snap& snap) const {
  snap = snap_aligned(point, Suppress::NONE, LINE_THRESHOLD);
  auto x = snap.m_x.m_is_snapped ? std::optional(snap.m_x.m_delta) :
    std::nullopt;
  auto y = snap.m_y.m_is_snapped ? std::optional(snap.m_y.m_delta) :
    std::nullopt;
  if(!x && !y) {
    return std::nullopt;
  } else if(!is_angle_kept) {
    return Point(x.value_or(0), y.value_or(0));
  }
  auto direction = point - anchor;
  auto along_x = std::optional<Point>();
  if(x && direction.m_x != 0) {
    along_x = Point(*x, *x * direction.m_y / direction.m_x);
  } else if(x && *x == 0) {
    along_x = Point(0, 0);
  }
  auto along_y = std::optional<Point>();
  if(y && direction.m_y != 0) {
    along_y = Point(*y * direction.m_x / direction.m_y, *y);
  } else if(y && *y == 0) {
    along_y = Point(0, 0);
  }
  if(along_x && along_y &&
      (std::abs(along_x->m_x - along_y->m_x) <= LINE_TOLERANCE ||
        std::abs(along_x->m_y - along_y->m_y) <= LINE_TOLERANCE)) {
    return Point(along_x->m_x, along_y->m_y);
  }
  if(along_x && (!along_y ||
      dot(*along_x, *along_x) <= dot(*along_y, *along_y))) {
    snap.m_y = AxisSnap();
    return along_x;
  } else if(along_y) {
    snap.m_x = AxisSnap();
    return along_y;
  }
  snap = Snap();
  return std::nullopt;
}

void SmartGuides::show(const Rect& bounds, bool is_point) {
  m_lines.clear();
  m_distances.clear();
  m_spacings.clear();
  auto get_side = [] (const Rect& rect, bool is_x, Side side) {
    auto along = get_along(rect, is_x);
    if(side == Side::START) {
      return along.m_start;
    } else if(side == Side::CENTER) {
      return get_middle(along);
    }
    return along.m_end;
  };
  for(auto is_x : {true, false}) {
    auto& axis = is_x ? m_snap.m_x : m_snap.m_y;
    auto groups = std::vector<std::pair<double, Interval>>();
    auto sides = std::vector<std::optional<Side>>();
    for(auto& alignment : axis.m_alignments) {
      auto across = get_across(bounds, is_x);
      if(m_line_end) {
        auto coordinate = is_x ? m_line_end->m_y : m_line_end->m_x;
        across = Interval(coordinate, coordinate);
      }
      auto target = get_across(m_targets[alignment.m_target].m_bounds, is_x);
      auto extent = Interval(std::min(across.m_start, target.m_start),
        std::max(across.m_end, target.m_end));
      auto group = std::find_if(groups.begin(), groups.end(),
        [&] (const auto& entry) {
          return std::abs(entry.first - alignment.m_value) <= TOLERANCE;
        });
      if(group == groups.end()) {
        groups.emplace_back(alignment.m_value, extent);
        sides.push_back(alignment.m_side);
      } else {
        group->second.m_start =
          std::min(group->second.m_start, extent.m_start);
        group->second.m_end = std::max(group->second.m_end, extent.m_end);
      }
    }
    for(auto i = std::size_t(0); i != groups.size(); ++i) {
      auto value = groups[i].first;
      if(m_line_end) {
        value = is_x ? m_line_end->m_x : m_line_end->m_y;
      } else if(sides[i]) {
        value = get_side(bounds, is_x, *sides[i]);
      }
      m_lines.push_back(GuideLine(
        make_point(is_x, value, groups[i].second.m_start),
        make_point(is_x, value, groups[i].second.m_end)));
    }
  }
  for(auto is_x : {true, false}) {
    for(auto& match : is_x ? m_x_spacing : m_y_spacing) {
      auto add = [&] (const Rect& first, const Rect& second) {
        auto gap = Interval(get_along(first, is_x).m_end,
          get_along(second, is_x).m_start);
        gap.m_end = std::max(gap.m_end, gap.m_start);
        auto extent = Interval(std::min(get_across(first, is_x).m_start,
          get_across(second, is_x).m_start), std::max(
            get_across(first, is_x).m_end, get_across(second, is_x).m_end));
        m_spacings.push_back(
          GuideSpacing(make_rect(is_x, gap, extent), is_x, match.m_value));
      };
      for(auto& gap : match.m_gaps) {
        add(gap.m_first, gap.m_second);
      }
      if(match.m_is_before) {
        add(match.m_neighbour, bounds);
      } else {
        add(bounds, match.m_neighbour);
      }
    }
  }
  if(is_point || (bounds.m_width == 0 && bounds.m_height == 0)) {
    return;
  }
  for(auto is_x : {true, false}) {
    if((is_x && !m_y_spacing.empty()) || (!is_x && !m_x_spacing.empty())) {
      continue;
    }
    auto& axis = is_x ? m_snap.m_x : m_snap.m_y;
    struct Nearest {
      double m_distance;
      Side m_side;
    };
    auto before = std::optional<Nearest>();
    auto after = std::optional<Nearest>();
    auto across = get_across(bounds, is_x);
    for(auto& alignment : axis.m_alignments) {
      auto target = get_across(m_targets[alignment.m_target].m_bounds, is_x);
      auto side = alignment.m_side.value_or(alignment.m_target_side);
      auto keep = [&] (std::optional<Nearest>& nearest, double distance) {
        if(!nearest || distance < nearest->m_distance) {
          nearest = Nearest(distance, side);
        }
      };
      if(target.m_end < across.m_start) {
        keep(before, across.m_start - target.m_end);
      } else if(across.m_end < target.m_start) {
        keep(after, target.m_start - across.m_end);
      } else if(!m_line_end) {
        if(target.m_start < across.m_start) {
          keep(before, across.m_start - target.m_start);
        }
        if(across.m_end < target.m_end) {
          keep(after, target.m_end - across.m_end);
        }
      }
    }
    auto line_coordinate = [&] (Side side) {
      if(m_line_end) {
        return is_x ? m_line_end->m_x : m_line_end->m_y;
      }
      return get_side(bounds, is_x, side);
    };
    if(before) {
      auto line = line_coordinate(before->m_side);
      m_distances.push_back(GuideDistance(make_point(is_x, line,
        across.m_start), make_point(is_x, line,
          across.m_start - before->m_distance), LabelSide::LEADING, is_x));
    }
    if(after) {
      auto line = line_coordinate(after->m_side);
      m_distances.push_back(GuideDistance(make_point(is_x, line,
        across.m_end), make_point(is_x, line,
          across.m_end + after->m_distance), LabelSide::LEADING, is_x));
    }
  }
}

void SmartGuides::draw(const Matrix& view, CanvasOverlay& overlay) const {
  auto scale = m_context->get_scale();
  for(auto& line : m_lines) {
    draw_line(view, line, ALIGNMENT_COLOR, overlay);
  }
  for(auto& spacing : m_spacings) {
    draw_spacing(view, spacing, scale, overlay);
  }
  auto size = m_context->get_size();
  auto visible = Rect(-2 * DASH_LENGTH, -2 * DASH_LENGTH,
    size.m_width + 4 * DASH_LENGTH, size.m_height + 4 * DASH_LENGTH);
  for(auto& line : m_measured_lines) {
    auto start = view.map(line.m_start);
    auto end = view.map(line.m_end);
    auto length = distance(start, end);
    auto range = clip_line(start, end, visible);
    if(!range || length == 0) {
      continue;
    }
    auto period = 2 * DASH_LENGTH;
    auto first = std::floor(range->first * length / period) * period;
    for(auto offset = first; offset < range->second * length;
        offset += period) {
      overlay.m_shapes.push_back(make_overlay_line(
        interpolate(start, end, offset / length), interpolate(start, end,
          std::min(offset + DASH_LENGTH, length) / length), LINE_WIDTH,
        DISTANCE_COLOR));
    }
  }
  for(auto& line : m_measured_edges) {
    draw_line(view, line, ALIGNMENT_COLOR, overlay);
  }
  for(auto& distance : m_distances) {
    draw_distance(view, distance, scale, false, overlay);
  }
  for(auto& distance : m_measured_distances) {
    draw_distance(view, distance, scale, true, overlay);
  }
  for(auto& outline : m_measured_outlines) {
    auto rect = view.map(outline);
    auto shape = OverlayShape();
    shape.m_center = rect.get_center();
    shape.m_size = rect.get_size();
    shape.m_stroke = DISTANCE_COLOR;
    shape.m_stroke_width = LINE_WIDTH;
    overlay.m_shapes.push_back(shape);
  }
}

std::shared_ptr<const QImage> SmartGuides::get_label(
    const std::string& text, double scale) const {
  if(scale != m_label_scale) {
    m_labels.clear();
    m_label_scale = scale;
  }
  if(auto label = m_labels.find(text); label != m_labels.end()) {
    return label->second;
  }
  if(m_labels.size() >= MAXIMUM_LABELS) {
    m_labels.clear();
  }
  auto label = make_distance_label(text, scale);
  m_labels.emplace(text, label);
  return label;
}

void SmartGuides::draw_line(const Matrix& view, const GuideLine& line,
    Color color, CanvasOverlay& overlay) const {
  auto start = view.map(line.m_start);
  auto end = view.map(line.m_end);
  auto length = distance(start, end);
  if(length == 0) {
    return;
  }
  auto extension = (end - start) * (LINE_WIDTH / 2 / length);
  overlay.m_shapes.push_back(make_overlay_line(
    start - extension, end + extension, LINE_WIDTH, color));
}

void SmartGuides::draw_distance(const Matrix& view,
    const GuideDistance& distance, double scale, bool is_clamped,
    CanvasOverlay& overlay) const {
  auto start = view.map(distance.m_start);
  auto end = view.map(distance.m_end);
  auto length = Rellu::distance(start, end);
  if(length > 0) {
    overlay.m_shapes.push_back(
      make_overlay_line(start, end, LINE_WIDTH, DISTANCE_COLOR));
  } else if(is_clamped) {
    return;
  }
  if(!(scale > 0)) {
    return;
  }
  auto label = get_label(format_distance(distance.get_length()), scale);
  auto size = Point(label->width(), label->height()) / scale;
  auto bounds = m_context->get_size();
  auto clamp = [&] (Point point) {
    if(!is_clamped || !(bounds.m_width > 0) || !(bounds.m_height > 0)) {
      return point;
    }
    return Point(std::clamp(point.m_x, 0.0, bounds.m_width),
      std::clamp(point.m_y, 0.0, bounds.m_height));
  };
  auto center = interpolate(clamp(start), clamp(end), 0.5);
  auto is_trailing = distance.m_side == LabelSide::TRAILING;
  auto is_horizontal = !distance.m_is_vertical;
  if(length > 0) {
    is_horizontal =
      std::abs(end.m_x - start.m_x) >= std::abs(end.m_y - start.m_y);
  }
  if(is_horizontal) {
    if(is_trailing) {
      center.m_y += LABEL_OFFSET + FONT_ASCENT / 2;
    } else {
      center.m_y -= LABEL_OFFSET + FONT_ASCENT / 2;
    }
  } else if(is_trailing) {
    center.m_x += LABEL_OFFSET + size.m_x / 2 - LABEL_PADDING;
  } else {
    center.m_x -= LABEL_OFFSET + size.m_x / 2 - LABEL_PADDING;
  }
  overlay.m_images.push_back(OverlayImage(label, center - size / 2));
}

void SmartGuides::draw_spacing(const Matrix& view, const GuideSpacing& spacing,
    double scale, CanvasOverlay& overlay) const {
  auto mapped = view.map(spacing.m_bounds);
  auto left = std::round(mapped.m_x);
  auto top = std::round(mapped.m_y);
  auto rect = Rect(left, top, std::round(mapped.get_right()) - left,
    std::round(mapped.get_bottom()) - top);
  if(rect.m_width > 0 && rect.m_height > 0) {
    auto shape = OverlayShape();
    shape.m_center = rect.get_center();
    shape.m_size = rect.get_size();
    shape.m_fill = SPACING_COLOR;
    overlay.m_shapes.push_back(shape);
  }
  if(!(scale > 0)) {
    return;
  }
  auto label = get_label(format_distance(spacing.m_length), scale);
  auto size = Point(label->width(), label->height()) / scale;
  auto center = Point(0, 0);
  if(spacing.m_is_horizontal) {
    center = Point(rect.get_center().m_x,
      rect.get_top() - LABEL_OFFSET - FONT_ASCENT / 2);
  } else {
    center = Point(rect.get_left() - LABEL_OFFSET - size.m_x / 2 +
      LABEL_PADDING, rect.get_center().m_y);
  }
  overlay.m_images.push_back(OverlayImage(label, center - size / 2));
}

std::shared_ptr<const QImage> Rellu::make_distance_label(
    const std::string& text, double scale) {
  auto font = QFont();
  font.setPixelSize(std::max(1,
    static_cast<int>(std::lround(SmartGuides::FONT_SIZE * scale))));
  auto metrics = QFontMetricsF(font);
  auto content = QString::fromStdString(text);
  auto width = static_cast<int>(std::ceil(metrics.horizontalAdvance(content) +
    2 * SmartGuides::LABEL_PADDING * scale));
  auto height =
    static_cast<int>(std::ceil(SmartGuides::LABEL_HEIGHT * scale));
  auto image = std::make_shared<QImage>(std::max(width, 1),
    std::max(height, 1), QImage::Format_RGBA8888_Premultiplied);
  image->fill(Qt::transparent);
  auto painter = QPainter(image.get());
  painter.setRenderHint(QPainter::TextAntialiasing);
  painter.setFont(font);
  painter.setPen(to_qcolor(SmartGuides::LABEL_COLOR));
  painter.drawText(QRectF(0, 0, image->width(), image->height()),
    Qt::AlignCenter | Qt::TextSingleLine, content);
  painter.end();
  return image;
}

std::string Rellu::format_distance(double distance) {
  auto value = std::abs(distance);
  if(value != std::floor(value)) {
    value = std::floor(value * 10 + 0.5) / 10;
  }
  auto text = std::format("{:.1f}", value);
  if(text.ends_with(".0")) {
    text.resize(text.size() - 2);
  }
  auto point = text.find('.');
  if(point == std::string::npos) {
    point = text.size();
  }
  for(auto i = point; i > 3; i -= 3) {
    text.insert(i - 3, 1, ',');
  }
  return text;
}

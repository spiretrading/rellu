#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_set>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Tools/SmartGuides.hpp"

using namespace Rellu;

namespace {
  constexpr auto TOLERANCE = 1e-6;
  constexpr auto MAXIMUM_LABELS = std::size_t(256);
  constexpr auto OBJECTS_PER_BIN = std::size_t(4);
  constexpr auto MAXIMUM_BINS = std::size_t(4096);
  constexpr auto MINIMUM_WIDE_BINS = std::size_t(4);
  constexpr auto DASH_LENGTH = 2.0;
  constexpr auto LINE_TOLERANCE = 0.001;

  struct Interval {
    double m_start;
    double m_end;
  };

  struct Neighbour {
    Interval m_along;
    Interval m_across;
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

  bool overlaps(Interval left, Interval right) {
    return left.m_start < right.m_end && right.m_start < left.m_end;
  }

  double get_middle(Interval left, Interval right) {
    auto start = std::max(left.m_start, right.m_start);
    auto end = std::min(left.m_end, right.m_end);
    if(start <= end) {
      return (start + end) / 2;
    }
    return get_middle(left);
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

  std::vector<double> get_features(const Rect& rect, bool is_x) {
    auto along = get_along(rect, is_x);
    return {along.m_start, get_middle(along), along.m_end};
  }

  bool has_x(SnapAxes axes) {
    return axes == SnapAxes::HORIZONTAL || axes == SnapAxes::BOTH;
  }

  bool has_y(SnapAxes axes) {
    return axes == SnapAxes::VERTICAL || axes == SnapAxes::BOTH;
  }

  void keep_closest(std::optional<double>& best, double offset) {
    if(!best || std::abs(offset) < std::abs(*best)) {
      best = offset;
    }
  }

  std::optional<Point> pick_smaller(
      const std::optional<Point>& left, const std::optional<Point>& right) {
    if(!left) {
      return right;
    } else if(!right) {
      return left;
    } else if(dot(*left, *left) <= dot(*right, *right)) {
      return left;
    }
    return right;
  }

  std::optional<Interval> find_before(
      const std::vector<Neighbour>& row, double limit, double center) {
    auto found = std::optional<Interval>();
    for(auto& neighbour : row) {
      auto& along = neighbour.m_along;
      if(along.m_end <= limit && get_middle(along) < center &&
          (!found || along.m_end > found->m_end)) {
        found = along;
      }
    }
    return found;
  }

  std::optional<Interval> find_after(
      const std::vector<Neighbour>& row, double limit, double center) {
    auto found = std::optional<Interval>();
    for(auto& neighbour : row) {
      auto& along = neighbour.m_along;
      if(along.m_start >= limit && get_middle(along) > center &&
          (!found || along.m_start < found->m_start)) {
        found = along;
      }
    }
    return found;
  }

  Interval get_across(const std::vector<Neighbour>& row, Interval along) {
    for(auto& neighbour : row) {
      if(neighbour.m_along.m_start == along.m_start &&
          neighbour.m_along.m_end == along.m_end) {
        return neighbour.m_across;
      }
    }
    return Interval(0, 0);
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

  QColor to_qcolor(Color color) {
    return QColor::fromRgbF(static_cast<float>(color.m_red),
      static_cast<float>(color.m_green), static_cast<float>(color.m_blue),
      static_cast<float>(color.m_alpha));
  }
}

double GuideDistance::get_length() const {
  return distance(m_start, m_end);
}

SmartGuides::SmartGuides(const ToolContext& context)
  : m_context(&context),
    m_is_active(false),
    m_is_collected(false),
    m_is_grid_snapped(false),
    m_mark(0),
    m_label_scale(0) {}

const std::vector<GuideLine>& SmartGuides::get_lines() const {
  return m_lines;
}

const std::vector<GuideDistance>& SmartGuides::get_distances() const {
  return m_distances;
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

void SmartGuides::begin(
    const NodeId& container, const std::vector<NodeId>& nodes) {
  m_is_active = true;
  m_is_collected = false;
  m_is_grid_snapped = false;
  m_container = container;
  m_nodes = nodes;
  m_included.clear();
  clear_guides();
}

void SmartGuides::include(const std::vector<NodeId>& nodes) {
  m_included.insert(m_included.end(), nodes.begin(), nodes.end());
  m_is_collected = false;
}

Point SmartGuides::snap_move(
    const Rect& bounds, Point delta, Qt::KeyboardModifiers modifiers) {
  clear_guides();
  if(!m_is_active || modifiers.testFlag(Qt::ControlModifier)) {
    return delta;
  }
  if(!m_is_collected) {
    collect();
  }
  auto threshold = get_threshold();
  auto rect = translate(bounds, delta);
  auto offset = Point(0, 0);
  for(auto is_x : {true, false}) {
    auto best = find_alignment(is_x, get_features(rect, is_x), threshold);
    if(auto spacing = find_spacing(is_x, rect, threshold)) {
      keep_closest(best, *spacing);
    }
    if(!best) {
      continue;
    } else if(is_x) {
      offset.m_x = *best;
    } else {
      offset.m_y = *best;
    }
  }
  auto snapped = translate(rect, offset);
  for(auto is_x : {true, false}) {
    add_lines(is_x, snapped, get_features(snapped, is_x));
    add_spacing(is_x, snapped);
  }
  return delta + offset;
}

Point SmartGuides::snap_point(
    Point point, SnapAxes axes, Qt::KeyboardModifiers modifiers) {
  clear_guides();
  m_is_grid_snapped = false;
  if(!m_is_active || modifiers.testFlag(Qt::ControlModifier)) {
    return point;
  }
  if(!m_is_collected) {
    collect();
  }
  auto threshold = get_threshold();
  auto snapped = point;
  if(has_x(axes)) {
    if(auto offset = find_alignment(true, {point.m_x}, threshold)) {
      snapped.m_x += *offset;
      m_is_grid_snapped = is_on_grid(true, snapped.m_x);
    }
  }
  if(has_y(axes)) {
    if(auto offset = find_alignment(false, {point.m_y}, threshold)) {
      snapped.m_y += *offset;
      m_is_grid_snapped =
        m_is_grid_snapped || is_on_grid(false, snapped.m_y);
    }
  }
  auto rect = Rect(snapped.m_x, snapped.m_y, 0, 0);
  if(has_x(axes)) {
    add_lines(true, rect, {snapped.m_x});
  }
  if(has_y(axes)) {
    add_lines(false, rect, {snapped.m_y});
  }
  return snapped;
}

LineEnds SmartGuides::snap_line(Point start, Point end, bool is_angle_kept,
    bool is_mirrored, Qt::KeyboardModifiers modifiers) {
  clear_guides();
  if(!m_is_active || modifiers.testFlag(Qt::ControlModifier)) {
    return LineEnds(start, end);
  }
  if(!m_is_collected) {
    collect();
  }
  auto end_offset = find_line_offset(end, start, is_angle_kept);
  auto start_offset = std::optional<Point>();
  if(is_mirrored) {
    start_offset = find_line_offset(start, end, is_angle_kept);
  }
  auto offset = pick_smaller(end_offset, start_offset);
  if(!offset) {
    return LineEnds(start, end);
  }
  auto ends = LineEnds(start, end);
  auto snapped = Point(0, 0);
  if(offset == end_offset) {
    ends.m_end = end + *offset;
    if(is_mirrored) {
      ends.m_start = start - *offset;
    }
    snapped = ends.m_end;
  } else {
    ends.m_start = start + *offset;
    ends.m_end = end - *offset;
    snapped = ends.m_start;
  }
  auto rect = Rect(std::min(ends.m_start.m_x, ends.m_end.m_x),
    std::min(ends.m_start.m_y, ends.m_end.m_y),
    std::abs(ends.m_end.m_x - ends.m_start.m_x),
    std::abs(ends.m_end.m_y - ends.m_start.m_y));
  add_lines(true, rect, {snapped.m_x});
  add_lines(false, rect, {snapped.m_y});
  return ends;
}

bool SmartGuides::is_grid_snapped() const {
  return m_is_grid_snapped;
}

void SmartGuides::end() {
  m_is_active = false;
  m_is_collected = false;
  m_is_grid_snapped = false;
  m_nodes.clear();
  m_included.clear();
  m_targets.clear();
  m_objects.clear();
  m_x_entries.clear();
  m_y_entries.clear();
  m_square_grid = std::nullopt;
  m_rows = RowIndex();
  m_columns = RowIndex();
  m_marks.clear();
  clear_guides();
}

void SmartGuides::measure(
    const std::optional<Rect>& selection, const Rect& target) {
  m_measured_lines.clear();
  m_measured_edges.clear();
  m_measured_distances.clear();
  if(!selection) {
    return;
  }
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

void SmartGuides::draw(const Matrix& view, CanvasOverlay& overlay) const {
  auto scale = m_context->get_scale();
  for(auto& line : m_lines) {
    draw_line(view, line, ALIGNMENT_COLOR, overlay);
  }
  for(auto& line : m_measured_lines) {
    auto start = view.map(line.m_start);
    auto end = view.map(line.m_end);
    auto length = distance(start, end);
    for(auto offset = 0.0; offset < length; offset += 2 * DASH_LENGTH) {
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
    draw_distance(view, distance, scale, overlay);
  }
  for(auto& distance : m_measured_distances) {
    draw_distance(view, distance, scale, overlay);
  }
}

void SmartGuides::collect() {
  m_is_collected = true;
  m_targets.clear();
  m_objects.clear();
  m_x_entries.clear();
  m_y_entries.clear();
  m_square_grid = std::nullopt;
  auto& document = m_context->get_document();
  auto& measurer = m_context->get_text_measurer();
  auto excluded = std::unordered_set<NodeId>();
  for(auto& id : m_nodes) {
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
      add_target(*bounds, true, true);
    }
  }
  for(auto& id : m_included) {
    auto node = document.find(id);
    if(!node || !node->m_header.m_is_visible) {
      continue;
    }
    if(auto bounds =
        get_world_bounds(document, id, BoundsType::GEOMETRY, measurer)) {
      add_target(*bounds, true, false);
    }
  }
  if(container) {
    if(auto artboard = find_artboard(document, m_container);
        !artboard.is_nil()) {
      add_artboard(artboard);
    }
  }
  auto order = [] (const auto& left, const auto& right) {
    return left.m_value < right.m_value;
  };
  std::sort(m_x_entries.begin(), m_x_entries.end(), order);
  std::sort(m_y_entries.begin(), m_y_entries.end(), order);
  index(true);
  index(false);
  m_marks.assign(m_targets.size(), 0);
}

void SmartGuides::index(bool is_x) {
  auto& rows = is_x ? m_rows : m_columns;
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
  auto& rows = is_x ? m_rows : m_columns;
  auto row = std::vector<std::size_t>();
  if(rows.m_bins.empty()) {
    return row;
  }
  ++m_mark;
  auto range = Interval(start, end);
  auto add = [&] (std::size_t object) {
    if(m_marks[object] == m_mark) {
      return;
    }
    m_marks[object] = m_mark;
    if(overlaps(get_across(m_targets[object].m_bounds, is_x), range)) {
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

void SmartGuides::add_target(
    const Rect& bounds, bool is_shown, bool is_object) {
  auto index = m_targets.size();
  m_targets.push_back(Target(bounds, is_shown, false));
  if(is_object) {
    m_objects.push_back(index);
  }
  for(auto value : get_features(bounds, true)) {
    m_x_entries.push_back(Entry(value, index));
  }
  for(auto value : get_features(bounds, false)) {
    m_y_entries.push_back(Entry(value, index));
  }
}

void SmartGuides::add_line(bool is_x, double value, bool is_grid) {
  auto index = m_targets.size();
  m_targets.push_back(Target(Rect(0, 0, 0, 0), false, is_grid));
  if(is_x) {
    m_x_entries.push_back(Entry(value, index));
  } else {
    m_y_entries.push_back(Entry(value, index));
  }
}

void SmartGuides::add_artboard(const NodeId& id) {
  auto artboard = m_context->get_document().get(id).get_artboard();
  auto& frame = artboard->m_frame;
  add_target(frame, true, false);
  for(auto& guide : artboard->m_guides) {
    if(!m_context->get_guide_settings().m_is_visible) {
      break;
    } else if(guide.m_orientation == Orientation::HORIZONTAL) {
      add_line(false, frame.m_y + guide.m_position, false);
    } else {
      add_line(true, frame.m_x + guide.m_position, false);
    }
  }
  auto& settings = m_context->get_grid_settings();
  auto& grid = artboard->m_layout_grid;
  if(!grid || !is_grid_visible(settings)) {
    return;
  }
  if(settings.m_is_square_visible) {
    if(grid->m_square_size.m_width > 0 && grid->m_square_size.m_height > 0) {
      m_square_grid = SquareGrid(frame, grid->m_square_size);
    }
    return;
  }
  if(grid->m_column_count <= 0) {
    return;
  }
  auto& margins = grid->m_margins;
  auto count = grid->m_column_count;
  auto width = (frame.m_width - margins.m_left - margins.m_right -
    grid->m_gutter * (count - 1)) / count;
  if(!(width > 0)) {
    return;
  }
  for(auto i = 0; i != count; ++i) {
    auto left = frame.m_x + margins.m_left + i * (width + grid->m_gutter);
    add_line(true, left, true);
    add_line(true, left + width, true);
  }
}

void SmartGuides::clear_guides() {
  m_lines.clear();
  m_distances.clear();
}

double SmartGuides::get_threshold() const {
  auto zoom = m_context->get_zoom();
  if(!(zoom > 0)) {
    return 0;
  }
  return THRESHOLD / zoom;
}

std::optional<double> SmartGuides::find_alignment(bool is_x,
    const std::vector<double>& values, double threshold) const {
  auto& entries = is_x ? m_x_entries : m_y_entries;
  auto best = std::optional<double>();
  for(auto value : values) {
    auto i = std::lower_bound(entries.begin(), entries.end(),
      value - threshold, [] (const auto& entry, auto bound) {
        return entry.m_value < bound;
      });
    for(; i != entries.end() && i->m_value <= value + threshold; ++i) {
      if(std::abs(i->m_value - value) < threshold) {
        keep_closest(best, i->m_value - value);
      }
    }
    if(m_square_grid) {
      auto& frame = m_square_grid->m_frame;
      auto extent = get_along(frame, is_x);
      auto size = is_x ? m_square_grid->m_size.m_width :
        m_square_grid->m_size.m_height;
      auto line = extent.m_start +
        std::round((value - extent.m_start) / size) * size;
      if(line >= extent.m_start && line <= extent.m_end &&
          std::abs(line - value) < threshold) {
        keep_closest(best, line - value);
      }
    }
  }
  return best;
}

bool SmartGuides::is_on_grid(bool is_x, double value) const {
  auto& entries = is_x ? m_x_entries : m_y_entries;
  auto i = std::lower_bound(entries.begin(), entries.end(),
    value - LINE_TOLERANCE, [] (const auto& entry, auto bound) {
      return entry.m_value < bound;
    });
  for(; i != entries.end() && i->m_value <= value + LINE_TOLERANCE; ++i) {
    if(m_targets[i->m_target].m_is_grid) {
      return true;
    }
  }
  if(!m_square_grid) {
    return false;
  }
  auto extent = get_along(m_square_grid->m_frame, is_x);
  auto size = is_x ? m_square_grid->m_size.m_width :
    m_square_grid->m_size.m_height;
  auto line = extent.m_start +
    std::round((value - extent.m_start) / size) * size;
  return line >= extent.m_start && line <= extent.m_end &&
    std::abs(line - value) <= LINE_TOLERANCE;
}

std::optional<Point> SmartGuides::find_line_offset(
    Point point, Point anchor, bool is_angle_kept) const {
  auto threshold = get_threshold();
  auto x = find_alignment(true, {point.m_x}, threshold);
  auto y = find_alignment(false, {point.m_y}, threshold);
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
  return pick_smaller(along_x, along_y);
}

std::optional<double> SmartGuides::find_spacing(
    bool is_x, const Rect& rect, double threshold) const {
  auto along = get_along(rect, is_x);
  auto across = get_across(rect, is_x);
  auto length = along.m_end - along.m_start;
  auto center = get_middle(along);
  auto row = std::vector<Neighbour>();
  for(auto index : find_row(is_x, across.m_start, across.m_end)) {
    auto& bounds = m_targets[index].m_bounds;
    row.push_back(
      Neighbour(get_along(bounds, is_x), get_across(bounds, is_x)));
  }
  if(row.empty()) {
    return std::nullopt;
  }
  auto best = std::optional<double>();
  auto consider = [&] (double start) {
    auto offset = start - along.m_start;
    if(std::abs(offset) < threshold) {
      keep_closest(best, offset);
    }
  };
  auto before = find_before(row, along.m_start + threshold, center);
  auto after = find_after(row, along.m_end - threshold, center);
  if(before && after) {
    auto room = after->m_start - before->m_end - length;
    if(room >= 0) {
      consider(before->m_end + room / 2);
    }
  }
  if(before) {
    if(auto outer = find_before(row, before->m_start + TOLERANCE,
        get_middle(*before))) {
      auto gap = before->m_start - outer->m_end;
      if(gap >= 0) {
        consider(before->m_end + gap);
      }
    }
  }
  if(after) {
    if(auto outer = find_after(row, after->m_end - TOLERANCE,
        get_middle(*after))) {
      auto gap = outer->m_start - after->m_end;
      if(gap >= 0) {
        consider(after->m_start - gap - length);
      }
    }
  }
  return best;
}

void SmartGuides::add_lines(
    bool is_x, const Rect& rect, const std::vector<double>& values) {
  auto& entries = is_x ? m_x_entries : m_y_entries;
  auto across = get_across(rect, is_x);
  auto drawn = std::vector<double>();
  for(auto value : values) {
    if(std::any_of(drawn.begin(), drawn.end(), [&] (auto other) {
        return std::abs(other - value) <= TOLERANCE;
      })) {
      continue;
    }
    drawn.push_back(value);
    auto start = across.m_start;
    auto end = across.m_end;
    auto is_shown = false;
    auto i = std::lower_bound(entries.begin(), entries.end(),
      value - TOLERANCE, [] (const auto& entry, auto bound) {
        return entry.m_value < bound;
      });
    for(; i != entries.end() && i->m_value <= value + TOLERANCE; ++i) {
      auto& target = m_targets[i->m_target];
      if(!target.m_is_shown) {
        continue;
      }
      auto extent = get_across(target.m_bounds, is_x);
      start = std::min(start, extent.m_start);
      end = std::max(end, extent.m_end);
      is_shown = true;
    }
    if(is_shown) {
      m_lines.push_back(GuideLine(
        make_point(is_x, value, start), make_point(is_x, value, end)));
    }
  }
}

void SmartGuides::add_spacing(bool is_x, const Rect& rect) {
  auto along = get_along(rect, is_x);
  auto across = get_across(rect, is_x);
  auto center = get_middle(along);
  auto row = std::vector<Neighbour>();
  for(auto index : find_row(is_x, across.m_start, across.m_end)) {
    auto& bounds = m_targets[index].m_bounds;
    row.push_back(
      Neighbour(get_along(bounds, is_x), get_across(bounds, is_x)));
  }
  auto add = [&] (Interval first, Interval first_across, Interval second,
      Interval second_across) {
    auto gap = second.m_start - first.m_end;
    if(!(gap > TOLERANCE)) {
      return;
    }
    auto middle = get_middle(first_across, second_across);
    auto distance = GuideDistance(make_point(is_x, first.m_end, middle),
      make_point(is_x, second.m_start, middle));
    if(std::find(m_distances.begin(), m_distances.end(), distance) ==
        m_distances.end()) {
      m_distances.push_back(distance);
    }
  };
  auto is_equal = [] (double left, double right) {
    return std::abs(left - right) <= TOLERANCE;
  };
  auto before = find_before(row, along.m_start + TOLERANCE, center);
  auto after = find_after(row, along.m_end - TOLERANCE, center);
  if(before && after && is_equal(along.m_start - before->m_end,
      after->m_start - along.m_end)) {
    add(*before, get_across(row, *before), along, across);
    add(along, across, *after, get_across(row, *after));
  }
  if(before) {
    if(auto outer = find_before(row, before->m_start + TOLERANCE,
        get_middle(*before)); outer && is_equal(
          along.m_start - before->m_end, before->m_start - outer->m_end)) {
      add(*outer, get_across(row, *outer), *before, get_across(row, *before));
      add(*before, get_across(row, *before), along, across);
    }
  }
  if(after) {
    if(auto outer = find_after(row, after->m_end - TOLERANCE,
        get_middle(*after)); outer && is_equal(
          after->m_start - along.m_end, outer->m_start - after->m_end)) {
      add(along, across, *after, get_across(row, *after));
      add(*after, get_across(row, *after), *outer, get_across(row, *outer));
    }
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
    const GuideDistance& distance, double scale,
    CanvasOverlay& overlay) const {
  auto start = view.map(distance.m_start);
  auto end = view.map(distance.m_end);
  auto length = Rellu::distance(start, end);
  if(length == 0) {
    return;
  }
  overlay.m_shapes.push_back(
    make_overlay_line(start, end, LINE_WIDTH, DISTANCE_COLOR));
  if(!(scale > 0)) {
    return;
  }
  auto label = get_label(format_distance(distance.get_length()), scale);
  auto size = Point(label->width(), label->height()) / scale;
  auto bounds = m_context->get_size();
  auto clamp = [&] (Point point) {
    if(!(bounds.m_width > 0) || !(bounds.m_height > 0)) {
      return point;
    }
    return Point(std::clamp(point.m_x, 0.0, bounds.m_width),
      std::clamp(point.m_y, 0.0, bounds.m_height));
  };
  auto center = interpolate(clamp(start), clamp(end), 0.5);
  auto is_trailing = distance.m_side == LabelSide::TRAILING;
  if(std::abs(end.m_x - start.m_x) >= std::abs(end.m_y - start.m_y)) {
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

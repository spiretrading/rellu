#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <exception>
#include <execution>
#include <mutex>
#include <utility>
#include <variant>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Geometry/Path.hpp"
#include "Rellu/Geometry/Stroke.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "Rellu/Model/ShapeGeometry.hpp"

using namespace Rellu;

namespace {
  constexpr auto MAXIMUM_DEPTH = 256;
  constexpr auto LINE_SPACING = 1.2;
  constexpr auto ASCENT = 0.8;
  constexpr auto CHARACTER_WIDTH = 0.5;
  constexpr auto STROKE_TOLERANCE = 0.001;
  constexpr auto SHADOW_EXTENT = 3.0;
  constexpr auto MINIMUM_EXTENT = 1e-5;
  constexpr auto VIEWPORT_EXTENT = 1e9;
  constexpr auto CACHE_CAPACITY = std::size_t(1) << 21;
  constexpr auto DIRTY_CAPACITY = std::size_t(1) << 14;
  constexpr auto OUTLINE_CAPACITY = std::size_t(1) << 17;
  constexpr auto ENTRY_LIMIT = std::size_t(4);
  constexpr auto CHAIN_LIMIT = 1024;

  thread_local auto active_memo = static_cast<BoundsMemo*>(nullptr);

  struct Accumulator {
    std::optional<Rect> m_bounds;
    std::vector<Rect>* m_record = nullptr;

    void add(const Rect& rect) {
      if(m_record) {
        m_record->push_back(rect);
      }
      if(!m_bounds) {
        m_bounds = rect;
        return;
      }
      auto left = std::min(m_bounds->get_left(), rect.get_left());
      auto top = std::min(m_bounds->get_top(), rect.get_top());
      auto right = std::max(m_bounds->get_right(), rect.get_right());
      auto bottom = std::max(m_bounds->get_bottom(), rect.get_bottom());
      m_bounds = Rect(left, top, right - left, bottom - top);
    }
  };

  struct Placement {
    const Node* m_source;
    const std::vector<NodeId>* m_children;
    Matrix m_transform;
  };
}

namespace Rellu {
  struct BoundsMeasurement {
    const Document* m_document;
    BoundsType m_type;
    const TextMeasurer* m_measurer;
    BoundsCache* m_cache;
    Accumulator m_accumulator;
    int m_depth;
    bool m_has_reference;
    bool m_is_probing;

    static std::optional<Rect> measure_stroke(const Path& path,
      const StrokeGeometry& stroke, const Matrix& matrix);
    BoundsMeasurement(const Document& document, BoundsType type,
      const TextMeasurer& measurer, BoundsCache* cache);
    void note_reference(const NodeId& id);
    void add_child(const NodeId& id, const Matrix& parent, int depth,
      bool is_traced, bool is_background = false);
    void add_content(const Node& source, const std::vector<NodeId>& children,
      const Matrix& matrix, int depth, bool is_traced);
    std::optional<Rect> measure_inner(const std::vector<NodeId>& children,
      const Matrix& matrix, int depth, bool is_traced,
      bool is_first_only = false);
    bool replay(const NodeId& id, const BoundsCache::MatrixBits& matrix,
      int depth);
    void record(const NodeId& id, const BoundsCache::MatrixBits& matrix,
      const Node& source, const std::vector<NodeId>& children,
      const Matrix& transform, int depth);
  };
}

namespace {
  double get_scale(const Matrix& matrix) {
    auto sum = (matrix.m_a * matrix.m_a + matrix.m_b * matrix.m_b +
      matrix.m_c * matrix.m_c + matrix.m_d * matrix.m_d) / 2;
    auto determinant = matrix.get_determinant();
    return std::sqrt(
      sum + std::sqrt(std::max(0.0, sum * sum - determinant * determinant)));
  }

  bool is_open(const ShapeGeometry& geometry) {
    if(std::holds_alternative<LineShape>(geometry)) {
      return true;
    } else if(auto path = std::get_if<PathShape>(&geometry)) {
      auto& segments = path->m_path->get_segments();
      return std::none_of(segments.begin(), segments.end(),
        [] (const auto& segment) {
          return segment.m_type == SegmentType::CLOSE;
        });
    }
    return false;
  }

  double get_stroke_extent(const std::optional<Stroke>& stroke, bool is_open) {
    if(!stroke || !stroke->m_is_enabled || !(stroke->m_width > 0)) {
      return 0;
    }
    if(is_open || stroke->m_alignment == StrokeAlignment::CENTER) {
      return stroke->m_width / 2;
    } else if(stroke->m_alignment == StrokeAlignment::OUTSIDE) {
      return stroke->m_width;
    }
    return 0;
  }

  std::optional<Placement> place(const Document& document, const Node& node) {
    if(node.get_reference()) {
      auto resolution = resolve_reference(document.get_nodes(), node.get_id());
      if(!resolution) {
        return std::nullopt;
      }
      return Placement(&document.get(resolution->m_source),
        &document.get(resolution->m_child_source).m_children,
        resolution->m_transform);
    } else if(auto artboard = node.get_artboard()) {
      return Placement(&node, &node.m_children,
        make_translation(artboard->m_frame.m_x, artboard->m_frame.m_y));
    }
    return Placement(&node, &node.m_children, node.m_header.m_transform);
  }

  std::optional<Rect> get_stroke_bounds(
      const Path& path, const Stroke& stroke, const Matrix& matrix) {
    if(!stroke.m_is_enabled || !(stroke.m_width > 0)) {
      return std::nullopt;
    }
    return BoundsMeasurement::measure_stroke(path, StrokeGeometry(
      stroke.m_width, stroke.m_alignment, stroke.m_cap, stroke.m_join,
      stroke.m_miter_limit, {}, 0), matrix);
  }

  std::vector<std::uint64_t> make_outline_key(
      const Path& path, const StrokeGeometry& stroke) {
    auto key = std::vector<std::uint64_t>({
      static_cast<std::uint64_t>(path.get_fill_rule()),
      std::bit_cast<std::uint64_t>(stroke.m_width),
      static_cast<std::uint64_t>(stroke.m_alignment),
      static_cast<std::uint64_t>(stroke.m_cap),
      static_cast<std::uint64_t>(stroke.m_join),
      std::bit_cast<std::uint64_t>(stroke.m_miter_limit),
      std::bit_cast<std::uint64_t>(stroke.m_dash_offset),
      static_cast<std::uint64_t>(stroke.m_dashes.size())});
    for(auto& dash : stroke.m_dashes) {
      key.push_back(std::bit_cast<std::uint64_t>(dash));
    }
    for(auto& segment : path.get_segments()) {
      key.push_back(static_cast<std::uint64_t>(segment.m_type));
      for(auto& point : segment.m_points) {
        key.push_back(std::bit_cast<std::uint64_t>(point.m_x));
        key.push_back(std::bit_cast<std::uint64_t>(point.m_y));
      }
    }
    return key;
  }

  void add_styled(Accumulator& accumulator, BoundsType type,
      const Rect& bounds, const Style& style, bool is_open,
      const Matrix& matrix, const Path* path = nullptr) {
    auto painted = bounds;
    if(type == BoundsType::DRAW && path && style.m_stroke) {
      if(auto stroke = get_stroke_bounds(*path, *style.m_stroke, matrix)) {
        painted = unite(painted, *stroke);
      }
    } else if(type != BoundsType::GEOMETRY && type != BoundsType::LAYOUT) {
      painted = inflate(bounds,
        get_stroke_extent(style.m_stroke, is_open) * get_scale(matrix));
    }
    accumulator.add(painted);
    if(type != BoundsType::DRAW) {
      return;
    }
    auto scale = get_scale(matrix);
    for(auto& effect : style.m_effects) {
      if(auto shadow = std::get_if<DropShadow>(&effect)) {
        if(shadow->m_is_visible) {
          auto offset = matrix.map(shadow->m_offset) - matrix.map(Point(0, 0));
          auto shadowed = painted;
          shadowed.m_x += offset.m_x;
          shadowed.m_y += offset.m_y;
          accumulator.add(
            inflate(shadowed, SHADOW_EXTENT * shadow->m_blur * scale));
        }
      } else if(auto blur = std::get_if<Blur>(&effect)) {
        if(blur->m_is_visible && !blur->m_is_background) {
          accumulator.add(inflate(painted, blur->m_amount * scale));
        }
      }
    }
  }

  std::optional<Rect> get_viewport(const Node& node) {
    auto group = node.get_group();
    if(!group) {
      return std::nullopt;
    }
    auto viewport = std::optional<Rect>();
    if(auto& scroll = group->m_scroll_group) {
      viewport.emplace(-VIEWPORT_EXTENT, -VIEWPORT_EXTENT,
        2 * VIEWPORT_EXTENT, 2 * VIEWPORT_EXTENT);
      if(scroll->m_direction != ScrollDirection::VERTICAL) {
        viewport->m_x = scroll->m_offset.m_x;
        viewport->m_width = scroll->m_viewport.m_width;
      }
      if(scroll->m_direction != ScrollDirection::HORIZONTAL) {
        viewport->m_y = scroll->m_offset.m_y;
        viewport->m_height = scroll->m_viewport.m_height;
      }
    }
    if(auto& grid = group->m_repeat_grid) {
      auto size = Rect(0, 0, grid->m_size.m_width, grid->m_size.m_height);
      if(!viewport) {
        return size;
      }
      auto left = std::max(viewport->get_left(), size.get_left());
      auto top = std::max(viewport->get_top(), size.get_top());
      auto right = std::min(viewport->get_right(), size.get_right());
      auto bottom = std::min(viewport->get_bottom(), size.get_bottom());
      viewport = Rect(left, top, std::max(0.0, right - left),
        std::max(0.0, bottom - top));
    }
    return viewport;
  }

  std::array<std::uint64_t, 6> to_bits(const Matrix& matrix) {
    return std::array<std::uint64_t, 6>({
      std::bit_cast<std::uint64_t>(matrix.m_a),
      std::bit_cast<std::uint64_t>(matrix.m_b),
      std::bit_cast<std::uint64_t>(matrix.m_c),
      std::bit_cast<std::uint64_t>(matrix.m_d),
      std::bit_cast<std::uint64_t>(matrix.m_tx),
      std::bit_cast<std::uint64_t>(matrix.m_ty)});
  }
}

std::optional<Rect> BoundsMeasurement::measure_stroke(const Path& path,
    const StrokeGeometry& stroke, const Matrix& matrix) {
  auto measure = [&] (const auto& outline) -> std::optional<Rect> {
    if(outline.is_empty()) {
      return std::nullopt;
    }
    return get_bounds(outline, matrix);
  };
  if(!active_memo) {
    return measure(outline_stroke(path, stroke, STROKE_TOLERANCE));
  }
  auto& cache = *active_memo->m_cache;
  auto key = make_outline_key(path, stroke);
  if(cache.m_base) {
    if(auto entry = cache.m_base->m_outlines.find(key);
        entry != cache.m_base->m_outlines.end()) {
      return measure(entry->second);
    }
  }
  auto entry = cache.m_outlines.find(key);
  if(entry == cache.m_outlines.end()) {
    auto outline = outline_stroke(path, stroke, STROKE_TOLERANCE);
    auto size = path.get_segments().size() + outline.get_segments().size();
    if(cache.m_outline_size + size > OUTLINE_CAPACITY) {
      cache.m_outlines.clear();
      cache.m_outline_size = 0;
    }
    cache.m_outline_size += size;
    entry =
      cache.m_outlines.emplace(std::move(key), std::move(outline)).first;
  }
  return measure(entry->second);
}

BoundsMeasurement::BoundsMeasurement(const Document& document,
  BoundsType type, const TextMeasurer& measurer, BoundsCache* cache)
  : m_document(&document),
    m_type(type),
    m_measurer(&measurer),
    m_cache(cache),
    m_depth(0),
    m_has_reference(false),
    m_is_probing(false) {}

void BoundsMeasurement::note_reference(const NodeId& id) {
  m_has_reference = true;
  if(!m_cache) {
    return;
  }
  auto current = id;
  for(auto i = 0; i != CHAIN_LIMIT; ++i) {
    if(!m_cache->m_watched.insert(current).second) {
      return;
    }
    auto node = m_document->find(current);
    auto reference = node ? node->get_reference() : nullptr;
    if(!reference) {
      return;
    }
    current = reference->m_source;
  }
}

void BoundsMeasurement::add_child(const NodeId& id, const Matrix& parent,
    int depth, bool is_traced, bool is_background) {
  m_depth = std::max(m_depth, depth);
  if(depth > MAXIMUM_DEPTH || (m_is_probing && m_accumulator.m_bounds)) {
    return;
  }
  auto node = m_document->find(id);
  if(!node) {
    return;
  }
  if(node->get_reference()) {
    note_reference(id);
  }
  auto placement = place(*m_document, *node);
  if(!placement ||
      !is_background && !placement->m_source->m_header.m_is_visible) {
    return;
  }
  auto matrix = parent * placement->m_transform;
  if(!is_traced || m_accumulator.m_record) {
    add_content(*placement->m_source, *placement->m_children, matrix,
      depth + 1, false);
    return;
  }
  if(m_cache->is_dirty(id)) {
    add_content(*placement->m_source, *placement->m_children, matrix,
      depth + 1, true);
    return;
  }
  auto bits = to_bits(matrix);
  if(replay(id, bits, depth)) {
    return;
  }
  record(id, bits, *placement->m_source, *placement->m_children, matrix,
    depth);
}

void BoundsMeasurement::add_content(const Node& source,
    const std::vector<NodeId>& children, const Matrix& matrix, int depth,
    bool is_traced) {
  if(auto artboard = source.get_artboard()) {
    m_accumulator.add(matrix.map(
      Rect(0, 0, artboard->m_frame.m_width, artboard->m_frame.m_height)));
  } else if(auto shape = source.get_shape()) {
    auto path = Path();
    if(auto polygon = std::get_if<PolygonShape>(&shape->m_geometry);
        polygon && m_type == BoundsType::DRAW) {
      auto corners = *polygon;
      corners.m_corner_radius = 0;
      path = to_path(ShapeGeometry(corners));
    } else {
      path = to_path(shape->m_geometry);
    }
    if(!path.is_empty()) {
      add_styled(m_accumulator, m_type, get_bounds(path, matrix),
        shape->m_style, is_open(shape->m_geometry), matrix, &path);
    }
  } else if(auto text = source.get_text()) {
    add_styled(m_accumulator, m_type, matrix.map((*m_measurer)(*text)),
      text->m_style, false, matrix);
  } else if(auto group = source.get_group();
      group && group->m_mask && !group->m_mask->m_shapes.empty()) {
    for(auto& shape : group->m_mask->m_shapes) {
      auto path = to_path(shape.m_geometry);
      if(!path.is_empty()) {
        m_accumulator.add(get_bounds(path, matrix * shape.m_transform));
      }
    }
  } else if(auto group = source.get_group(); group &&
      group->m_scroll_group && m_type != BoundsType::DRAW) {
    auto& scroll = *group->m_scroll_group;
    auto content = measure_inner(children, Matrix(), depth, is_traced);
    if(!content && !children.empty()) {
      content = get_scroll_viewport(scroll);
    }
    if(content) {
      m_accumulator.add(matrix.map(get_scroll_frame(scroll, *content)));
    }
  } else if(auto group = source.get_group(); group &&
      group->m_repeat_grid && m_type != BoundsType::DRAW) {
    measure_inner(children, matrix, depth, is_traced, true);
    if(!children.empty()) {
      auto& size = group->m_repeat_grid->m_size;
      m_accumulator.add(matrix.map(Rect(0, 0, size.m_width, size.m_height)));
    }
  } else if(auto viewport = get_viewport(source);
      viewport && m_type == BoundsType::DRAW) {
    if(auto bounds = measure_inner(children, matrix, depth, is_traced)) {
      auto clip = matrix.map(*viewport);
      auto left = std::max(bounds->get_left(), clip.get_left());
      auto top = std::max(bounds->get_top(), clip.get_top());
      auto right = std::min(bounds->get_right(), clip.get_right());
      auto bottom = std::min(bounds->get_bottom(), clip.get_bottom());
      if(right >= left && bottom >= top) {
        m_accumulator.add(Rect(left, top, right - left, bottom - top));
      }
    }
  } else {
    auto background = m_type == BoundsType::LAYOUT && group &&
      !children.empty() && has_padded_background(*group) ?
      children.front() : NodeId();
    for(auto& child : children) {
      add_child(child, matrix, depth, is_traced, child == background);
    }
  }
}

std::optional<Rect> BoundsMeasurement::measure_inner(
    const std::vector<NodeId>& children, const Matrix& matrix, int depth,
    bool is_traced, bool is_first_only) {
  auto inner = BoundsMeasurement(*m_document, m_type, *m_measurer, m_cache);
  inner.m_depth = m_depth;
  inner.m_is_probing = m_is_probing;
  for(auto& child : children) {
    inner.add_child(child, matrix, depth, is_traced);
    if(is_first_only && inner.m_accumulator.m_bounds) {
      break;
    }
  }
  m_depth = std::max(m_depth, inner.m_depth);
  m_has_reference = m_has_reference || inner.m_has_reference;
  return inner.m_accumulator.m_bounds;
}

bool BoundsMeasurement::replay(
    const NodeId& id, const BoundsCache::MatrixBits& matrix, int depth) {
  auto contribution = m_cache->find_contribution(id, m_type, matrix, depth);
  if(!contribution) {
    return false;
  }
  for(auto& rect : contribution->m_rects) {
    m_accumulator.add(rect);
  }
  m_depth = std::max(m_depth, depth + contribution->m_height);
  m_has_reference = m_has_reference || contribution->m_has_reference;
  return true;
}

void BoundsMeasurement::record(const NodeId& id,
    const BoundsCache::MatrixBits& matrix, const Node& source,
    const std::vector<NodeId>& children, const Matrix& transform,
    int depth) {
  auto rects = std::vector<Rect>();
  auto previous_depth = std::exchange(m_depth, depth);
  auto had_reference = std::exchange(
    m_has_reference, m_document->get(id).get_reference() != nullptr);
  m_accumulator.m_record = &rects;
  add_content(source, children, transform, depth + 1, false);
  m_accumulator.m_record = nullptr;
  if(m_depth <= MAXIMUM_DEPTH) {
    m_cache->store(id, BoundsCache::Contribution(matrix, m_type,
      m_depth - depth, m_has_reference, std::move(rects)));
  }
  m_depth = std::max(m_depth, previous_depth);
  m_has_reference = m_has_reference || had_reference;
}

Rect Rellu::estimate_text_bounds(const Text& text) {
  auto size = text.m_base_style.m_font.m_size;
  if(!text.m_runs.empty()) {
    size = 0;
    for(auto& run : text.m_runs) {
      size = std::max(size, run.m_style.m_font.m_size);
    }
  }
  auto line_height =
    text.m_paragraph_style.m_line_height.value_or(LINE_SPACING * size);
  auto line_count = std::size_t(1);
  auto longest = std::size_t(0);
  auto length = std::size_t(0);
  for(auto character : *text.m_content) {
    if(character == u'\n') {
      ++line_count;
      longest = std::max(longest, length);
      length = 0;
    } else {
      ++length;
    }
  }
  longest = std::max(longest, length);
  if(text.m_layout) {
    auto stored_count = std::size_t(0);
    for(auto& paragraph : (*text.m_layout)->m_paragraphs) {
      stored_count += paragraph.m_lines.size();
    }
    if(stored_count != 0) {
      line_count = stored_count;
    }
  }
  auto height = static_cast<double>(line_count) * line_height;
  if(auto area = std::get_if<AreaFrame>(&text.m_frame)) {
    return Rect(0, 0, area->m_size.m_width, area->m_size.m_height);
  } else if(auto frame = std::get_if<AutoHeightFrame>(&text.m_frame)) {
    return Rect(0, 0, frame->m_width, height);
  }
  auto width = static_cast<double>(longest) * CHARACTER_WIDTH * size;
  auto left = 0.0;
  if(text.m_paragraph_style.m_alignment == TextAlignment::CENTER) {
    left = -width / 2;
  } else if(text.m_paragraph_style.m_alignment == TextAlignment::RIGHT) {
    left = -width;
  }
  auto top = -ASCENT * size;
  return Rect(left, top, width, height);
}

Rect Rellu::get_scroll_viewport(const ScrollGroup& scroll) {
  return Rect(scroll.m_offset.m_x, scroll.m_offset.m_y,
    scroll.m_viewport.m_width, scroll.m_viewport.m_height);
}

Rect Rellu::get_scroll_frame(const ScrollGroup& scroll, const Rect& content) {
  auto frame = content;
  if(scroll.m_direction != ScrollDirection::VERTICAL) {
    frame.m_x = scroll.m_offset.m_x;
    frame.m_width = scroll.m_viewport.m_width;
  }
  if(scroll.m_direction != ScrollDirection::HORIZONTAL) {
    frame.m_y = scroll.m_offset.m_y;
    frame.m_height = scroll.m_viewport.m_height;
  }
  return frame;
}

bool Rellu::has_padded_background(const Group& group) {
  return group.m_padding && group.m_padding->m_is_content_aware &&
    group.m_padding->m_has_background;
}

Matrix Rellu::get_transform(const Document& document, const NodeId& id) {
  auto& node = document.get(id);
  if(auto placement = place(document, node)) {
    return placement->m_transform;
  }
  return node.m_header.m_transform;
}

Matrix Rellu::get_world_transform(const Document& document, const NodeId& id) {
  auto transform = Matrix();
  auto current = id;
  for(auto depth = 0; !current.is_nil() && depth <= MAXIMUM_DEPTH; ++depth) {
    auto node = document.find(current);
    if(!node) {
      break;
    }
    transform = get_transform(document, current) * transform;
    current = node->m_parent;
  }
  return transform;
}

Matrix Rellu::get_parent_transform(
    const Document& document, const NodeId& id) {
  return get_world_transform(document, document.get(id).m_parent);
}

std::optional<Rect> Rellu::get_bounds(const Document& document,
    const NodeId& id, const Matrix& matrix, BoundsType type,
    const TextMeasurer& measurer) {
  auto memo = active_memo;
  while(memo && (memo->m_document != &document ||
      (memo->m_measurer && memo->m_measurer != &measurer))) {
    memo = memo->m_previous;
  }
  auto cache = memo ? memo->m_cache : nullptr;
  auto bits = BoundsCache::MatrixBits();
  if(cache) {
    cache->synchronize(document);
    bits = to_bits(matrix);
    if(auto result = cache->find_result(id, type, bits)) {
      return result->m_bounds;
    }
  }
  auto node = document.find(id);
  if(!node) {
    return std::nullopt;
  }
  auto measurement = BoundsMeasurement(document, type, measurer, cache);
  if(node->get_reference()) {
    measurement.note_reference(id);
  }
  auto placement = place(document, *node);
  if(!placement) {
    return std::nullopt;
  }
  measurement.add_content(*placement->m_source, *placement->m_children,
    matrix, 0, cache && cache->is_dirty(id));
  if(cache) {
    cache->store(id, BoundsCache::Result(bits, type,
      measurement.m_has_reference, measurement.m_accumulator.m_bounds));
  }
  return measurement.m_accumulator.m_bounds;
}

std::vector<Rect> Rellu::get_part_bounds(const Document& document,
    const NodeId& id, const Matrix& parent, BoundsType type,
    const TextMeasurer& measurer) {
  auto parts = std::vector<Rect>();
  auto measurement = BoundsMeasurement(document, type, measurer, nullptr);
  measurement.m_accumulator.m_record = &parts;
  measurement.add_child(id, parent, 0, false);
  return parts;
}

std::optional<Rect> Rellu::get_content_bounds(const Document& document,
    const NodeId& id, BoundsType type, const TextMeasurer& measurer) {
  auto node = document.find(id);
  if(!node) {
    return std::nullopt;
  }
  auto placement = place(document, *node);
  if(!placement) {
    return std::nullopt;
  }
  auto measurement = BoundsMeasurement(document, type, measurer, nullptr);
  for(auto& child : *placement->m_children) {
    measurement.add_child(child, Matrix(), 0, false);
  }
  return measurement.m_accumulator.m_bounds;
}

Rect Rellu::get_styled_bounds(const Path& path, const Style& style,
    bool is_open, const Matrix& matrix, BoundsType type) {
  auto accumulator = Accumulator();
  add_styled(
    accumulator, type, get_bounds(path, matrix), style, is_open, matrix, &path);
  return *accumulator.m_bounds;
}

std::optional<Rect> Rellu::get_local_bounds(const Document& document,
    const NodeId& id, BoundsType type, const TextMeasurer& measurer) {
  return get_bounds(document, id, Matrix(), type, measurer);
}

bool Rellu::has_local_bounds(const Document& document, const NodeId& id,
    BoundsType type, const TextMeasurer& measurer) {
  if(type == BoundsType::DRAW) {
    return get_local_bounds(document, id, type, measurer).has_value();
  }
  auto node = document.find(id);
  if(!node) {
    return false;
  }
  auto placement = place(document, *node);
  if(!placement) {
    return false;
  }
  auto measurement = BoundsMeasurement(document, type, measurer, nullptr);
  measurement.m_is_probing = true;
  measurement.add_content(*placement->m_source, *placement->m_children,
    Matrix(), 0, false);
  return measurement.m_accumulator.m_bounds.has_value();
}

std::optional<Rect> Rellu::get_world_bounds(const Document& document,
    const NodeId& id, BoundsType type, const TextMeasurer& measurer) {
  if(!document.find(id)) {
    return std::nullopt;
  }
  return get_bounds(
    document, id, get_world_transform(document, id), type, measurer);
}

std::optional<Rect> Rellu::get_world_bounds(const Document& document,
    const std::vector<NodeId>& nodes, BoundsType type,
    const TextMeasurer& measurer) {
  auto accumulator = Accumulator();
  for(auto& id : nodes) {
    if(auto bounds = get_world_bounds(document, id, type, measurer)) {
      accumulator.add(*bounds);
    }
  }
  return accumulator.m_bounds;
}

BoundsCache::BoundsCache()
  : m_document(nullptr),
    m_base(nullptr),
    m_position(0),
    m_size(0),
    m_outline_size(0) {}

void BoundsCache::clear() {
  clear_measurements();
  m_outlines.clear();
  m_outline_size = 0;
}

void BoundsCache::clear_measurements() {
  m_document = nullptr;
  m_position = 0;
  m_entries.clear();
  m_dirty.clear();
  m_referencing.clear();
  m_watched.clear();
  m_size = 0;
}

bool BoundsCache::is_dirty(const NodeId& id) const {
  return m_dirty.contains(id) || m_base && m_base->is_dirty(id);
}

const BoundsCache::Result* BoundsCache::find_result(const NodeId& id,
    BoundsType type, const MatrixBits& matrix) const {
  if(auto entries = m_entries.find(id); entries != m_entries.end()) {
    for(auto& result : entries->second.m_results) {
      if(result.m_type == type && result.m_matrix == matrix) {
        return &result;
      }
    }
  }
  return m_base ? m_base->find_result(id, type, matrix) : nullptr;
}

const BoundsCache::Contribution* BoundsCache::find_contribution(
    const NodeId& id, BoundsType type, const MatrixBits& matrix,
    int depth) const {
  if(auto entries = m_entries.find(id); entries != m_entries.end()) {
    for(auto& contribution : entries->second.m_contributions) {
      if(contribution.m_type == type && contribution.m_matrix == matrix &&
          depth + contribution.m_height <= MAXIMUM_DEPTH) {
        return &contribution;
      }
    }
  }
  return m_base ? m_base->find_contribution(id, type, matrix, depth) : nullptr;
}

void BoundsCache::synchronize(const Document& document) {
  auto count = document.get_modification_count();
  if(m_document == &document && m_position == count) {
    return;
  }
  auto modified = m_document == &document ?
    document.get_modified_since(m_position) : std::nullopt;
  if(!modified) {
    clear_measurements();
    m_document = &document;
    m_position = count;
    return;
  }
  m_position = count;
  if(m_dirty.size() > DIRTY_CAPACITY) {
    m_dirty.clear();
  }
  auto visited = std::unordered_set<NodeId>();
  for(auto& id : *modified) {
    auto current = id;
    for(auto depth = 0; depth <= MAXIMUM_DEPTH; ++depth) {
      if(!visited.insert(current).second) {
        break;
      }
      erase(current);
      m_dirty.insert(current);
      if(m_watched.contains(current)) {
        erase_references();
      }
      auto node = document.find(current);
      if(!node || node->m_parent.is_nil()) {
        break;
      }
      current = node->m_parent;
    }
  }
}

void BoundsCache::store(const NodeId& id, Result result) {
  if(++m_size > CACHE_CAPACITY) {
    m_entries.clear();
    m_referencing.clear();
    m_size = 1;
  }
  if(result.m_has_reference) {
    m_referencing.insert(id);
  }
  auto& results = m_entries[id].m_results;
  if(results.size() == ENTRY_LIMIT) {
    results.erase(results.begin());
    --m_size;
  }
  results.push_back(std::move(result));
}

void BoundsCache::store(const NodeId& id, Contribution contribution) {
  auto size = contribution.m_rects.size() + 1;
  m_size += size;
  if(m_size > CACHE_CAPACITY) {
    m_entries.clear();
    m_referencing.clear();
    m_size = size;
  }
  if(contribution.m_has_reference) {
    m_referencing.insert(id);
  }
  auto& contributions = m_entries[id].m_contributions;
  if(contributions.size() == ENTRY_LIMIT) {
    m_size -= contributions.front().m_rects.size() + 1;
    contributions.erase(contributions.begin());
  }
  contributions.push_back(std::move(contribution));
}

void BoundsCache::erase(const NodeId& id) {
  auto entries = m_entries.find(id);
  if(entries == m_entries.end()) {
    return;
  }
  m_size -= entries->second.m_results.size();
  for(auto& contribution : entries->second.m_contributions) {
    m_size -= contribution.m_rects.size() + 1;
  }
  m_entries.erase(entries);
}

void BoundsCache::erase_references() {
  for(auto& id : m_referencing) {
    erase(id);
  }
  m_referencing.clear();
  m_watched.clear();
}

SharedBounds::SharedBounds(const Document& document)
    : m_cache(nullptr) {
  for(auto memo = active_memo; memo; memo = memo->m_previous) {
    if(memo->m_document == &document) {
      memo->m_cache->synchronize(document);
      m_cache = memo->m_cache;
      return;
    }
  }
}

BoundsMemo::BoundsMemo(const Document& document)
    : m_document(&document),
      m_cache(&m_own_cache),
      m_measurer(nullptr),
      m_previous(active_memo) {
  active_memo = this;
}

BoundsMemo::BoundsMemo(const Document& document, BoundsCache& cache)
    : m_document(&document),
      m_cache(&cache),
      m_measurer(nullptr),
      m_previous(active_memo) {
  active_memo = this;
}

BoundsMemo::BoundsMemo(const Document& document, BoundsCache& cache,
    const TextMeasurer& measurer)
    : m_document(&document),
      m_cache(&cache),
      m_measurer(&measurer),
      m_previous(active_memo) {
  active_memo = this;
}

BoundsMemo::BoundsMemo(const Document& document, const SharedBounds& shared)
    : BoundsMemo(document) {
  m_own_cache.m_base = shared.m_cache;
}

BoundsMemo::~BoundsMemo() {
  active_memo = m_previous;
}

void Rellu::measure_nodes(const Document& document, std::size_t count,
    const TextMeasurer& measurer, const std::function<
      void (std::size_t, const TextMeasurer&)>& measure) {
  constexpr auto MINIMUM_COUNT = std::size_t(8);
  constexpr auto CHUNK_COUNT = std::size_t(32);
  constexpr auto MAXIMUM_CHUNK = std::size_t(16);
  constexpr auto SERIAL_TIME = std::chrono::microseconds(50);
  if(count < MINIMUM_COUNT) {
    for(auto i = std::size_t(0); i != count; ++i) {
      measure(i, measurer);
    }
    return;
  }
  auto bounds = SharedBounds(document);
  auto first = std::size_t(0);
  {
    auto memo = BoundsMemo(document, bounds);
    auto end = std::chrono::steady_clock::now() + SERIAL_TIME;
    while(first != count && std::chrono::steady_clock::now() < end) {
      measure(first, measurer);
      ++first;
    }
  }
  if(first == count) {
    return;
  }
  auto mutex = std::mutex();
  auto error = std::exception_ptr();
  auto run = [&] (std::size_t count, auto measure_chunk) {
    auto size =
      std::clamp(count / CHUNK_COUNT, std::size_t(1), MAXIMUM_CHUNK);
    auto starts = std::vector<std::size_t>();
    for(auto i = std::size_t(0); i < count; i += size) {
      starts.push_back(i);
    }
    std::for_each(std::execution::par, starts.begin(), starts.end(),
      [&] (auto start) {
        try {
          measure_chunk(start, std::min(start + size, count));
        } catch(const std::exception&) {
          auto lock = std::lock_guard(mutex);
          error = std::current_exception();
        }
      });
    if(error) {
      std::rethrow_exception(error);
    }
  };
  auto texts = std::unordered_map<const Text*, Rect>();
  auto remaining = std::vector<std::size_t>();
  run(count - first, [&] (auto start, auto end) {
    auto found = std::vector<const Text*>();
    auto collector = TextMeasurer([&] (const auto& text) {
      found.push_back(&text);
      return Rect();
    });
    auto memo = std::optional<BoundsMemo>();
    memo.emplace(document, bounds);
    for(auto i = first + start; i != first + end; ++i) {
      measure(i, collector);
      if(!found.empty()) {
        memo.emplace(document, bounds);
        auto lock = std::lock_guard(mutex);
        for(auto& text : found) {
          texts.emplace(text, Rect());
        }
        remaining.push_back(i);
        found.clear();
      }
    }
  });
  if(remaining.empty()) {
    return;
  }
  for(auto& text : texts) {
    text.second = measurer(*text.first);
  }
  auto shared_measurer = TextMeasurer([&] (const auto& text) {
    if(auto entry = texts.find(&text); entry != texts.end()) {
      return entry->second;
    }
    auto lock = std::lock_guard(mutex);
    return measurer(text);
  });
  run(remaining.size(), [&] (auto start, auto end) {
    auto memo = BoundsMemo(document, bounds);
    for(auto i = start; i != end; ++i) {
      measure(remaining[i], shared_measurer);
    }
  });
}

Matrix Rellu::make_rect_mapping(const Rect& from, const Rect& to) {
  auto x_scale = 1.0;
  if(std::abs(from.m_width) >= MINIMUM_EXTENT) {
    x_scale = to.m_width / from.m_width;
  }
  auto y_scale = 1.0;
  if(std::abs(from.m_height) >= MINIMUM_EXTENT) {
    y_scale = to.m_height / from.m_height;
  }
  return Matrix(x_scale, 0, 0, y_scale, to.m_x - x_scale * from.m_x,
    to.m_y - y_scale * from.m_y);
}

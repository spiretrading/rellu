#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/ResponsiveResize.hpp"
#include "Rellu/Commands/ScrollGroupCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Localization/Localization.hpp"

using namespace Rellu;

namespace {
  constexpr auto MINIMUM_VIEWPORT = 2.0;
  constexpr auto EDGE_INSET = 0.05;
  constexpr auto ADJUSTMENT_THRESHOLD = 0.5;
  constexpr auto MAXIMUM_DEPTH = 256;
  constexpr auto LEFT = std::size_t(0);
  constexpr auto TOP = std::size_t(1);
  constexpr auto RIGHT = std::size_t(2);
  constexpr auto BOTTOM = std::size_t(3);

  using Edges = std::array<double, 4>;

  struct Axes {
    bool m_is_horizontal;
    bool m_is_vertical;
  };

  struct Fit {
    ScrollGroup m_scroll;
    Rect m_content;
    Matrix m_world;
    double m_angle;
    double m_radians;
    Axes m_axes;
    Edges m_target;
  };

  enum class Attempt : unsigned char {
    CONTINUE,
    SUCCESS,
    FAILURE
  };

  bool is_horizontal(ScrollDirection direction) {
    return direction != ScrollDirection::VERTICAL;
  }

  bool is_vertical(ScrollDirection direction) {
    return direction != ScrollDirection::HORIZONTAL;
  }

  bool is_tree_root(const Document& document, const NodeId& id) {
    return document.get(id).m_parent.is_nil() && !document.is_on_canvas(id);
  }

  double round_half_up(double value) {
    return std::floor(value + 0.5);
  }

  Edges to_edges(const Rect& rect) {
    return Edges({rect.get_left(), rect.get_top(), rect.get_right(),
      rect.get_bottom()});
  }

  Rect to_rect(const Edges& edges) {
    return Rect(edges[LEFT], edges[TOP], edges[RIGHT] - edges[LEFT],
      edges[BOTTOM] - edges[TOP]);
  }

  std::optional<Edges> get_excess(const Edges& edges, const Edges& bound) {
    if(!(edges[RIGHT] > bound[LEFT] && edges[LEFT] < bound[RIGHT] &&
        edges[BOTTOM] > bound[TOP] && edges[TOP] < bound[BOTTOM])) {
      return std::nullopt;
    }
    return Edges({bound[LEFT] - edges[LEFT], bound[TOP] - edges[TOP],
      edges[RIGHT] - bound[RIGHT], edges[BOTTOM] - bound[BOTTOM]});
  }

  bool contains(const Edges& outer, const Edges& inner) {
    auto excess = get_excess(outer, inner);
    return excess && std::all_of(excess->begin(), excess->end(),
      [] (const auto& value) { return value >= 0; });
  }

  bool requires_adjusting(double excess) {
    return excess >= ADJUSTMENT_THRESHOLD;
  }

  std::size_t get_secondary(std::size_t edge) {
    return (edge + 3) % 4;
  }

  bool is_leading(std::size_t edge) {
    return edge == LEFT || edge == TOP;
  }

  double get_rotation_degrees(const Matrix& matrix) {
    auto across = std::hypot(matrix.m_a, matrix.m_c);
    auto down = std::hypot(matrix.m_b, matrix.m_d);
    auto sine = -matrix.m_c / across;
    auto cosine = matrix.m_d / down;
    if(cosine < 0) {
      auto angle = std::acos(cosine) * 180 / std::numbers::pi;
      if(sine < 0) {
        return 360 - angle;
      }
      return angle;
    }
    return std::asin(sine) * 180 / std::numbers::pi;
  }

  int get_quadrant(double angle) {
    return static_cast<int>(std::floor(std::fmod(angle, 360) / 90));
  }

  Edges rotate_edges(const Edges& edges, double angle) {
    auto shift = -get_quadrant(angle);
    if(shift == 0) {
      return edges;
    }
    auto rotated = Edges();
    for(auto edge = std::size_t(0); edge != edges.size(); ++edge) {
      auto target = static_cast<std::size_t>(
        ((static_cast<int>(edge) + shift) % 4 + 4) % 4);
      if(is_leading(edge) == is_leading(target)) {
        rotated[target] = edges[edge];
      } else {
        rotated[target] = -edges[edge];
      }
    }
    return rotated;
  }

  Axes rotate_axes(Axes axes, double angle) {
    if(get_quadrant(angle) % 2 == 0) {
      return axes;
    }
    return Axes(axes.m_is_vertical, axes.m_is_horizontal);
  }

  double divide(double value, double divisor) {
    if(divisor == 0) {
      return std::numeric_limits<double>::infinity();
    }
    return value / divisor;
  }

  bool is_enabled(const Fit& fit, std::size_t edge) {
    if(edge == LEFT || edge == RIGHT) {
      return fit.m_axes.m_is_horizontal;
    }
    return fit.m_axes.m_is_vertical;
  }

  double get_span(const ScrollGroup& scroll, std::size_t edge) {
    if(edge == LEFT || edge == RIGHT) {
      return scroll.m_viewport.m_width;
    }
    return scroll.m_viewport.m_height;
  }

  void move_edge(ScrollGroup& scroll, std::size_t edge, double distance) {
    if(edge == LEFT || edge == RIGHT) {
      if(edge == LEFT) {
        scroll.m_offset.m_x += distance;
      }
      scroll.m_viewport.m_width =
        std::max(scroll.m_viewport.m_width - distance, MINIMUM_VIEWPORT);
    } else {
      if(edge == TOP) {
        scroll.m_offset.m_y += distance;
      }
      scroll.m_viewport.m_height =
        std::max(scroll.m_viewport.m_height - distance, MINIMUM_VIEWPORT);
    }
  }

  Edges get_current(const Fit& fit) {
    return rotate_edges(to_edges(fit.m_world.map(
      get_scroll_frame(fit.m_scroll, fit.m_content))), fit.m_angle);
  }

  int compare_edges(const Fit& fit, std::size_t first, std::size_t second) {
    auto is_first_enabled = is_enabled(fit, first);
    auto is_second_enabled = is_enabled(fit, second);
    if(is_first_enabled && !is_second_enabled) {
      return -1;
    } else if(is_second_enabled && !is_first_enabled) {
      return 1;
    } else if(first == BOTTOM && second == LEFT) {
      return -1;
    } else if(first == LEFT && second == BOTTOM) {
      return 1;
    }
    return (first > second) - (first < second);
  }

  void sort_edges(const Fit& fit, std::vector<std::size_t>& edges) {
    if(edges.size() < 2) {
      return;
    }
    auto run = std::size_t(2);
    auto is_descending = compare_edges(fit, edges[1], edges[0]) < 0;
    for(; run != edges.size(); ++run) {
      auto order = compare_edges(fit, edges[run], edges[run - 1]);
      if(is_descending ? order >= 0 : order < 0) {
        break;
      }
    }
    if(is_descending) {
      std::reverse(edges.begin(), edges.begin() + run);
    }
    for(auto start = run; start < edges.size(); ++start) {
      auto pivot = edges[start];
      auto low = std::size_t(0);
      auto high = start;
      while(low < high) {
        auto middle = low + (high - low) / 2;
        if(compare_edges(fit, pivot, edges[middle]) < 0) {
          high = middle;
        } else {
          low = middle + 1;
        }
      }
      std::rotate(edges.begin() + low, edges.begin() + start,
        edges.begin() + start + 1);
    }
  }

  std::vector<std::size_t> prioritize(const Fit& fit, const Edges& excess) {
    auto edges = std::vector<std::size_t>();
    for(auto edge : {LEFT, TOP, RIGHT, BOTTOM}) {
      if(requires_adjusting(excess[edge])) {
        edges.push_back(edge);
      }
    }
    sort_edges(fit, edges);
    return edges;
  }

  Attempt attempt_scale(Fit& fit, std::size_t edge, const Edges& current,
      const Edges& excess) {
    auto secondary = get_secondary(edge);
    auto primary_reach = divide(excess[edge], std::cos(fit.m_radians));
    auto secondary_reach = divide(excess[edge], std::sin(fit.m_radians));
    if(primary_reach < get_span(fit.m_scroll, edge) ||
        secondary_reach < get_span(fit.m_scroll, secondary)) {
      return Attempt::CONTINUE;
    } else if(!is_enabled(fit, edge) || !is_enabled(fit, secondary)) {
      return Attempt::FAILURE;
    }
    auto opposite = (edge + 2) % 4;
    auto ratio = std::abs((fit.m_target[opposite] - fit.m_target[edge]) /
      (current[opposite] - current[edge]));
    move_edge(fit.m_scroll, edge,
      round_half_up(get_span(fit.m_scroll, edge) * (1 - ratio)));
    move_edge(fit.m_scroll, secondary,
      round_half_up(get_span(fit.m_scroll, secondary) * (1 - ratio)));
    return Attempt::SUCCESS;
  }

  std::optional<std::size_t> attempt_edge(Fit& fit, std::size_t edge,
      const Edges& excess, const std::array<bool, 4>& used) {
    auto secondary = get_secondary(edge);
    auto is_primary_free = is_enabled(fit, edge) && !used[edge];
    auto is_secondary_free = is_enabled(fit, secondary) && !used[secondary];
    if(!is_primary_free && !is_secondary_free) {
      return std::nullopt;
    }
    auto primary_reach = divide(excess[edge], std::cos(fit.m_radians));
    auto secondary_reach = divide(excess[edge], std::sin(fit.m_radians));
    auto choice = std::optional<std::size_t>();
    auto reach = std::numeric_limits<double>::infinity();
    if(is_primary_free && primary_reach < get_span(fit.m_scroll, edge)) {
      choice = edge;
      reach = primary_reach;
    }
    if(fit.m_radians != 0 && is_secondary_free &&
        secondary_reach < get_span(fit.m_scroll, secondary) &&
        secondary_reach < reach) {
      choice = secondary;
      reach = secondary_reach;
    }
    if(!choice) {
      return std::nullopt;
    }
    move_edge(fit.m_scroll, *choice, round_half_up(reach));
    return choice;
  }

  bool fit_edges(Fit& fit) {
    auto current = get_current(fit);
    auto excess = get_excess(current, fit.m_target);
    if(!excess) {
      return false;
    }
    auto order = prioritize(fit, *excess);
    for(auto edge : order) {
      auto attempt = attempt_scale(fit, edge, current, *excess);
      if(attempt == Attempt::SUCCESS) {
        return true;
      } else if(attempt == Attempt::FAILURE) {
        return false;
      }
    }
    auto used = std::array<bool, 4>();
    auto is_adjusted = false;
    for(auto edge : order) {
      if(!excess) {
        break;
      } else if(!requires_adjusting((*excess)[edge])) {
        continue;
      }
      if(auto moved = attempt_edge(fit, edge, *excess, used)) {
        used[*moved] = true;
        is_adjusted = true;
      }
      current = get_current(fit);
      excess = get_excess(current, fit.m_target);
      if(contains(fit.m_target, current)) {
        break;
      }
    }
    return is_adjusted;
  }

  void inset_viewport(ScrollGroup& scroll, Axes axes) {
    if(axes.m_is_horizontal) {
      auto inset = round_half_up(EDGE_INSET * scroll.m_viewport.m_width);
      scroll.m_offset.m_x += inset;
      scroll.m_viewport.m_width -= 2 * inset;
    }
    if(axes.m_is_vertical) {
      auto inset = round_half_up(EDGE_INSET * scroll.m_viewport.m_height);
      scroll.m_offset.m_y += inset;
      scroll.m_viewport.m_height -= 2 * inset;
    }
  }

  Rect exclude(const Rect& target, const Rect& obstacle, Axes axes) {
    auto edges = to_edges(target);
    auto other = to_edges(obstacle);
    auto excess = get_excess(edges, other);
    if(!excess) {
      return target;
    }
    auto moves = Edges();
    if(axes.m_is_horizontal) {
      if((*excess)[RIGHT] > 0) {
        moves[LEFT] = std::max(other[RIGHT] - edges[LEFT], 0.0);
      }
      if((*excess)[LEFT] > 0) {
        moves[RIGHT] = std::min(other[LEFT] - edges[RIGHT], 0.0);
      }
    }
    if(axes.m_is_vertical) {
      if((*excess)[BOTTOM] > 0) {
        moves[TOP] = std::max(other[BOTTOM] - edges[TOP], 0.0);
      }
      if((*excess)[TOP] > 0) {
        moves[BOTTOM] = std::min(other[TOP] - edges[BOTTOM], 0.0);
      }
    }
    auto half_width = (edges[RIGHT] - edges[LEFT]) / 2;
    auto half_height = (edges[BOTTOM] - edges[TOP]) / 2;
    auto limits = Edges({half_width, half_height, half_width, half_height});
    auto choice = std::optional<std::size_t>();
    auto smallest = std::numeric_limits<double>::infinity();
    for(auto edge : {BOTTOM, RIGHT, TOP, LEFT}) {
      auto magnitude = std::abs(moves[edge]);
      if(magnitude != 0 && magnitude < limits[edge] && magnitude < smallest) {
        smallest = magnitude;
        choice = edge;
      }
    }
    if(choice) {
      edges[*choice] += moves[*choice];
    }
    return to_rect(edges);
  }

  bool is_padded(const Group& group) {
    if(group.m_stack) {
      return group.m_stack->m_padding != Margins();
    } else if(group.m_padding && group.m_padding->m_is_content_aware) {
      return group.m_padding->m_padding != Margins();
    }
    return false;
  }

  std::optional<Rect> get_obstacle(const Document& document,
      const NodeId& container, const NodeId& id,
      const TextMeasurer& measurer) {
    auto header = find_rendered_header(document, id);
    if(!header || !header->m_is_visible) {
      return std::nullopt;
    }
    if(auto node = document.find(container)) {
      if(auto group = node->get_group();
          group && (group->m_mask || is_padded(*group))) {
        return get_world_bounds(
          document, container, BoundsType::GEOMETRY, measurer);
      }
    }
    return get_world_bounds(document, id, BoundsType::GEOMETRY, measurer);
  }

  bool is_divisible(const Node& node) {
    auto group = node.get_group();
    return group && !group->m_repeat_grid && !group->m_scroll_group &&
      !get_instance_role(node);
  }

  Rect exclude_layers(const Document& document, const NodeId& container,
      const NodeId& id, const Rect& target, Axes axes,
      const TextMeasurer& measurer, int depth) {
    auto& node = document.get(id);
    if(depth == MAXIMUM_DEPTH || !is_divisible(node)) {
      if(auto obstacle = get_obstacle(document, container, id, measurer)) {
        return exclude(target, *obstacle, axes);
      }
      return target;
    } else if(!node.m_header.m_is_visible) {
      return target;
    }
    auto remainder = target;
    for(auto child = node.m_children.rbegin();
        child != node.m_children.rend(); ++child) {
      remainder = exclude_layers(
        document, id, *child, remainder, axes, measurer, depth + 1);
    }
    return remainder;
  }

  NodeId find_outermost_instance(const Document& document, const NodeId& id) {
    auto outermost = NodeId();
    for(auto instance = find_instance(document, id); !instance.is_nil();
        instance = find_instance(
          document, document.get(instance).m_parent)) {
      outermost = instance;
    }
    return outermost;
  }

  Rect crop_target(const Document& document, const NodeId& id,
      const Rect& bounds, Axes axes, const TextMeasurer& measurer) {
    auto target = bounds;
    if(auto artboard = find_artboard(document, id); !artboard.is_nil()) {
      auto& frame = document.get(artboard).get_artboard()->m_frame;
      if(target.get_right() >= frame.get_left() &&
          target.get_left() <= frame.get_right() &&
          target.get_bottom() >= frame.get_top() &&
          target.get_top() <= frame.get_bottom()) {
        auto left = std::max(target.get_left(), frame.get_left());
        auto top = std::max(target.get_top(), frame.get_top());
        target = Rect(left, top,
          std::min(target.get_right(), frame.get_right()) - left,
          std::min(target.get_bottom(), frame.get_bottom()) - top);
      }
    }
    auto child = find_outermost_instance(document, id);
    if(child.is_nil()) {
      child = id;
    }
    for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
      auto parent = document.get(child).m_parent;
      if(parent.is_nil() && !document.is_on_canvas(child)) {
        break;
      }
      auto& siblings = document.get_children(parent);
      for(auto sibling = siblings.rbegin();
          sibling != siblings.rend() && *sibling != child; ++sibling) {
        target = exclude_layers(
          document, parent, *sibling, target, axes, measurer, 0);
      }
      if(parent.is_nil()) {
        break;
      }
      child = parent;
    }
    return target;
  }

  void fit_viewport(const Document& document, const NodeId& id,
      ScrollGroup& scroll, const Rect& content, Axes axes,
      const TextMeasurer& measurer) {
    if(!axes.m_is_horizontal && !axes.m_is_vertical) {
      return;
    }
    auto world = get_world_transform(document, id);
    auto angle = get_rotation_degrees(world);
    auto bounds = world.map(get_scroll_frame(scroll, content));
    auto target = crop_target(
      document, id, bounds, rotate_axes(axes, angle), measurer);
    auto normalized = std::fmod(angle < 0 ? 360 + angle : angle, 90);
    auto fit = Fit(scroll, content, world, angle,
      normalized / 180 * std::numbers::pi, axes,
      rotate_edges(to_edges(target), angle));
    if(!fit_edges(fit)) {
      inset_viewport(fit.m_scroll, axes);
    }
    scroll = fit.m_scroll;
  }

  void shift_origin(const Document& document, Transaction& transaction,
      const NodeId& id, Point shift) {
    if(shift == Point(0, 0)) {
      return;
    }
    set_transform(document, transaction, id, get_transform(document, id) *
      make_translation(shift.m_x, shift.m_y));
    auto children = document.get(id).m_children;
    for(auto& child : children) {
      set_transform(document, transaction, child, make_translation(
        -shift.m_x, -shift.m_y) * get_transform(document, child));
    }
  }

  void clear_constraints(const Document& document, Transaction& transaction,
      const NodeId& id, int depth) {
    auto& node = document.get(id);
    if(depth > MAXIMUM_DEPTH || node.get_reference() ||
        get_instance_role(node)) {
      return;
    }
    auto& constraints = node.m_header.m_constraints;
    if(!constraints.m_is_custom) {
      auto cleared = Constraints();
      cleared.m_is_enabled = constraints.m_is_enabled;
      if(cleared != constraints) {
        auto header = node.m_header;
        header.m_constraints = cleared;
        transaction.replace_header(std::move(header));
      }
    }
    auto children = document.get(id).m_children;
    for(auto& child : children) {
      clear_constraints(document, transaction, child, depth + 1);
    }
  }

  void constrain(const Document& document, Transaction& transaction,
      const NodeId& id, const TextMeasurer& measurer) {
    auto constraints = infer_scroll_group_constraints(document, id, measurer);
    if(constraints != document.get(id).m_header.m_constraints) {
      auto header = document.get(id).m_header;
      header.m_constraints = constraints;
      transaction.replace_header(std::move(header));
    }
    auto children = document.get(id).m_children;
    for(auto& child : children) {
      clear_constraints(document, transaction, child, 0);
    }
  }

  void set_direction(const Document& document, Transaction& transaction,
      const NodeId& id, ScrollDirection direction, bool is_created,
      const TextMeasurer& measurer) {
    auto group = *document.get(id).get_group();
    auto content = get_content_bounds(document, id, BoundsType::VISUAL,
      measurer).value_or(Rect(0, 0, 0, 0));
    auto scroll = ScrollGroup();
    auto was_horizontal = false;
    auto was_vertical = false;
    if(group.m_scroll_group) {
      scroll = *group.m_scroll_group;
      was_horizontal = is_horizontal(scroll.m_direction);
      was_vertical = is_vertical(scroll.m_direction);
    }
    scroll.m_direction = direction;
    auto axes = Axes(is_horizontal(direction) && !was_horizontal,
      is_vertical(direction) && !was_vertical);
    auto shift = Point(0, 0);
    if(is_created || axes.m_is_horizontal) {
      shift.m_x = content.m_x;
    }
    if(is_created || axes.m_is_vertical) {
      shift.m_y = content.m_y;
    }
    if(axes.m_is_horizontal || !is_horizontal(direction)) {
      scroll.m_offset.m_x = 0;
      scroll.m_viewport.m_width =
        is_horizontal(direction) ? content.m_width : 0;
    }
    if(axes.m_is_vertical || !is_vertical(direction)) {
      scroll.m_offset.m_y = 0;
      scroll.m_viewport.m_height =
        is_vertical(direction) ? content.m_height : 0;
    }
    shift_origin(document, transaction, id, shift);
    content.m_x -= shift.m_x;
    content.m_y -= shift.m_y;
    fit_viewport(document, id, scroll, content, axes, measurer);
    group.m_scroll_group = scroll;
    transaction.replace_payload(id, std::move(group));
    constrain(document, transaction, id, measurer);
  }
}

bool Rellu::is_scroll_group(const Document& document, const NodeId& id) {
  auto node = document.find(id);
  return node && node->get_group() && node->get_group()->m_scroll_group;
}

ScrollGroupCommand::ScrollGroupCommand(std::vector<NodeId> nodes,
  ScrollDirection direction, TextMeasurer measurer) noexcept
  : m_nodes(std::move(nodes)),
    m_direction(direction),
    m_measurer(std::move(measurer)) {}

const NodeId& ScrollGroupCommand::get_group() const {
  return m_group;
}

std::string ScrollGroupCommand::get_label() const {
  if(m_direction == ScrollDirection::HORIZONTAL) {
    return "Horizontal Scroll";
  } else if(m_direction == ScrollDirection::VERTICAL) {
    return "Vertical Scroll";
  }
  return "Horizontal & Vertical Scroll";
}

void ScrollGroupCommand::apply(
    const Document& document, Transaction& transaction) {
  m_group = NodeId();
  m_selection = std::nullopt;
  m_unedited_mains.clear();
  auto nodes = get_top_level(document, m_nodes);
  if(nodes.empty()) {
    throw std::invalid_argument("There is nothing to scroll.");
  }
  if(nodes.size() == 1 && is_scroll_group(document, nodes.front())) {
    auto& id = nodes.front();
    if(document.get(id).get_group()->m_scroll_group->m_direction ==
        m_direction) {
      auto ungroup = UngroupCommand(nodes, "Ungroup", m_measurer);
      ungroup.apply(document, transaction);
      m_selection = ungroup.get_selection();
      return;
    }
    m_group = id;
    set_direction(
      document, transaction, m_group, m_direction, false, m_measurer);
    return;
  }
  auto group = GroupCommand(std::move(nodes), make_node_name(document,
    std::string(localize("name", "Scroll Group")) + ' '), m_measurer);
  if(m_container) {
    group.set_container(*m_container);
  }
  group.apply(document, transaction);
  m_group = group.get_group();
  m_unedited_mains = group.get_unedited_mains();
  set_direction(document, transaction, m_group, m_direction, true, m_measurer);
  m_selection = std::vector{m_group};
}

void ScrollGroupCommand::set_container(const NodeId& container) {
  m_container = container;
}

std::optional<std::vector<NodeId>> ScrollGroupCommand::get_selection() const {
  return m_selection;
}

std::vector<NodeId> ScrollGroupCommand::get_unedited_mains() const {
  return m_unedited_mains;
}

SetScrollViewportCommand::SetScrollViewportCommand(
  const NodeId& group, const Rect& viewport) noexcept
  : m_group(group),
    m_viewport(viewport) {}

std::string SetScrollViewportCommand::get_label() const {
  return "Resize Scroll Group";
}

void SetScrollViewportCommand::apply(
    const Document& document, Transaction& transaction) {
  if(!is_scroll_group(document, m_group)) {
    throw std::invalid_argument("The node is not a scroll group.");
  }
  auto group = *document.get(m_group).get_group();
  auto& scroll = *group.m_scroll_group;
  if(is_horizontal(scroll.m_direction)) {
    scroll.m_offset.m_x = m_viewport.m_x;
    scroll.m_viewport.m_width = m_viewport.m_width;
  }
  if(is_vertical(scroll.m_direction)) {
    scroll.m_offset.m_y = m_viewport.m_y;
    scroll.m_viewport.m_height = m_viewport.m_height;
  }
  if(group != *document.get(m_group).get_group()) {
    transaction.replace_payload(m_group, std::move(group));
  }
}

void Rellu::add_scroll_group_commands(
    CommandRegistry& registry, TextMeasurer measurer) {
  for(auto [name, direction] : {
      std::pair("object.scroll_group.horizontal", ScrollDirection::HORIZONTAL),
      std::pair("object.scroll_group.vertical", ScrollDirection::VERTICAL),
      std::pair("object.scroll_group.panning", ScrollDirection::PANNING)}) {
    registry.add(name, [=] (const auto& document,
        const auto& targets) -> std::unique_ptr<Command> {
      auto nodes = get_top_level(document, targets);
      std::erase_if(nodes, [&] (const auto& id) {
        return is_tree_root(document, id);
      });
      if(nodes.empty() || std::any_of(nodes.begin(), nodes.end(),
          [&] (const auto& id) { return document.get(id).get_artboard(); })) {
        return nullptr;
      }
      return std::make_unique<ScrollGroupCommand>(
        std::move(nodes), direction, measurer);
    }, CommandScope::WHOLE_MAINS);
  }
}

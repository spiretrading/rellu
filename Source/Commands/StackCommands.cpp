#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <variant>
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/Layouts.hpp"
#include "Rellu/Commands/StackCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"

using namespace Rellu;

namespace {
  const Group* find_group(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    if(!node) {
      return nullptr;
    }
    auto group = node->get_group();
    if(!group || group->m_repeat_grid) {
      return nullptr;
    }
    return group;
  }

  bool is_visible(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    return node && node->m_header.m_is_visible;
  }

  std::optional<Rect> measure(const Document& document, const NodeId& id,
      const TextMeasurer& measurer) {
    return get_bounds(document, id, get_transform(document, id),
      BoundsType::LAYOUT, measurer);
  }

  void relayout(const Document& document, Transaction& transaction,
      const NodeId& id, const TextMeasurer& measurer) {
    auto group = document.get(id).get_group();
    if(group->m_stack) {
      layout_stack(document, transaction, id, measurer);
    } else if(group->m_padding) {
      layout_padding(document, transaction, id, measurer);
    }
  }

  bool has_background_candidate(const Document& document, const NodeId& id,
      const TextMeasurer& measurer) {
    auto& children = document.get(id).m_children;
    if(children.size() < 2 ||
        !can_be_background(document.get(children.front()))) {
      return false;
    }
    auto background = measure(document, children.front(), measurer);
    if(!background) {
      return false;
    }
    auto has_content = false;
    for(auto i = std::size_t(1); i < children.size(); ++i) {
      if(!is_visible(document, children[i])) {
        continue;
      }
      if(auto rect = measure(document, children[i], measurer)) {
        if(!background->intersects(*rect)) {
          return false;
        }
        has_content = true;
      }
    }
    return has_content;
  }

  Margins measure_insets(const Document& document, const NodeId& id,
      const TextMeasurer& measurer) {
    auto& children = document.get(id).m_children;
    auto background = measure(document, children.front(), measurer);
    auto content = std::optional<Rect>();
    for(auto i = std::size_t(1); i < children.size(); ++i) {
      if(!is_visible(document, children[i])) {
        continue;
      }
      if(auto rect = measure(document, children[i], measurer)) {
        content = content ? unite(*content, *rect) : *rect;
      }
    }
    if(!background || !content) {
      return Margins();
    }
    return Margins(content->get_top() - background->get_top(),
      background->get_right() - content->get_right(),
      background->get_bottom() - content->get_bottom(),
      content->get_left() - background->get_left());
  }

  Margins measure_padding(const Document& document, const NodeId& id,
      const TextMeasurer& measurer) {
    auto insets = measure_insets(document, id, measurer);
    return Margins(std::max(0.0, insets.m_top), std::max(0.0, insets.m_right),
      std::max(0.0, insets.m_bottom), std::max(0.0, insets.m_left));
  }

  struct Item {
    NodeId m_id;
    Rect m_bounds;
  };

  struct Cluster {
    double m_start;
    double m_end;
    std::vector<NodeId> m_items;
  };

  struct Content {
    std::vector<NodeId> m_backgrounds;
    std::vector<Item> m_items;
    std::vector<Item> m_hidden;
  };

  double get_start(const Rect& bounds, Orientation orientation) {
    return orientation == Orientation::VERTICAL ? bounds.get_top() :
      bounds.get_left();
  }

  double get_end(const Rect& bounds, Orientation orientation) {
    return orientation == Orientation::VERTICAL ? bounds.get_bottom() :
      bounds.get_right();
  }

  Content find_content(const Document& document, const NodeId& id,
      const TextMeasurer& measurer) {
    auto content = Content();
    auto& children = document.get(id).m_children;
    for(auto& child : children) {
      auto bounds = measure(document, child, measurer);
      if(bounds && is_visible(document, child)) {
        content.m_items.push_back(Item(child, *bounds));
      } else {
        auto transform = get_transform(document, child);
        content.m_hidden.push_back(Item(child,
          bounds.value_or(Rect(transform.m_tx, transform.m_ty, 0, 0))));
      }
    }
    if(content.m_items.empty()) {
      return content;
    }
    auto common = content.m_items.front().m_bounds;
    auto left = common.get_left();
    auto top = common.get_top();
    auto right = common.get_right();
    auto bottom = common.get_bottom();
    for(auto& item : content.m_items) {
      left = std::max(left, item.m_bounds.get_left());
      top = std::max(top, item.m_bounds.get_top());
      right = std::min(right, item.m_bounds.get_right());
      bottom = std::min(bottom, item.m_bounds.get_bottom());
    }
    auto end = std::ranges::find_if(content.m_items, [&] (const auto& item) {
      auto node = find_rendered_node(document, item.m_id);
      return item.m_id == content.m_items.back().m_id ||
        item.m_bounds.get_left() >= right ||
        item.m_bounds.get_right() <= left ||
        item.m_bounds.get_top() >= bottom ||
        item.m_bounds.get_bottom() <= top || !node || !can_be_background(*node);
    });
    for(auto i = content.m_items.begin(); i != end; ++i) {
      content.m_backgrounds.push_back(i->m_id);
    }
    content.m_items.erase(content.m_items.begin(), end);
    return content;
  }

  std::vector<Cluster> find_clusters(
      std::vector<Item> items, Orientation orientation) {
    auto is_flat = [&] (const auto& item) {
      return get_start(item.m_bounds, orientation) ==
        get_end(item.m_bounds, orientation);
    };
    std::ranges::stable_sort(items, [&] (const auto& left, const auto& right) {
      return std::pair(get_start(left.m_bounds, orientation),
        !is_flat(left)) < std::pair(
          get_start(right.m_bounds, orientation), !is_flat(right));
    });
    auto clusters = std::vector<Cluster>();
    for(auto& item : items) {
      auto start = get_start(item.m_bounds, orientation);
      auto end = get_end(item.m_bounds, orientation);
      if(!clusters.empty() && (start < clusters.back().m_end ||
          start == end && start == clusters.back().m_start)) {
        clusters.back().m_end = std::max(clusters.back().m_end, end);
        clusters.back().m_items.push_back(item.m_id);
      } else {
        clusters.push_back(Cluster(start, end, std::vector{item.m_id}));
      }
    }
    return clusters;
  }

  double get_spread(const std::vector<double>& lengths) {
    auto spread = 0.0;
    if(lengths.size() > 1) {
      for(auto& length : lengths) {
        spread -= length * std::log2(length + 1e-9);
      }
    }
    return spread;
  }

  double get_score(const std::vector<Cluster>& clusters) {
    auto lengths = std::vector<double>();
    auto gaps = std::vector<double>();
    auto length = 1e-9;
    auto gap = 1e-9;
    for(auto i = std::size_t(0); i != clusters.size(); ++i) {
      lengths.push_back(clusters[i].m_end - clusters[i].m_start);
      length += lengths.back();
      if(i != 0) {
        gaps.push_back(clusters[i].m_start - clusters[i - 1].m_end);
        gap += gaps.back();
      }
    }
    return get_spread(lengths) * (length + gap) / length +
      get_spread(gaps) * (length + gap) / gap;
  }

  std::size_t find_next(const std::vector<double>& values, double value) {
    return std::ranges::lower_bound(values, value) - values.begin();
  }

  std::size_t find_previous(
      const std::vector<double>& values, double value) {
    auto next = std::ranges::upper_bound(values, value);
    return next == values.begin() ? values.size() :
      next - values.begin() - 1;
  }

  void add_hidden_items(const std::vector<Item>& items,
      Orientation orientation, std::vector<Cluster>& clusters) {
    if(items.empty()) {
      return;
    }
    if(clusters.size() <= 1) {
      if(clusters.empty()) {
        clusters.push_back(Cluster(0, 0, std::vector<NodeId>()));
      }
      for(auto& item : items) {
        clusters.front().m_items.push_back(item.m_id);
      }
      return;
    }
    auto starts = std::vector<double>();
    auto ends = std::vector<double>();
    for(auto& cluster : clusters) {
      starts.push_back(cluster.m_start);
      ends.push_back(cluster.m_end);
    }
    auto lefts = std::vector(ends.begin(), ends.end() - 1);
    auto rights = std::vector(starts.begin() + 1, starts.end());
    auto count = lefts.size();
    auto gaps = std::vector<std::vector<NodeId>>(count);
    auto find_target = [&] (double start, double end) -> auto& {
      auto previous = find_previous(lefts, start);
      auto next = find_next(rights, end);
      if(previous == next && next != count) {
        return gaps[previous];
      } else if(previous + 1 == next && next != count) {
        return clusters[next].m_items;
      } else if(previous == count - 1) {
        return clusters.back().m_items;
      } else if(next == 0) {
        return clusters.front().m_items;
      }
      auto index = find_next(ends, end);
      if(index != clusters.size() && index == find_previous(starts, start)) {
        return clusters[index].m_items;
      }
      auto center = (start + end) / 2;
      previous = find_previous(lefts, center);
      next = find_next(rights, center);
      if(previous == count) {
        return gaps.front();
      } else if(next == count) {
        return gaps.back();
      } else if(previous == next ||
          center - lefts[previous] <= rights[next] - center) {
        return gaps[previous];
      }
      return gaps[next];
    };
    for(auto& item : items) {
      find_target(get_start(item.m_bounds, orientation),
        get_end(item.m_bounds, orientation)).push_back(item.m_id);
    }
    for(auto i = count; i != 0; --i) {
      if(!gaps[i - 1].empty()) {
        clusters.insert(clusters.begin() + i,
          Cluster(rights[i - 1], rights[i - 1], std::move(gaps[i - 1])));
      }
    }
  }

  NodeId pack(const Document& document, Transaction& transaction,
      const std::vector<NodeId>& items, const TextMeasurer& measurer) {
    if(items.size() == 1) {
      return items.front();
    }
    auto command = GroupCommand(items, measurer);
    command.apply(document, transaction);
    return command.get_group();
  }

  void enable_stack(const Document& document, Transaction& transaction,
      const NodeId& id, Orientation orientation,
      const TextMeasurer& measurer) {
    auto content = find_content(document, id, measurer);
    auto clusters = find_clusters(std::move(content.m_items), orientation);
    add_hidden_items(content.m_hidden, orientation, clusters);
    auto is_background_kept = content.m_backgrounds.size() == 1 &&
      content.m_backgrounds.front() == document.get(id).m_children.front();
    auto stack = Stack();
    stack.m_orientation = orientation;
    auto order = std::vector<NodeId>();
    for(auto i = std::size_t(0); i != clusters.size(); ++i) {
      order.push_back(
        pack(document, transaction, clusters[i].m_items, measurer));
      if(i + 1 != clusters.size()) {
        stack.m_spacing.emplace(
          order.back(), clusters[i + 1].m_start - clusters[i].m_end);
      }
    }
    if(!content.m_backgrounds.empty()) {
      order.push_back(
        pack(document, transaction, content.m_backgrounds, measurer));
      stack.m_has_background = true;
    }
    std::ranges::reverse(order);
    reorder_children(document, transaction, id, order);
    for(auto& child : order) {
      if(document.get(child).m_header.m_stack_margin) {
        auto header = document.get(child).m_header;
        header.m_stack_margin = std::nullopt;
        transaction.replace_header(std::move(header));
      }
    }
    auto group = *document.get(id).get_group();
    if(stack.m_has_background) {
      stack.m_padding = is_background_kept && group.m_padding &&
        group.m_padding->m_has_background ? group.m_padding->m_padding :
          measure_insets(document, id, measurer);
    }
    group.m_padding = std::nullopt;
    group.m_stack = std::move(stack);
    transaction.replace_payload(id, std::move(group));
    layout_stack(document, transaction, id, measurer);
  }

  void set_side(Margins& margins, PaddingSide side, double value) {
    if(side == PaddingSide::ALL || side == PaddingSide::TOP) {
      margins.m_top = value;
    }
    if(side == PaddingSide::ALL || side == PaddingSide::RIGHT) {
      margins.m_right = value;
    }
    if(side == PaddingSide::ALL || side == PaddingSide::BOTTOM) {
      margins.m_bottom = value;
    }
    if(side == PaddingSide::ALL || side == PaddingSide::LEFT) {
      margins.m_left = value;
    }
  }
}

SetStackCommand::SetStackCommand(std::vector<NodeId> nodes,
  std::optional<Orientation> orientation, TextMeasurer measurer) noexcept
  : m_nodes(std::move(nodes)),
    m_orientation(orientation),
    m_measurer(std::move(measurer)) {}

std::string SetStackCommand::get_label() const {
  return "Stack";
}

void SetStackCommand::apply(
    const Document& document, Transaction& transaction) {
  for(auto& id : get_top_level(document, m_nodes)) {
    auto found = find_group(document, id);
    if(!found) {
      continue;
    }
    auto group = *found;
    if(!m_orientation) {
      if(!group.m_stack) {
        continue;
      }
      auto stack = *group.m_stack;
      group.m_stack = std::nullopt;
      if(stack.m_has_background) {
        group.m_padding = Padding(stack.m_padding, true, true);
      }
      transaction.replace_payload(id, std::move(group));
      for(auto& entry : stack.m_spacing) {
        if(auto child = document.find(entry.first);
            child && child->m_parent == id) {
          auto header = child->m_header;
          header.m_stack_margin = entry.second;
          transaction.replace_header(std::move(header));
        }
      }
    } else if(group.m_stack) {
      if(group.m_stack->m_orientation == *m_orientation) {
        continue;
      }
      group.m_stack->m_orientation = *m_orientation;
      transaction.replace_payload(id, std::move(group));
      layout_stack(document, transaction, id, m_measurer);
    } else {
      enable_stack(document, transaction, id, *m_orientation, m_measurer);
    }
  }
}

SetStackSpacingCommand::SetStackSpacingCommand(std::vector<NodeId> nodes,
  double spacing, TextMeasurer measurer) noexcept
  : m_nodes(std::move(nodes)),
    m_spacing(spacing),
    m_measurer(std::move(measurer)) {}

SetStackSpacingCommand::SetStackSpacingCommand(const NodeId& stack,
  const NodeId& item, double spacing, TextMeasurer measurer)
  : m_nodes(std::vector{stack}),
    m_item(item),
    m_spacing(spacing),
    m_measurer(std::move(measurer)) {}

std::string SetStackSpacingCommand::get_label() const {
  return "Spacing";
}

void SetStackSpacingCommand::apply(
    const Document& document, Transaction& transaction) {
  for(auto& id : get_top_level(document, m_nodes)) {
    auto found = find_group(document, id);
    if(!found || !found->m_stack) {
      continue;
    }
    auto group = *found;
    auto& spacing = group.m_stack->m_spacing;
    if(!m_item.is_nil()) {
      auto& children = document.get(id).m_children;
      if(std::find(children.begin(), children.end(), m_item) ==
          children.end()) {
        continue;
      }
      spacing[m_item] = m_spacing;
    } else {
      auto items = get_stack_items(document, id);
      auto last = std::find_if(items.rbegin(), items.rend(),
        [&] (const auto& item) { return is_visible(document, item); });
      for(auto& item : items) {
        if(is_visible(document, item) && item != *last) {
          spacing[item] = m_spacing;
        }
      }
    }
    if(group == *found) {
      continue;
    }
    transaction.replace_payload(id, std::move(group));
    layout_stack(document, transaction, id, m_measurer);
  }
}

bool SetStackSpacingCommand::merge(const Command& command) {
  auto spacing = dynamic_cast<const SetStackSpacingCommand*>(&command);
  if(!spacing || spacing->m_nodes != m_nodes || spacing->m_item != m_item) {
    return false;
  }
  m_spacing = spacing->m_spacing;
  return true;
}

SetPaddingCommand::SetPaddingCommand(std::vector<NodeId> nodes,
  bool is_enabled, TextMeasurer measurer) noexcept
  : m_nodes(std::move(nodes)),
    m_is_enabled(is_enabled),
    m_measurer(std::move(measurer)) {}

std::string SetPaddingCommand::get_label() const {
  return "Padding";
}

void SetPaddingCommand::apply(
    const Document& document, Transaction& transaction) {
  for(auto& id : get_top_level(document, m_nodes)) {
    auto found = find_group(document, id);
    if(!found ||
        static_cast<bool>(get_padding(document, id)) == m_is_enabled) {
      continue;
    }
    auto group = *found;
    if(!m_is_enabled) {
      if(group.m_stack) {
        group.m_stack->m_has_background = false;
        group.m_stack->m_padding = Margins();
      } else {
        group.m_padding = std::nullopt;
      }
      transaction.replace_payload(id, std::move(group));
      relayout(document, transaction, id, m_measurer);
      continue;
    }
    if(group.m_stack) {
      if(document.get(id).m_children.size() < 2) {
        continue;
      }
      group.m_stack->m_has_background = true;
      group.m_stack->m_padding = measure_padding(document, id, m_measurer);
    } else if(has_background_candidate(document, id, m_measurer)) {
      group.m_padding =
        Padding(measure_insets(document, id, m_measurer), true, true);
    } else {
      group.m_padding = Padding(Margins(), true, false);
    }
    transaction.replace_payload(id, std::move(group));
    relayout(document, transaction, id, m_measurer);
  }
}

SetPaddingValueCommand::SetPaddingValueCommand(std::vector<NodeId> nodes,
  PaddingSide side, double value, TextMeasurer measurer) noexcept
  : m_nodes(std::move(nodes)),
    m_side(side),
    m_value(value),
    m_measurer(std::move(measurer)) {}

std::string SetPaddingValueCommand::get_label() const {
  return "Padding";
}

void SetPaddingValueCommand::apply(
    const Document& document, Transaction& transaction) {
  for(auto& id : get_top_level(document, m_nodes)) {
    auto current = get_padding(document, id);
    if(!current) {
      continue;
    }
    set_side(*current, m_side, m_value);
    auto padding = limit_padding(document, id, *current, false,
      m_side == PaddingSide::ALL, m_measurer);
    auto group = *find_group(document, id);
    if(group.m_stack) {
      group.m_stack->m_padding = padding;
    } else {
      group.m_padding->m_padding = padding;
    }
    if(group == *document.get(id).get_group()) {
      continue;
    }
    transaction.replace_payload(id, std::move(group));
    relayout(document, transaction, id, m_measurer);
  }
}

bool SetPaddingValueCommand::merge(const Command& command) {
  auto padding = dynamic_cast<const SetPaddingValueCommand*>(&command);
  if(!padding || padding->m_nodes != m_nodes || padding->m_side != m_side) {
    return false;
  }
  m_value = padding->m_value;
  return true;
}

Orientation Rellu::get_natural_orientation(const Document& document,
    const NodeId& id, const TextMeasurer& measurer) {
  auto node = document.find(id);
  if(!node) {
    return Orientation::VERTICAL;
  }
  auto content = find_content(document, id, measurer);
  auto horizontal = find_clusters(content.m_items, Orientation::HORIZONTAL);
  auto vertical =
    find_clusters(std::move(content.m_items), Orientation::VERTICAL);
  if(vertical.size() <= 1 || horizontal.size() > 1 &&
      get_score(horizontal) < get_score(vertical)) {
    return Orientation::HORIZONTAL;
  }
  return Orientation::VERTICAL;
}

std::optional<Margins> Rellu::get_padding(
    const Document& document, const NodeId& id) {
  auto group = find_group(document, id);
  if(!group) {
    return std::nullopt;
  }
  if(group->m_stack) {
    if(group->m_stack->m_has_background) {
      return group->m_stack->m_padding;
    }
    return std::nullopt;
  } else if(group->m_padding && (group->m_padding->m_has_background ||
      group->m_padding->m_is_content_aware)) {
    return group->m_padding->m_padding;
  }
  return std::nullopt;
}

MoveStackItemsCommand::MoveStackItemsCommand(
  std::vector<NodeId> nodes, bool is_forward) noexcept
  : m_nodes(std::move(nodes)),
    m_is_forward(is_forward) {}

std::string MoveStackItemsCommand::get_label() const {
  return "Reorder";
}

void MoveStackItemsCommand::apply(
    const Document& document, Transaction& transaction) {
  if(m_nodes.empty()) {
    throw std::invalid_argument("There is nothing to reorder.");
  }
  auto stack = document.get(m_nodes.front()).m_parent;
  auto group = stack.is_nil() ? nullptr : find_group(document, stack);
  if(!group || !group->m_stack) {
    throw std::invalid_argument("The nodes are not stack items.");
  }
  auto items = get_stack_items(document, stack);
  auto selected = std::unordered_set<NodeId>(m_nodes.begin(), m_nodes.end());
  for(auto& id : m_nodes) {
    if(std::find(items.begin(), items.end(), id) == items.end()) {
      throw std::invalid_argument("The nodes are not items of one stack.");
    }
  }
  if(m_is_forward) {
    for(auto i = items.size(); i-- > 1;) {
      if(selected.contains(items[i - 1]) && !selected.contains(items[i])) {
        std::swap(items[i - 1], items[i]);
      }
    }
  } else {
    for(auto i = std::size_t(1); i < items.size(); ++i) {
      if(selected.contains(items[i]) && !selected.contains(items[i - 1])) {
        std::swap(items[i - 1], items[i]);
      }
    }
  }
  auto& children = document.get(stack).m_children;
  auto order = std::vector<NodeId>();
  if(group->m_stack->m_has_background && !children.empty()) {
    order.push_back(children.front());
  }
  order.insert(order.end(), items.rbegin(), items.rend());
  reorder_children(document, transaction, stack, order);
}

StackBackgroundCommand::StackBackgroundCommand(
  const NodeId& item, bool is_replacing, TextMeasurer measurer) noexcept
  : m_item(item),
    m_is_replacing(is_replacing),
    m_measurer(std::move(measurer)) {}

std::string StackBackgroundCommand::get_label() const {
  if(m_is_replacing) {
    return "Replace Background";
  }
  return "Make Background";
}

void StackBackgroundCommand::apply(
    const Document& document, Transaction& transaction) {
  if(!make_stack_background_command(
      document, std::vector{m_item}, m_is_replacing, m_measurer)) {
    throw std::invalid_argument("The node cannot be the background.");
  }
  auto stack = document.get(m_item).m_parent;
  if(m_is_replacing) {
    transaction.remove(document.get(stack).m_children.front());
  }
  transaction.move(m_item, stack, 0);
  auto group = *document.get(stack).get_group();
  group.m_stack->m_has_background = true;
  group.m_stack->m_spacing.erase(m_item);
  group.m_stack->m_spacing.erase(document.get(stack).m_children[1]);
  transaction.replace_payload(stack, std::move(group));
  layout_stack(document, transaction, stack, m_measurer);
}

std::optional<std::vector<NodeId>>
    StackBackgroundCommand::get_selection() const {
  return std::vector{m_item};
}

std::unique_ptr<Command> Rellu::make_stack_background_command(
    const Document& document, const std::vector<NodeId>& targets,
    bool is_replacing, const TextMeasurer& measurer) {
  if(targets.size() != 1) {
    return nullptr;
  }
  auto node = document.find(targets.front());
  if(!node || !can_be_background(*node)) {
    return nullptr;
  }
  auto parent = document.find(node->m_parent);
  if(!parent || !parent->get_group() || !parent->get_group()->m_stack) {
    return nullptr;
  }
  auto& children = parent->m_children;
  auto has_background = parent->get_group()->m_stack->m_has_background;
  if(has_background != is_replacing ||
      children.size() - (has_background ? 1 : 0) < 2 ||
      (has_background && children.front() == node->get_id())) {
    return nullptr;
  }
  return std::make_unique<StackBackgroundCommand>(
    node->get_id(), is_replacing, measurer);
}

std::unique_ptr<Command> Rellu::make_stack_nudge(const Document& document,
    const std::vector<NodeId>& nodes, Point delta) {
  if(nodes.empty()) {
    return nullptr;
  }
  auto node = document.find(nodes.front());
  if(!node || node->m_parent.is_nil()) {
    return nullptr;
  }
  auto stack = node->m_parent;
  auto group = find_group(document, stack);
  if(!group || !group->m_stack) {
    return nullptr;
  }
  auto items = get_stack_items(document, stack);
  for(auto& id : nodes) {
    if(std::find(items.begin(), items.end(), id) == items.end()) {
      return nullptr;
    }
  }
  auto along = delta.m_y;
  auto across = delta.m_x;
  if(group->m_stack->m_orientation == Orientation::HORIZONTAL) {
    std::swap(along, across);
  }
  if(along == 0 || across != 0) {
    return nullptr;
  }
  return std::make_unique<MoveStackItemsCommand>(nodes, along > 0);
}
Margins Rellu::limit_padding(const Document& document, const NodeId& id,
    Margins padding, bool is_mirrored, bool is_uniform,
    const TextMeasurer& measurer) {
  auto current = get_padding(document, id);
  if(!current) {
    return padding;
  }
  auto minimum = Margins(std::min(current->m_top, 0.0),
    std::min(current->m_right, 0.0), std::min(current->m_bottom, 0.0),
    std::min(current->m_left, 0.0));
  auto x_axis = 0.0;
  auto y_axis = 0.0;
  auto& children = document.get(id).m_children;
  auto content = std::optional<Rect>();
  auto innermost = Margins();
  for(auto i = std::size_t(1); i < children.size(); ++i) {
    if(!is_visible(document, children[i])) {
      continue;
    }
    auto bounds = measure(document, children[i], measurer);
    if(!bounds) {
      continue;
    }
    if(!content) {
      content = *bounds;
      innermost = Margins(bounds->get_bottom(), bounds->get_left(),
        bounds->get_top(), bounds->get_right());
      continue;
    }
    content = unite(*content, *bounds);
    innermost.m_top = std::min(innermost.m_top, bounds->get_bottom());
    innermost.m_right = std::max(innermost.m_right, bounds->get_left());
    innermost.m_bottom = std::max(innermost.m_bottom, bounds->get_top());
    innermost.m_left = std::min(innermost.m_left, bounds->get_right());
  }
  if(content) {
    minimum = Margins(
      std::min(content->get_top() - innermost.m_top + 1, current->m_top),
      std::min(innermost.m_right - content->get_right() + 1,
        current->m_right),
      std::min(innermost.m_bottom - content->get_bottom() + 1,
        current->m_bottom),
      std::min(content->get_left() - innermost.m_left + 1, current->m_left));
    x_axis = std::floor(
      (content->get_left() - content->get_right() + 1) / 2 + 0.5);
    y_axis = std::floor(
      (content->get_top() - content->get_bottom() + 1) / 2 + 0.5);
  }
  if(is_mirrored) {
    if(current->m_left != padding.m_left) {
      auto limit = std::max({x_axis, minimum.m_left, minimum.m_right});
      minimum.m_left = limit;
      minimum.m_right = limit;
    }
    if(current->m_top != padding.m_top) {
      auto limit = std::max({y_axis, minimum.m_top, minimum.m_bottom});
      minimum.m_top = limit;
      minimum.m_bottom = limit;
    }
  }
  if(is_uniform) {
    auto limit = std::max({x_axis, y_axis, minimum.m_top, minimum.m_right,
      minimum.m_bottom, minimum.m_left});
    minimum = Margins(limit, limit, limit, limit);
  }
  auto limited = Margins(std::max(minimum.m_top, padding.m_top),
    std::max(minimum.m_right, padding.m_right),
    std::max(minimum.m_bottom, padding.m_bottom),
    std::max(minimum.m_left, padding.m_left));
  if(content) {
    auto keep = [] (double extent, double& start, double& end,
        double current_start, double current_end) {
      if(extent + start + end >= 1) {
        return;
      }
      if(start != current_start) {
        start = std::min(current_start, 1 - extent - end);
      } else if(end != current_end) {
        end = std::min(current_end, 1 - extent - start);
      }
    };
    keep(content->m_width, limited.m_left, limited.m_right, current->m_left,
      current->m_right);
    keep(content->m_height, limited.m_top, limited.m_bottom, current->m_top,
      current->m_bottom);
  }
  return limited;
}

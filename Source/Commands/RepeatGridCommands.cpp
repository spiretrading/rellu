#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/Layouts.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/ResponsiveResize.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Localization/Localization.hpp"

using namespace Rellu;

namespace {
  constexpr auto MINIMUM_CELL = 1.0;
  constexpr auto TOLERANCE = 1e-6;
  constexpr auto MAXIMUM_MIRROR_DEPTH = 8;
  constexpr auto SEARCH_STEPS = 64;

  bool is_tree_root(const Document& document, const NodeId& id) {
    return document.get(id).m_parent.is_nil() && !document.is_on_canvas(id);
  }

  bool is_plain_group(const Node& node) {
    auto group = node.get_group();
    return group && !group->m_mask && !group->m_repeat_grid &&
      !group->m_scroll_group && !group->m_component_instance;
  }

  bool has_visual_styles(const NodeHeader& header) {
    auto& transform = header.m_transform;
    return header.m_opacity != 1 || header.m_blend_mode != BlendMode::NORMAL ||
      header.m_transform_3d || transform.m_a != 1 || transform.m_b != 0 ||
      transform.m_c != 0 || transform.m_d != 1;
  }

  std::vector<NodeId> get_repeatable(
      const Document& document, const std::vector<NodeId>& targets) {
    auto nodes = get_top_level(document, targets);
    std::erase_if(nodes, [&] (const auto& id) {
      return is_tree_root(document, id);
    });
    return nodes;
  }

  void name_after_content(const Document& document, Transaction& transaction,
      const NodeId& id, const std::u16string& content) {
    auto header = document.get(id).m_header;
    if(header.m_has_custom_name || header.m_is_naming_disabled) {
      return;
    }
    auto name = make_text_name(content);
    if(name != header.m_name) {
      header.m_name = std::move(name);
      transaction.replace_header(std::move(header));
    }
  }

  struct Counterpart {
    NodeId m_node;
    std::size_t m_index;
  };

  bool is_in_instance(const Document& document, const NodeId& id) {
    auto current = document.get(id).m_parent;
    while(!current.is_nil()) {
      auto& node = document.get(current);
      if(auto group = node.get_group()) {
        if(group->m_component_instance) {
          return true;
        } else if(group->m_repeat_grid) {
          return false;
        }
      }
      current = node.m_parent;
    }
    return false;
  }

  std::vector<Counterpart> find_counterparts(
      const Document& document, const NodeId& id) {
    auto path = std::vector<std::size_t>();
    auto current = id;
    while(!current.is_nil()) {
      auto& node = document.get(current);
      if(node.m_parent.is_nil()) {
        break;
      }
      auto& parent = document.get(node.m_parent);
      auto& siblings = parent.m_children;
      auto index = static_cast<std::size_t>(
        std::find(siblings.begin(), siblings.end(), current) -
          siblings.begin());
      if(auto group = parent.get_group(); group && group->m_repeat_grid) {
        auto counterparts = std::vector<Counterpart>();
        for(auto i = std::size_t(0); i != siblings.size(); ++i) {
          auto target = siblings[i];
          for(auto step = path.rbegin(); step != path.rend(); ++step) {
            auto& children = document.get(target).m_children;
            if(*step >= children.size()) {
              target = NodeId();
              break;
            }
            target = children[*step];
          }
          if(!target.is_nil()) {
            counterparts.push_back(Counterpart(target, i));
          }
        }
        return counterparts;
      }
      path.push_back(index);
      current = node.m_parent;
    }
    return {Counterpart(id, 0)};
  }

  Text show_line(const Text& text, const std::u16string& line) {
    auto copy = text;
    copy.m_content = Shared<std::u16string>(line);
    if(!copy.m_runs.empty()) {
      auto run = copy.m_runs.front();
      run.m_length = line.size();
      copy.m_runs = std::vector{run};
    }
    copy.m_layout = std::nullopt;
    return copy;
  }

  bool is_rendered_grid(const Document& document, const NodeId& id) {
    auto node = find_rendered_node(document, id);
    return node && node->get_group() && node->get_group()->m_repeat_grid;
  }

  const RepeatGrid& get_grid(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    if(!node || !node->get_group() || !node->get_group()->m_repeat_grid) {
      throw std::invalid_argument("The node is not a repeat grid.");
    }
    return *node->get_group()->m_repeat_grid;
  }

  RepeatCounts count_cells(const RepeatGrid& grid, Size size, int rows) {
    return limit_repeat_cells(RepeatCounts(
      count_repeat_cells(
        size.m_width, grid.m_cell_size.m_width, grid.m_column_spacing),
      count_repeat_cells(
        size.m_height, grid.m_cell_size.m_height, grid.m_row_spacing)), rows);
  }

  std::int64_t count_added_cells(
      const RepeatGrid& grid, const RepeatCounts& counts) {
    return std::int64_t(counts.m_columns) * counts.m_rows -
      std::int64_t(std::min(counts.m_columns, grid.m_column_count)) *
        std::min(counts.m_rows, grid.m_row_count);
  }

  std::int64_t count_layers(const Document& document, const NodeId& id) {
    auto count = std::int64_t(0);
    auto pending = std::vector<NodeId>({id});
    while(!pending.empty()) {
      auto& children = document.get(pending.back()).m_children;
      pending.pop_back();
      pending.insert(pending.end(), children.begin(), children.end());
      ++count;
    }
    return count;
  }

  class MirrorFinder {
    public:
      explicit MirrorFinder(const Document& document)
          : m_document(&document) {
        for(auto& component : document.get_resources().m_components) {
          add(component.second.m_states);
        }
        document.get_nodes().for_each([&] (const Node& node) {
          if(auto role = get_instance_role(node)) {
            add(role->m_states);
          }
        });
      }

      std::int64_t count(const NodeId& main, const NodeId& grid) const {
        auto sources = find_sources(*m_document, main, std::vector{grid});
        auto entry = sources.find(grid);
        if(entry == sources.end()) {
          return 0;
        }
        auto count = std::int64_t(0);
        m_document->get_nodes().for_each([&] (const Node& node) {
          if(!node.m_children.empty() && node.get_id() != grid &&
              is_grid(node) && is_mirror(node, entry->second, 0)) {
            ++count;
          }
        });
        return count;
      }

    private:
      const Document* m_document;
      std::unordered_map<NodeId, const ComponentState*> m_states;

      void add(const std::vector<ComponentState>& states) {
        for(auto& state : states) {
          m_states.emplace(state.m_tree, &state);
        }
      }

      static bool is_grid(const Node& node) {
        auto group = node.get_group();
        return node.get_reference() || group && group->m_repeat_grid;
      }

      const Node* find_owner(const Node& node) const {
        auto owner = find_instance(*m_document, node.m_parent);
        return owner.is_nil() ? nullptr : m_document->find(owner);
      }

      NodeId find_source(const Node& node, const Node& owner) const {
        if(auto reference = node.get_reference()) {
          return reference->m_source;
        }
        auto& map = get_instance_role(owner)->m_sync_map;
        auto entry = map.find(node.get_id());
        return entry == map.end() ? NodeId() : entry->second;
      }

      bool is_mirror(const NodeId& id, const NodeId& source, int depth) const {
        auto node = m_document->find(id);
        return node && is_mirror(*node, source, depth);
      }

      bool is_mapped(const SyncMap& map, const NodeId& id,
          const NodeId& source, int depth) const {
        auto entry = map.find(id);
        return entry != map.end() && entry->second != id &&
          is_mirror(entry->second, source, depth + 1);
      }

      bool is_counterpart(
          const Node& node, const NodeId& source, int depth) const {
        auto source_node = m_document->find(source);
        auto source_owner =
          source_node ? find_owner(*source_node) : nullptr;
        if(!source_owner) {
          return false;
        }
        auto origin = find_source(*source_node, *source_owner);
        if(auto reference = node.get_reference();
            origin.is_nil() || reference && reference->m_source != origin) {
          return false;
        }
        auto owner = find_owner(node);
        return owner && find_source(node, *owner) == origin &&
          is_mirror(*owner, source_owner->get_id(), depth + 1);
      }

      bool is_mirror(const Node& node, const NodeId& source, int depth) const {
        auto id = node.get_id();
        if(id == source) {
          return true;
        } else if(depth == MAXIMUM_MIRROR_DEPTH) {
          return false;
        } else if(is_counterpart(node, source, depth)) {
          return true;
        } else if(auto reference = node.get_reference()) {
          return is_mirror(reference->m_source, source, depth + 1);
        }
        for(auto parent = m_document->find(node.m_parent); parent;
            parent = m_document->find(parent->m_parent)) {
          if(auto role = get_instance_role(*parent);
              role && is_mapped(role->m_sync_map, id, source, depth)) {
            return true;
          } else if(auto state = m_states.find(parent->get_id());
              state != m_states.end() &&
              is_mapped(state->second->m_sync_map, id, source, depth)) {
            return true;
          }
        }
        return false;
      }
  };

  void record_grid_constraints(const Document& document,
      Transaction& transaction, const NodeId& grid,
      const TextMeasurer& measurer) {
    auto& parent = document.get(grid).m_parent;
    for(auto current = parent; !current.is_nil();
        current = document.get(current).m_parent) {
      auto node = find_rendered_node(document, current);
      auto group = node ? node->get_group() : nullptr;
      if(group && group->m_repeat_grid) {
        return;
      } else if(get_instance_role(document.get(current))) {
        record_constraints(document, transaction, parent, measurer);
        return;
      }
    }
  }
}

bool Rellu::is_repeat_grid(const Document& document, const NodeId& id) {
  auto node = document.find(id);
  return node && node->get_group() && node->get_group()->m_repeat_grid;
}

bool Rellu::is_shown_as_repeat_grid(
    const Document& document, const NodeId& id) {
  auto node = find_rendered_node(document, id);
  return node && node->get_group() && node->get_group()->m_repeat_grid;
}

std::int64_t Rellu::count_cell_layers(
    const Document& document, const NodeId& grid) {
  auto& cells = document.get(grid).m_children;
  if(cells.empty()) {
    return 0;
  }
  constexpr auto LIMIT = std::int64_t(std::numeric_limits<int>::max());
  auto count = std::min(count_layers(document, cells.front()), LIMIT);
  auto is_inside = false;
  auto main = NodeId();
  auto node = document.find(document.get(grid).m_parent);
  while(node) {
    if(auto role = get_instance_role(*node)) {
      is_inside = true;
      if(role->m_is_main && main.is_nil()) {
        main = node->get_id();
      }
    } else if(!is_inside && is_repeat_grid(document, node->get_id())) {
      count = std::min(
        count * static_cast<std::int64_t>(node->m_children.size()), LIMIT);
    }
    node = document.find(node->m_parent);
  }
  if(!main.is_nil()) {
    count = std::min(
      count * (MirrorFinder(document).count(main, grid) + 1), LIMIT);
  }
  return count;
}

Size Rellu::limit_repeat_size(
    const RepeatGrid& grid, Size size, int rows, std::int64_t cells) {
  auto is_within = [&] (Size size) {
    return count_added_cells(grid, count_cells(grid, size, rows)) <= cells;
  };
  if(is_within(size)) {
    return size;
  }
  auto& start = grid.m_size;
  if(!is_within(start)) {
    return start;
  }
  auto approach = [&] (Size from, Size to) {
    auto low = 0.0;
    auto high = 1.0;
    auto get_size = [&] (double ratio) {
      return Size(std::lerp(from.m_width, to.m_width, ratio),
        std::lerp(from.m_height, to.m_height, ratio));
    };
    for(auto i = 0; i != SEARCH_STEPS; ++i) {
      auto middle = std::midpoint(low, high);
      if(is_within(get_size(middle))) {
        low = middle;
      } else {
        high = middle;
      }
    }
    auto limit = get_size(is_within(to) ? 1 : low);
    if(to.m_width > from.m_width && limit.m_width != to.m_width) {
      limit.m_width = std::max(from.m_width, std::floor(limit.m_width));
    }
    if(to.m_height > from.m_height && limit.m_height != to.m_height) {
      limit.m_height = std::max(from.m_height, std::floor(limit.m_height));
    }
    return limit;
  };
  auto limit = approach(start, size);
  limit = approach(limit, Size(size.m_width, limit.m_height));
  return approach(limit, Size(limit.m_width, size.m_height));
}

void Rellu::continue_series(const Document& document,
    Transaction& transaction, const NodeId& cell, std::size_t index) {
  auto pending = std::vector<NodeId>({cell});
  while(!pending.empty()) {
    auto id = pending.back();
    pending.pop_back();
    auto& node = document.get(id);
    pending.insert(
      pending.end(), node.m_children.begin(), node.m_children.end());
    if(auto shape = node.get_shape();
        shape && !shape->m_repeat_fills.empty()) {
      auto& fill =
        shape->m_repeat_fills[index % shape->m_repeat_fills.size()];
      if(shape->m_style.m_fill != fill) {
        auto copy = *shape;
        copy.m_style.m_fill = fill;
        transaction.replace_payload(id, Box<Shape>(std::move(copy)));
      }
      continue;
    }
    auto text = node.get_text();
    if(!text || text->m_repeat_data.empty()) {
      continue;
    }
    auto& value = text->m_repeat_data[index % text->m_repeat_data.size()];
    if(*text->m_content == value) {
      continue;
    }
    auto copy = *text;
    copy.m_content = Shared<std::u16string>(value);
    if(!copy.m_runs.empty()) {
      auto run = copy.m_runs.front();
      run.m_length = value.size();
      copy.m_runs = std::vector{run};
    }
    copy.m_layout = std::nullopt;
    transaction.replace_payload(id, Box<Text>(std::move(copy)));
    name_after_content(document, transaction, id, value);
  }
}

NodeId Rellu::find_spanned_grid(
    const Document& document, const NodeId& first, const NodeId& second) {
  auto ancestor = first;
  auto cell = NodeId();
  while(ancestor != second && !is_ancestor(document, ancestor, second)) {
    auto node = document.find(ancestor);
    if(!node || node->m_parent.is_nil()) {
      return NodeId();
    }
    cell = ancestor;
    ancestor = node->m_parent;
  }
  if(cell.is_nil() || ancestor == second) {
    return NodeId();
  }
  if(!is_shown_as_repeat_grid(document, ancestor)) {
    return NodeId();
  }
  return ancestor;
}

RepeatGridCommand::RepeatGridCommand(
  std::vector<NodeId> nodes, TextMeasurer measurer) noexcept
  : m_nodes(std::move(nodes)),
    m_measurer(std::move(measurer)) {}

const NodeId& RepeatGridCommand::get_grid() const {
  return m_grid;
}

std::string RepeatGridCommand::get_label() const {
  return "Make Repeat Grid";
}

void RepeatGridCommand::apply(
    const Document& document, Transaction& transaction) {
  auto nodes = get_repeatable(document, m_nodes);
  if(nodes.empty()) {
    throw std::invalid_argument("There is nothing to repeat.");
  }
  for(auto& id : nodes) {
    if(document.get(id).get_artboard()) {
      throw std::invalid_argument("An artboard can not be repeated.");
    }
  }
  for(auto& id : nodes) {
    if(!document.get(id).m_header.m_is_visible) {
      auto shown = document.get(id).m_header;
      shown.m_is_visible = true;
      transaction.replace_header(std::move(shown));
    }
  }
  sort_by_z_order(document, nodes);
  auto is_cell = nodes.size() == 1 &&
    is_plain_group(document.get(nodes.front())) &&
    !has_visual_styles(document.get(nodes.front()).m_header);
  auto [parent, index] = find_wrapper_placement(
    document, nodes, is_cell ? std::nullopt : m_container);
  m_unedited_mains = m_container ?
    find_left_mains(document, nodes, parent) : std::vector<NodeId>();
  auto inverse = invert(get_world_transform(document, parent));
  if(!inverse) {
    throw std::invalid_argument("The container's transform is singular.");
  }
  auto bounds = std::optional<Rect>();
  auto drawn = std::optional<Rect>();
  for(auto& id : nodes) {
    auto transform = *inverse * get_world_transform(document, id);
    if(auto rect = get_bounds(
        document, id, transform, BoundsType::GEOMETRY, m_measurer)) {
      bounds = bounds ? unite(*bounds, *rect) : *rect;
    }
    if(auto rect =
        get_bounds(document, id, transform, BoundsType::DRAW, m_measurer)) {
      drawn = drawn ? unite(*drawn, *rect) : *rect;
    }
  }
  if(!bounds) {
    throw std::invalid_argument("There is nothing to repeat.");
  }
  auto header = NodeHeader();
  if(is_cell && document.get(nodes.front()).m_header.m_has_custom_name) {
    header.m_name = document.get(nodes.front()).m_header.m_name;
    header.m_has_custom_name = true;
  } else {
    header.m_name = make_node_name(
      document, std::string(localize("name", "Repeat Grid")) + ' ');
  }
  auto origin = drawn ? *drawn : *bounds;
  header.m_transform = make_translation(origin.m_x, origin.m_y);
  auto container = find_rendered_node(document, parent);
  auto layout = container ? container->get_group() : nullptr;
  auto is_stacked = layout && layout->m_stack;
  if(is_cell) {
    if(is_stacked) {
      header.m_stack_margin = get_item_margin(document, nodes.front());
    }
  } else {
    header.m_stack_margin = get_wrapper_margin(document, parent, nodes);
  }
  auto group = Group();
  group.m_repeat_grid = RepeatGrid(Size(std::ceil(origin.m_width - TOLERANCE),
    std::ceil(origin.m_height - TOLERANCE)), DEFAULT_REPEAT_SPACING,
    DEFAULT_REPEAT_SPACING, 1, 1, origin.get_size());
  m_grid = transaction.insert(parent, index, std::move(header), group);
  if(is_cell) {
    ReparentCommand(nodes, m_grid, 0, EmptiedParents::GROUPS).apply(
      document, transaction);
    record_grid_constraints(document, transaction, m_grid, m_measurer);
    return;
  }
  auto margins = std::vector<std::optional<double>>();
  auto has_background = true;
  if(is_stacked) {
    for(auto& id : nodes) {
      margins.push_back(get_item_margin(document, id));
    }
    auto& siblings = document.get(parent).m_children;
    has_background = !layout->m_stack->m_has_background ||
      std::find(nodes.begin(), nodes.end(), siblings.front()) == nodes.end();
  }
  auto cell = NodeHeader();
  cell.m_is_naming_disabled = true;
  cell.m_transform = make_translation(-origin.m_x, -origin.m_y);
  auto cell_id = transaction.append(m_grid, std::move(cell), Group());
  ReparentCommand(nodes, cell_id, 0, EmptiedParents::GROUPS).apply(
    document, transaction);
  if(is_stacked) {
    auto margin = document.get(m_grid).m_header.m_stack_margin;
    if(!margin) {
      margin = get_arrival_margin(document, m_grid, has_background);
    }
    if(margin) {
      auto header = document.get(cell_id).m_header;
      header.m_stack_margin = margin;
      transaction.replace_header(std::move(header));
    }
  }
  for(auto i = std::size_t(0); i != margins.size(); ++i) {
    auto moved = document.get(nodes[i]).m_header;
    if(margins[i] && moved.m_stack_margin != margins[i]) {
      moved.m_stack_margin = margins[i];
      transaction.replace_header(std::move(moved));
    }
  }
  record_grid_constraints(document, transaction, m_grid, m_measurer);
}

void RepeatGridCommand::set_container(const NodeId& container) {
  m_container = container;
}

std::optional<std::vector<NodeId>> RepeatGridCommand::get_selection() const {
  return std::vector{m_grid};
}

std::vector<NodeId> RepeatGridCommand::get_unedited_mains() const {
  return m_unedited_mains;
}

UngroupGridCommand::UngroupGridCommand(
  std::vector<NodeId> nodes, TextMeasurer measurer) noexcept
  : m_nodes(std::move(nodes)),
    m_measurer(std::move(measurer)) {}

std::string UngroupGridCommand::get_label() const {
  if(m_nodes.size() > 1) {
    return "Ungroup Grids";
  }
  return "Ungroup Grid";
}

void UngroupGridCommand::apply(
    const Document& document, Transaction& transaction) {
  m_selection.clear();
  for(auto& id : get_top_level(document, m_nodes)) {
    if(!is_rendered_grid(document, id)) {
      continue;
    }
    materialize_reference(document, transaction, id);
    auto group = *document.get(id).get_group();
    group.m_repeat_grid = std::nullopt;
    transaction.replace_payload(id, std::move(group));
    auto grid = document.get(id).m_header;
    auto cells = document.get(id).m_children;
    auto is_unwrapped = !cells.empty() &&
      document.get(cells.front()).m_children.size() == 1;
    for(auto& cell : cells) {
      auto& node = document.get(cell);
      if(is_unwrapped) {
        auto extra = std::vector<NodeId>();
        if(node.m_children.size() > 1) {
          extra.assign(node.m_children.begin() + 1, node.m_children.end());
        }
        for(auto& child : extra) {
          transaction.remove(child);
        }
        continue;
      }
      auto header = node.m_header;
      header.m_is_naming_disabled = false;
      if(grid.m_has_custom_name && !header.m_has_custom_name) {
        header.m_name = grid.m_name;
        header.m_has_custom_name = true;
      } else if(header.m_name.empty()) {
        header.m_name = make_node_name(
          document, std::string(localize("name", "Group")) + ' ');
      }
      if(header != node.m_header) {
        transaction.replace_header(std::move(header));
      }
    }
    if(is_unwrapped) {
      auto unwrap = UngroupCommand(cells, "Ungroup", m_measurer);
      unwrap.apply(document, transaction);
    }
    auto dissolve = UngroupCommand(std::vector{id}, "Ungroup", m_measurer);
    dissolve.apply(document, transaction);
    if(auto selection = dissolve.get_selection()) {
      m_selection.insert(m_selection.end(), selection->begin(),
        selection->end());
    }
  }
}

std::optional<std::vector<NodeId>> UngroupGridCommand::get_selection() const {
  return m_selection;
}

struct ResizeRepeatGridCommand::Progress {
  struct Entry {
    NodeId m_parent;
    NodeHeader m_header;
    Payload m_payload;
  };
  RepeatGrid m_start;
  std::optional<std::int64_t> m_cell_layers;
  std::int64_t m_created_layers = 0;
  std::map<std::pair<int, int>, std::vector<Entry>> m_removed;
};

ResizeRepeatGridCommand::ResizeRepeatGridCommand(
  const NodeId& grid, Size size, std::int64_t maximum) noexcept
  : m_grid(grid),
    m_size(size),
    m_maximum(maximum) {}

std::optional<std::int64_t>
    ResizeRepeatGridCommand::get_cell_layers() const {
  return m_progress ? m_progress->m_cell_layers : std::nullopt;
}

void ResizeRepeatGridCommand::set_cell_layers(std::int64_t layers) {
  m_cell_layers = layers;
}

std::int64_t ResizeRepeatGridCommand::get_created_layers() const {
  return m_progress ? m_progress->m_created_layers : 0;
}

std::string ResizeRepeatGridCommand::get_label() const {
  return "Resize";
}

void ResizeRepeatGridCommand::apply(
    const Document& document, Transaction& transaction) {
  auto grid = get_grid(document, m_grid);
  auto cells = document.get(m_grid).m_children;
  if(cells.empty()) {
    throw std::invalid_argument("The repeat grid has no cells.");
  }
  auto size = Size(std::max(m_size.m_width, MINIMUM_CELL),
    std::max(m_size.m_height, MINIMUM_CELL));
  auto old_columns = std::max(grid.m_column_count, 1);
  auto old_rows = std::max(1, (static_cast<int>(cells.size()) +
    old_columns - 1) / old_columns);
  if(!m_progress) {
    m_progress = std::make_shared<Progress>();
    m_progress->m_start = grid;
    m_progress->m_start.m_column_count = old_columns;
    m_progress->m_start.m_row_count = old_rows;
  }
  auto& start = m_progress->m_start;
  auto counts = count_cells(grid, size, old_rows);
  if(count_added_cells(start, counts) > 0) {
    if(!m_progress->m_cell_layers) {
      auto layers =
        m_cell_layers ? *m_cell_layers : count_cell_layers(document, m_grid);
      m_progress->m_cell_layers = std::max(layers, std::int64_t(1));
    }
    auto maximum = m_maximum / *m_progress->m_cell_layers;
    size = limit_repeat_size(start, size, old_rows, maximum);
    counts = count_cells(grid, size, old_rows);
    if(count_added_cells(start, counts) > maximum) {
      counts.m_columns = std::min(counts.m_columns, start.m_column_count);
      counts.m_rows = std::min(counts.m_rows, start.m_row_count);
    }
  }
  m_progress->m_created_layers =
    count_added_cells(start, counts) * m_progress->m_cell_layers.value_or(0);
  auto [columns, rows] = counts;
  if(size == grid.m_size && columns == grid.m_column_count &&
      rows == grid.m_row_count &&
      static_cast<int>(cells.size()) == columns * rows) {
    return;
  }
  auto find = [&] (int row, int column) {
    auto index = static_cast<std::size_t>(row * old_columns + column);
    if(row < old_rows && column < old_columns && index < cells.size()) {
      return cells[index];
    }
    return NodeId();
  };
  auto restore = [&] (int row, int column) {
    auto entry = m_progress->m_removed.find(std::pair(row, column));
    if(entry == m_progress->m_removed.end() ||
        document.find(entry->second.front().m_header.m_id)) {
      return NodeId();
    }
    auto entries = std::move(entry->second);
    m_progress->m_removed.erase(entry);
    auto root = NodeId();
    for(auto& removed : entries) {
      if(root.is_nil()) {
        root = transaction.append(m_grid, std::move(removed.m_header),
          std::move(removed.m_payload));
      } else {
        transaction.append(removed.m_parent, std::move(removed.m_header),
          std::move(removed.m_payload));
      }
    }
    return root;
  };
  auto update = [&] {
    auto group = *document.get(m_grid).get_group();
    group.m_repeat_grid->m_column_count = columns;
    group.m_repeat_grid->m_row_count = rows;
    group.m_repeat_grid->m_size = size;
    transaction.replace_payload(m_grid, std::move(group));
    layout_repeat_grid(document, transaction, m_grid);
  };
  if(columns == old_columns && rows == old_rows &&
      static_cast<int>(cells.size()) == columns * rows) {
    update();
    return;
  }
  auto order = std::vector<NodeId>();
  auto kept = std::unordered_set<NodeId>();
  for(auto row = 0; row != rows; ++row) {
    for(auto column = 0; column != columns; ++column) {
      auto cell = find(row, column);
      if(!cell.is_nil()) {
        order.push_back(cell);
        kept.insert(cell);
        continue;
      }
      if(auto restored = restore(row, column); !restored.is_nil()) {
        continue_series(document, transaction, restored,
          static_cast<std::size_t>(row * columns + column));
        order.push_back(restored);
        continue;
      }
      auto source = find(
        std::min(row, old_rows - 1), std::min(column, old_columns - 1));
      if(source.is_nil()) {
        source = cells.back();
      }
      auto copy = copy_into(document, transaction, source, m_grid);
      if(!copy.is_nil()) {
        continue_series(document, transaction, copy,
          static_cast<std::size_t>(row * columns + column));
        order.push_back(copy);
      }
    }
  }
  for(auto i = std::size_t(0); i != cells.size(); ++i) {
    auto& cell = cells[i];
    if(kept.contains(cell)) {
      continue;
    }
    auto entries = std::vector<Progress::Entry>();
    auto pending = std::vector<NodeId>({cell});
    while(!pending.empty()) {
      auto id = pending.front();
      pending.erase(pending.begin());
      auto& node = document.get(id);
      entries.push_back(
        Progress::Entry(node.m_parent, node.m_header, node.m_payload));
      pending.insert(
        pending.end(), node.m_children.begin(), node.m_children.end());
    }
    auto row = static_cast<int>(i) / old_columns;
    auto column = static_cast<int>(i) % old_columns;
    m_progress->m_removed.insert_or_assign(
      std::pair(row, column), std::move(entries));
    transaction.remove(cell);
  }
  reorder_children(document, transaction, m_grid, order);
  update();
}

bool ResizeRepeatGridCommand::merge(const Command& command) {
  auto resize = dynamic_cast<const ResizeRepeatGridCommand*>(&command);
  if(!resize || resize->m_grid != m_grid) {
    return false;
  }
  m_size = resize->m_size;
  resize->m_progress = m_progress;
  return true;
}

SetRepeatGridSpacingCommand::SetRepeatGridSpacingCommand(
  std::vector<NodeId> nodes, Orientation orientation, double spacing) noexcept
  : m_nodes(std::move(nodes)),
    m_orientation(orientation),
    m_spacing(spacing) {}

std::string SetRepeatGridSpacingCommand::get_label() const {
  return "Spacing";
}

void SetRepeatGridSpacingCommand::apply(
    const Document& document, Transaction& transaction) {
  for(auto& id : get_top_level(document, m_nodes)) {
    if(!is_repeat_grid(document, id)) {
      continue;
    }
    auto group = *document.get(id).get_group();
    auto& grid = *group.m_repeat_grid;
    if(m_orientation == Orientation::HORIZONTAL) {
      auto spacing =
        std::max(m_spacing, MINIMUM_CELL - grid.m_cell_size.m_width);
      auto old_extent = get_repeat_extent(
        grid.m_column_count, grid.m_cell_size.m_width, grid.m_column_spacing);
      auto extent = get_repeat_extent(
        grid.m_column_count, grid.m_cell_size.m_width, spacing);
      grid.m_size.m_width += extent - old_extent;
      grid.m_column_spacing = spacing;
    } else {
      auto spacing =
        std::max(m_spacing, MINIMUM_CELL - grid.m_cell_size.m_height);
      auto old_extent = get_repeat_extent(
        grid.m_row_count, grid.m_cell_size.m_height, grid.m_row_spacing);
      auto extent = get_repeat_extent(
        grid.m_row_count, grid.m_cell_size.m_height, spacing);
      grid.m_size.m_height += extent - old_extent;
      grid.m_row_spacing = spacing;
    }
    if(group == *document.get(id).get_group()) {
      continue;
    }
    transaction.replace_payload(id, std::move(group));
    layout_repeat_grid(document, transaction, id);
  }
}

bool SetRepeatGridSpacingCommand::merge(const Command& command) {
  auto spacing = dynamic_cast<const SetRepeatGridSpacingCommand*>(&command);
  if(!spacing || spacing->m_nodes != m_nodes ||
      spacing->m_orientation != m_orientation) {
    return false;
  }
  m_spacing = spacing->m_spacing;
  return true;
}

std::vector<std::unique_ptr<Command>> Rellu::make_repeat_grid_resizes(
    const Document& document, const std::vector<NodeId>& grids,
    Orientation orientation, double extent, std::int64_t maximum) {
  auto commands = std::vector<std::unique_ptr<Command>>();
  for(auto& grid : grids) {
    auto size = get_grid(document, grid).m_size;
    if(orientation == Orientation::HORIZONTAL) {
      size.m_width = extent;
    } else {
      size.m_height = extent;
    }
    commands.push_back(std::make_unique<ResizeRepeatGridCommand>(
      grid, size, maximum / static_cast<std::int64_t>(grids.size())));
  }
  return commands;
}

std::unique_ptr<Command> Rellu::make_ungroup_grid_command(
    const Document& document, const std::vector<NodeId>& targets,
    const TextMeasurer& measurer) {
  auto nodes = get_top_level(document, targets);
  if(nodes.empty() || !std::all_of(nodes.begin(), nodes.end(),
      [&] (const auto& id) { return is_rendered_grid(document, id); })) {
    return nullptr;
  }
  return std::make_unique<UngroupGridCommand>(std::move(nodes), measurer);
}

void Rellu::add_repeat_grid_commands(
    CommandRegistry& registry, TextMeasurer measurer) {
  registry.add("object.repeat_grid", [=] (const auto& document,
      const auto& targets) -> std::unique_ptr<Command> {
    auto nodes = get_repeatable(document, targets);
    if(nodes.empty() || std::any_of(nodes.begin(), nodes.end(),
        [&] (const auto& id) { return document.get(id).get_artboard(); }) ||
        std::all_of(nodes.begin(), nodes.end(),
          [&] (const auto& id) { return is_repeat_grid(document, id); }) ||
        std::none_of(nodes.begin(), nodes.end(), [&] (const auto& id) {
          return has_local_bounds(
            document, id, BoundsType::GEOMETRY, measurer);
        })) {
      return nullptr;
    }
    return std::make_unique<RepeatGridCommand>(std::move(nodes), measurer);
  });
}

TextSeriesCommand::TextSeriesCommand(
  const NodeId& text, std::vector<std::u16string> lines) noexcept
  : m_text(text),
    m_lines(std::move(lines)) {}

std::string TextSeriesCommand::get_label() const {
  return "Import";
}

void TextSeriesCommand::apply(
    const Document& document, Transaction& transaction) {
  auto lines = m_lines;
  std::erase_if(lines, [] (const auto& line) { return line.empty(); });
  auto node = document.find(m_text);
  if(!node || !node->get_text() || lines.empty()) {
    throw std::invalid_argument("There is no text to fill.");
  }
  if(is_in_instance(document, m_text)) {
    transaction.replace_payload(m_text,
      Box<Text>(show_line(*node->get_text(), lines.front())));
    name_after_content(document, transaction, m_text, lines.front());
    return;
  }
  for(auto& counterpart : find_counterparts(document, m_text)) {
    auto text = document.get(counterpart.m_node).get_text();
    if(!text) {
      continue;
    }
    auto& line = lines[counterpart.m_index % lines.size()];
    auto copy = show_line(*text, line);
    copy.m_repeat_data = lines;
    transaction.replace_payload(
      counterpart.m_node, Box<Text>(std::move(copy)));
    name_after_content(document, transaction, counterpart.m_node, line);
  }
}

std::optional<std::vector<NodeId>> TextSeriesCommand::get_selection() const {
  return std::vector{m_text};
}

ImageSeriesCommand::ImageSeriesCommand(const NodeId& shape,
  std::vector<Fill> fills, std::vector<ImageResource> images,
  std::string name) noexcept
  : m_shape(shape),
    m_fills(std::move(fills)),
    m_images(std::move(images)),
    m_name(std::move(name)) {}

std::string ImageSeriesCommand::get_label() const {
  return "Import";
}

void ImageSeriesCommand::apply(
    const Document& document, Transaction& transaction) {
  auto node = document.find(m_shape);
  if(!node || !node->get_shape() || m_fills.empty()) {
    throw std::invalid_argument("There is no shape to fill.");
  }
  for(auto& image : m_images) {
    if(!document.get_resources().m_images.contains(image.m_id)) {
      transaction.add_image(image);
    }
  }
  auto rename = [&] (const NodeId& id) {
    auto& header = document.get(id).m_header;
    if(!m_name.empty() &&
        (!header.m_has_custom_name || header.m_has_external_name) &&
        header.m_name != m_name) {
      auto renamed = header;
      renamed.m_name = m_name;
      renamed.m_has_custom_name = true;
      renamed.m_has_external_name = true;
      transaction.replace_header(std::move(renamed));
    }
  };
  auto counterparts = find_counterparts(document, m_shape);
  auto index = std::size_t(0);
  for(auto& counterpart : counterparts) {
    if(counterpart.m_node == m_shape) {
      index = counterpart.m_index;
    }
  }
  auto& shape = *node->get_shape();
  auto fills = std::vector<Fill>();
  if(m_fills.size() > 1) {
    fills = m_fills;
  } else if(!shape.m_repeat_fills.empty()) {
    fills = shape.m_repeat_fills;
    while(fills.size() <= index) {
      fills.push_back(fills[fills.size() - shape.m_repeat_fills.size()]);
    }
    fills[index % fills.size()] = m_fills.front();
  } else if(counterparts.size() > 1 && index > 0 &&
      std::holds_alternative<ImageFill>(shape.m_style.m_fill)) {
    fills.resize(2);
    fills[index % 2] = m_fills.front();
    fills[1 - index % 2] = shape.m_style.m_fill;
  }
  if(is_in_instance(document, m_shape)) {
    rename(m_shape);
    auto copy = shape;
    copy.m_style.m_fill = m_fills.front();
    transaction.replace_payload(m_shape, Box<Shape>(std::move(copy)));
    return;
  }
  auto cells = fills;
  if(cells.empty()) {
    cells.push_back(m_fills.front());
  }
  for(auto& counterpart : counterparts) {
    auto target = document.get(counterpart.m_node).get_shape();
    if(!target) {
      continue;
    }
    rename(counterpart.m_node);
    auto copy = *target;
    copy.m_style.m_fill = cells[counterpart.m_index % cells.size()];
    copy.m_repeat_fills = fills;
    transaction.replace_payload(
      counterpart.m_node, Box<Shape>(std::move(copy)));
  }
}

std::optional<std::vector<NodeId>> ImageSeriesCommand::get_selection() const {
  return std::vector{m_shape};
}

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <unordered_map>
#include <variant>
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Editor/Selection.hpp"

using namespace Rellu;

namespace {
  bool is_cell(const Document& document, const NodeId& id) {
    auto& parent = document.get(id).m_parent;
    return !parent.is_nil() && is_shown_as_repeat_grid(document, parent);
  }

  bool is_boundary(const Document& document, const NodeId& id) {
    if(is_shown_as_repeat_grid(document, id) || is_cell(document, id)) {
      return true;
    }
    auto node = find_rendered_node(document, id);
    if(!node) {
      return false;
    }
    if(auto shape = node->get_shape()) {
      return std::holds_alternative<CompoundShape>(shape->m_geometry);
    }
    auto group = node->get_group();
    if(!group) {
      return false;
    }
    if(group->m_component_instance || group->m_mask || group->m_stack) {
      return true;
    }
    auto parent = find_rendered_node(document, document.get(id).m_parent);
    return parent && parent->get_group() && parent->get_group()->m_stack;
  }

  class SelectionBuilder {
    public:
      SelectionBuilder(
        const Document& document, const std::vector<NodeId>& nodes);

      bool is_appendable(const NodeId& id);
      void add(const NodeId& id);
      std::vector<NodeId> get_nodes() const;
      std::size_t get_size() const;

    private:
      const Document* m_document;
      std::vector<NodeId> m_nodes;
      std::size_t m_first;
      std::unordered_map<NodeId, std::size_t> m_positions;
      std::unordered_map<NodeId, std::size_t> m_counts;
      std::unordered_map<NodeId, NodeId> m_boundaries;

      const NodeId& get_first();
      NodeId find_boundary(const NodeId& id);
      bool is_artboard(const NodeId& id) const;
      bool is_sibling_cell(const NodeId& id);
      void append(const NodeId& id);
      void remove(const NodeId& id);
      void remove_related(const NodeId& id);
      void reset(const NodeId& id);
  };

  SelectionBuilder::SelectionBuilder(
      const Document& document, const std::vector<NodeId>& nodes)
      : m_document(&document),
        m_first(0) {
    for(auto& node : nodes) {
      append(node);
    }
  }

  bool SelectionBuilder::is_appendable(const NodeId& id) {
    if(m_positions.empty() || m_positions.contains(id) ||
        m_counts.contains(id)) {
      return false;
    }
    auto ancestor = m_document->get(id).m_parent;
    while(!ancestor.is_nil()) {
      if(m_positions.contains(ancestor)) {
        return false;
      }
      ancestor = m_document->get(ancestor).m_parent;
    }
    auto first = get_first();
    return is_artboard(first) == is_artboard(id) &&
      find_boundary(first) == find_boundary(id) && !is_sibling_cell(id);
  }

  void SelectionBuilder::add(const NodeId& id) {
    if(m_positions.contains(id)) {
      return;
    }
    if(m_positions.empty() || is_artboard(get_first()) != is_artboard(id)) {
      reset(id);
      return;
    }
    remove_related(id);
    if(m_positions.empty()) {
      append(id);
      return;
    }
    auto outer = NodeId();
    auto current = find_boundary(get_first());
    auto boundary = find_boundary(id);
    while(!boundary.is_nil() && boundary != current && (current.is_nil() ||
        !is_ancestor(*m_document, boundary, current))) {
      outer = boundary;
      boundary = find_boundary(boundary);
    }
    while(current != boundary) {
      reset(current);
      current = find_boundary(current);
    }
    if(outer.is_nil()) {
      outer = id;
    }
    if(is_sibling_cell(outer)) {
      reset(m_document->get(outer).m_parent);
    } else {
      append(outer);
    }
  }

  std::vector<NodeId> SelectionBuilder::get_nodes() const {
    auto nodes = std::vector<NodeId>();
    nodes.reserve(m_positions.size());
    std::ranges::copy_if(m_nodes, std::back_inserter(nodes),
      [] (const auto& node) { return !node.is_nil(); });
    return nodes;
  }

  std::size_t SelectionBuilder::get_size() const {
    return m_positions.size();
  }

  const NodeId& SelectionBuilder::get_first() {
    while(m_nodes[m_first].is_nil()) {
      ++m_first;
    }
    return m_nodes[m_first];
  }

  NodeId SelectionBuilder::find_boundary(const NodeId& id) {
    auto path = std::vector<NodeId>();
    auto current = m_document->get(id).m_parent;
    while(!current.is_nil()) {
      auto known = m_boundaries.find(current);
      if(known != m_boundaries.end()) {
        current = known->second;
        break;
      }
      path.push_back(current);
      if(is_boundary(*m_document, current)) {
        break;
      }
      current = m_document->get(current).m_parent;
    }
    for(auto& container : path) {
      m_boundaries.emplace(container, current);
    }
    return current;
  }

  bool SelectionBuilder::is_artboard(const NodeId& id) const {
    return m_document->get(id).get_artboard() != nullptr;
  }

  bool SelectionBuilder::is_sibling_cell(const NodeId& id) {
    return m_document->get(id).m_parent ==
      m_document->get(get_first()).m_parent && is_cell(*m_document, id);
  }

  void SelectionBuilder::append(const NodeId& id) {
    if(!m_positions.emplace(id, m_nodes.size()).second) {
      return;
    }
    m_nodes.push_back(id);
    auto ancestor = m_document->get(id).m_parent;
    while(!ancestor.is_nil()) {
      ++m_counts[ancestor];
      ancestor = m_document->get(ancestor).m_parent;
    }
  }

  void SelectionBuilder::remove(const NodeId& id) {
    auto position = m_positions.find(id);
    m_nodes[position->second] = NodeId();
    m_positions.erase(position);
    auto ancestor = m_document->get(id).m_parent;
    while(!ancestor.is_nil()) {
      auto count = m_counts.find(ancestor);
      --count->second;
      if(count->second == 0) {
        m_counts.erase(count);
      }
      ancestor = m_document->get(ancestor).m_parent;
    }
  }

  void SelectionBuilder::remove_related(const NodeId& id) {
    auto ancestor = m_document->get(id).m_parent;
    while(!ancestor.is_nil()) {
      if(m_positions.contains(ancestor)) {
        remove(ancestor);
      }
      ancestor = m_document->get(ancestor).m_parent;
    }
    auto pending = std::vector{id};
    while(!pending.empty()) {
      auto container = pending.back();
      pending.pop_back();
      if(!m_counts.contains(container)) {
        continue;
      }
      for(auto& child : m_document->get_children(container)) {
        if(m_positions.contains(child)) {
          remove(child);
        }
        pending.push_back(child);
      }
    }
  }

  void SelectionBuilder::reset(const NodeId& id) {
    m_nodes.clear();
    m_first = 0;
    m_positions.clear();
    m_counts.clear();
    append(id);
  }
}

std::vector<NodeId> Rellu::extend_selection(const Document& document,
    const std::vector<NodeId>& nodes, const NodeId& id) {
  auto builder = SelectionBuilder(document, nodes);
  builder.add(id);
  return builder.get_nodes();
}

std::vector<NodeId> Rellu::combine_selection(const Document& document,
    const std::vector<NodeId>& nodes, bool is_range) {
  auto builder = SelectionBuilder(document, {});
  for(auto i = std::size_t(0); i != nodes.size(); ++i) {
    if(i < 2 || !is_range || builder.is_appendable(nodes[i])) {
      builder.add(nodes[i]);
    } else if(builder.get_size() == 1) {
      auto extended =
        extend_selection(document, builder.get_nodes(), nodes[i]);
      if(extended.size() == 2 && extended.back() == nodes[i]) {
        builder.add(nodes[i]);
      }
    }
  }
  return builder.get_nodes();
}

Selection::Selection(Document& document)
    : m_document(&document) {
  m_subscription = document.subscribe([this] (const ChangeSet& changes) {
    on_change(changes);
  });
}

const std::vector<NodeId>& Selection::get_nodes() const {
  return m_nodes;
}

const NodeId& Selection::get_primary() const {
  return m_primary;
}

std::size_t Selection::get_size() const {
  return m_nodes.size();
}

bool Selection::is_empty() const {
  return m_nodes.empty();
}

bool Selection::contains(const NodeId& id) const {
  return m_members.contains(id);
}

void Selection::select(const NodeId& id) {
  if(id.is_nil()) {
    clear();
  } else {
    assign(std::vector{id}, id);
  }
}

void Selection::select(const std::vector<NodeId>& nodes) {
  assign(nodes, NodeId());
}

void Selection::select(
    const std::vector<NodeId>& nodes, const NodeId& primary) {
  assign(nodes, primary);
}

void Selection::add(const NodeId& id) {
  if(!m_document->find(id)) {
    return;
  }
  if(m_members.insert(id).second) {
    m_nodes.push_back(id);
  } else if(m_primary == id) {
    return;
  }
  m_primary = id;
  m_signal();
}

void Selection::remove(const NodeId& id) {
  if(!m_members.erase(id)) {
    return;
  }
  std::erase(m_nodes, id);
  if(m_primary == id) {
    if(m_nodes.empty()) {
      m_primary = NodeId();
    } else {
      m_primary = m_nodes.back();
    }
  }
  m_signal();
}

void Selection::toggle(const NodeId& id) {
  if(contains(id)) {
    remove(id);
  } else {
    add(id);
  }
}

void Selection::extend(const NodeId& id) {
  auto node = m_document->find(id);
  auto anchor = m_document->find(m_primary);
  if(!node || !anchor || node->m_parent != anchor->m_parent ||
      (node->m_parent.is_nil() && (!m_document->is_on_canvas(id) ||
        !m_document->is_on_canvas(m_primary)))) {
    add(id);
    return;
  }
  auto& children = m_document->get_children(node->m_parent);
  auto first = std::find(children.begin(), children.end(), m_primary);
  auto last = std::find(children.begin(), children.end(), id);
  if(first > last) {
    std::swap(first, last);
  }
  assign(std::vector<NodeId>(first, last + 1), m_primary);
}

void Selection::select_all(const NodeId& container) {
  if(!container.is_nil() && !m_document->find(container)) {
    return;
  }
  select(m_document->get_children(container));
}

void Selection::clear() {
  assign(std::vector<NodeId>(), NodeId());
}

Subscription Selection::subscribe(std::function<void ()> observer) {
  return m_signal.subscribe(std::move(observer));
}

bool Selection::assign(std::vector<NodeId> nodes, const NodeId& primary) {
  auto members = std::unordered_set<NodeId>();
  std::erase_if(nodes, [&] (const auto& id) {
    return !m_document->find(id) || !members.insert(id).second;
  });
  auto selected_primary = NodeId();
  if(members.contains(primary)) {
    selected_primary = primary;
  } else if(!nodes.empty()) {
    selected_primary = nodes.back();
  }
  if(nodes == m_nodes && selected_primary == m_primary) {
    return false;
  }
  m_nodes = std::move(nodes);
  m_members = std::move(members);
  m_primary = selected_primary;
  m_signal();
  return true;
}

void Selection::on_change(const ChangeSet& changes) {
  if(changes.m_removed.empty() || m_nodes.empty()) {
    return;
  }
  auto count = std::erase_if(m_nodes, [&] (const auto& id) {
    if(m_document->find(id)) {
      return false;
    }
    m_members.erase(id);
    return true;
  });
  if(count == 0) {
    return;
  }
  if(!m_members.contains(m_primary)) {
    if(m_nodes.empty()) {
      m_primary = NodeId();
    } else {
      m_primary = m_nodes.back();
    }
  }
  m_signal();
}

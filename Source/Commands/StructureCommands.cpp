#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include "Rellu/Commands/ArtboardCommands.hpp"
#include "Rellu/Commands/ArtboardPlacement.hpp"
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CopyNames.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/Detachment.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/Layouts.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Localization/Localization.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"

using namespace Rellu;

namespace {
  constexpr auto DEFAULT_STACK_MARGIN = 10.0;

  using Mapping = std::unordered_map<NodeId, NodeId>;

  bool is_tree_root(const Document& document, const NodeId& id) {
    return document.get(id).m_parent.is_nil() && !document.is_on_canvas(id);
  }

  bool is_in_instance(const Document& document, const NodeId& id) {
    for(auto node = document.find(id); node;
        node = document.find(node->m_parent)) {
      if(auto group = node->get_group(); group && group->m_component_instance) {
        return true;
      }
    }
    return false;
  }

  void place_after(Transaction& transaction, std::vector<NodeId>& children,
      const NodeId& parent, const NodeId& id, const NodeId& predecessor) {
    auto position = std::find(children.begin(), children.end(), id);
    auto previous = std::optional<std::size_t>();
    if(position != children.end()) {
      previous = static_cast<std::size_t>(position - children.begin());
      children.erase(position);
    }
    auto index = std::size_t(0);
    if(!predecessor.is_nil()) {
      index = static_cast<std::size_t>(std::find(
        children.begin(), children.end(), predecessor) - children.begin()) + 1;
    }
    children.insert(children.begin() + index, id);
    if(previous != index) {
      transaction.move(id, parent, index);
    }
  }

  double get_reparented_rotation(const Document& document, const NodeId& id) {
    auto& node = document.get(id);
    auto rotation = node.m_header.m_rotation;
    if(auto parent = document.find(node.m_parent);
        parent && !parent->get_artboard()) {
      rotation += parent->m_header.m_rotation;
    }
    if(std::abs(rotation) != 360) {
      rotation = std::fmod(rotation, 360);
    }
    return rotation;
  }

  void set_rotation(const Document& document, Transaction& transaction,
      const NodeId& id, double rotation) {
    auto& node = document.get(id);
    if(node.get_artboard() || node.get_reference() ||
        node.m_header.m_transform_3d) {
      return;
    }
    auto header = node.m_header;
    header.m_rotation = fit_rotation(rotation, header.m_transform);
    if(header != node.m_header) {
      transaction.replace_header(std::move(header));
    }
  }

  void reparent(const Document& document, Transaction& transaction,
      const std::vector<NodeId>& nodes, const NodeId& parent,
      std::size_t index, bool is_rotation_carried) {
    auto inverse = invert(get_world_transform(document, parent));
    if(!inverse) {
      throw std::invalid_argument("The container's transform is singular.");
    }
    auto transforms = std::vector<Matrix>();
    transforms.reserve(nodes.size());
    for(auto& id : nodes) {
      transforms.push_back(*inverse * get_world_transform(document, id));
    }
    auto children = document.get_children(parent);
    auto members = std::unordered_set<NodeId>(nodes.begin(), nodes.end());
    auto remaining = std::vector<NodeId>();
    for(auto& child : children) {
      if(!members.contains(child)) {
        remaining.push_back(child);
      }
    }
    auto predecessor = NodeId();
    index = std::min(index, remaining.size());
    if(index != 0) {
      predecessor = remaining[index - 1];
    }
    for(auto i = std::size_t(0); i != nodes.size(); ++i) {
      auto& id = nodes[i];
      auto is_moved =
        is_rotation_carried && document.get(id).m_parent != parent;
      auto rotation = get_reparented_rotation(document, id);
      place_after(transaction, children, parent, id, predecessor);
      predecessor = id;
      if(get_transform(document, id) != transforms[i]) {
        set_transform(document, transaction, id, transforms[i]);
      }
      if(is_moved) {
        set_rotation(document, transaction, id, rotation);
      }
    }
  }

  std::vector<NodeId> arrange(const std::vector<NodeId>& children,
      const std::unordered_set<NodeId>& selection, Arrangement arrangement,
      auto is_member) {
    auto positions = std::vector<std::size_t>();
    auto order = std::vector<NodeId>();
    for(auto i = std::size_t(0); i != children.size(); ++i) {
      if(is_member(children[i])) {
        positions.push_back(i);
        order.push_back(children[i]);
      }
    }
    auto is_selected = [&] (const auto& id) {
      return selection.contains(id);
    };
    if(arrangement == Arrangement::BRING_TO_FRONT) {
      std::stable_partition(order.begin(), order.end(),
        [&] (const auto& id) { return !is_selected(id); });
    } else if(arrangement == Arrangement::SEND_TO_BACK) {
      std::stable_partition(order.begin(), order.end(), is_selected);
    } else if(arrangement == Arrangement::BRING_FORWARD) {
      for(auto i = order.size(); i-- > 1;) {
        if(is_selected(order[i - 1]) && !is_selected(order[i])) {
          std::swap(order[i - 1], order[i]);
        }
      }
    } else {
      for(auto i = std::size_t(1); i < order.size(); ++i) {
        if(is_selected(order[i]) && !is_selected(order[i - 1])) {
          std::swap(order[i - 1], order[i]);
        }
      }
    }
    auto arranged = children;
    for(auto i = std::size_t(0); i != positions.size(); ++i) {
      arranged[positions[i]] = order[i];
    }
    return arranged;
  }

  std::vector<NodeId> arrange(const Document& document,
      const std::vector<NodeId>& children,
      const std::unordered_set<NodeId>& selection, Arrangement arrangement) {
    auto arranged = children;
    for(auto is_artboard : {true, false}) {
      arranged = arrange(arranged, selection, arrangement,
        [&] (const auto& id) {
          return (document.get(id).get_artboard() != nullptr) == is_artboard;
        });
    }
    return arranged;
  }

  void remap(NodeId& id, const Mapping& mapping) {
    if(auto entry = mapping.find(id); entry != mapping.end()) {
      id = entry->second;
    }
  }

  void remap(std::vector<NodeId>& ids, const Mapping& mapping) {
    for(auto& id : ids) {
      remap(id, mapping);
    }
  }

  template<typename V>
  void remap_keys(std::map<NodeId, V>& map, const Mapping& mapping) {
    auto remapped = std::map<NodeId, V>();
    for(auto& entry : map) {
      auto key = entry.first;
      remap(key, mapping);
      remapped.emplace(key, std::move(entry.second));
    }
    map = std::move(remapped);
  }

  void remap(std::map<NodeId, NodeId>& map, const Mapping& mapping) {
    remap_keys(map, mapping);
    for(auto& entry : map) {
      remap(entry.second, mapping);
    }
  }

  void remap(SyncMap& map, const Mapping& mapping) {
    auto remapped = SyncMap();
    for(auto [id, source] : map) {
      remap(id, mapping);
      remap(source, mapping);
      remapped.emplace(id, source);
    }
    map = std::move(remapped);
  }

  void remap(Overrides& overrides, const Mapping& mapping) {
    remap(overrides.m_added, mapping);
    remap(overrides.m_removed, mapping);
    remap(overrides.m_reordered, mapping);
    remap_keys(overrides.m_properties, mapping);
    remap(overrides.m_owners, mapping);
  }

  void remap(Payload& payload, const Mapping& mapping) {
    if(auto reference = std::get_if<Reference>(&payload)) {
      remap(reference->m_source, mapping);
    } else if(auto group = std::get_if<Group>(&payload)) {
      if(group->m_stack) {
        remap_keys(group->m_stack->m_spacing, mapping);
      }
      if(group->m_mask) {
        for(auto& shape : group->m_mask->m_shapes) {
          remap(shape.m_id, mapping);
          auto ids = Mapping();
          for(auto& id : get_ids(shape.m_layers)) {
            auto renewed = id;
            remap(renewed, mapping);
            ids.emplace(id, renewed);
          }
          shape.m_layers = renew_ids(shape.m_layers, ids);
        }
      }
      if(auto& instance = group->m_component_instance) {
        remap(instance->m_sync_map, mapping);
        remap(instance->m_overrides, mapping);
        for(auto& state : instance->m_states) {
          remap(state.m_tree, mapping);
          remap(state.m_sync_map, mapping);
          remap(state.m_overrides, mapping);
        }
      }
    }
  }

  void remap(Action& action, const Mapping& mapping) {
    if(auto transition = std::get_if<ArtboardTransition>(&action)) {
      remap(transition->m_destination, mapping);
    } else if(auto overlay = std::get_if<Overlay>(&action)) {
      remap(overlay->m_destination, mapping);
    } else if(auto playback = std::get_if<VideoPlayback>(&action)) {
      remap(playback->m_target, mapping);
    } else if(auto scroll = std::get_if<ScrollTransition>(&action)) {
      remap(scroll->m_destination, mapping);
    }
  }

  bool is_in_copy(const Document& document, const NodeId& id) {
    auto host = find_instance(document, document.get(id).m_parent);
    return !host.is_nil() &&
      !get_instance_role(document.get(host))->m_is_main;
  }

  void cover_background(const Document& document, Transaction& transaction,
      const NodeId& background) {
    auto& node = document.get(background);
    auto parent = document.find(node.m_parent);
    auto group = parent ? parent->get_group() : nullptr;
    if(!group || group->m_stack || !group->m_padding ||
        !group->m_padding->m_has_background || !node.m_header.m_is_visible ||
        parent->m_children.front() != background) {
      return;
    }
    auto payload = *group;
    auto& padding = payload.m_padding->m_padding;
    padding = Margins(std::min(padding.m_top, 0.0),
      std::min(padding.m_right, 0.0), std::min(padding.m_bottom, 0.0),
      std::min(padding.m_left, 0.0));
    transaction.replace_payload(parent->get_id(), std::move(payload));
  }

  std::unique_ptr<Document> detach(
      const Document& document, const std::vector<NodeId>& roots) {
    if(std::ranges::none_of(roots, [&] (const auto& root) {
          return is_in_copy(document, root);
        })) {
      return nullptr;
    }
    auto detached = detach_layers(document, roots);
    if(!detached) {
      return nullptr;
    }
    auto transaction = Transaction(*detached);
    for(auto& root : roots) {
      if(is_in_copy(document, root)) {
        for(auto& role : find_detached_roles(*detached, root)) {
          auto group = *detached->get(role.first).get_group();
          group.m_component_instance = role.second;
          transaction.replace_payload(role.first, std::move(group));
        }
      }
    }
    transaction.commit();
    return detached;
  }

  std::vector<NodeId> find_mask_ids(const Node& node) {
    auto ids = std::vector<NodeId>();
    auto group = node.get_group();
    if(!group || !group->m_mask) {
      return ids;
    }
    for(auto& shape : group->m_mask->m_shapes) {
      auto layers = get_ids(shape.m_layers);
      ids.insert(ids.end(), layers.begin(), layers.end());
      ids.push_back(shape.m_id);
    }
    std::erase_if(ids, [] (const auto& id) { return id.is_nil(); });
    return ids;
  }

  std::vector<NodeId> collect_subtree(const Document& document,
      const NodeId& root, Mapping& mapping, std::vector<NodeId>& trees) {
    auto subtree = std::vector<NodeId>();
    auto pending = std::vector<NodeId>();
    pending.push_back(root);
    while(!pending.empty()) {
      auto id = pending.back();
      pending.pop_back();
      if(!mapping.emplace(id, generate_node_id()).second) {
        continue;
      }
      subtree.push_back(id);
      auto& node = document.get(id);
      for(auto& mask : find_mask_ids(node)) {
        mapping.emplace(mask, generate_node_id());
      }
      if(auto group = node.get_group(); group && group->m_component_instance) {
        for(auto& state : group->m_component_instance->m_states) {
          if(document.find(state.m_tree)) {
            trees.push_back(state.m_tree);
          }
        }
      }
      pending.insert(
        pending.end(), node.m_children.rbegin(), node.m_children.rend());
    }
    return subtree;
  }

  std::pair<NodeHeader, Payload> make_copy(
      const Document& document, const NodeId& id, const Mapping& mapping) {
    auto& node = document.get(id);
    auto header = node.m_header;
    header.m_id = mapping.at(id);
    auto payload = node.m_payload;
    remap(payload, mapping);
    return std::pair(std::move(header), std::move(payload));
  }

  void insert_descendants(const Document& document, Transaction& transaction,
      const std::vector<NodeId>& subtree, const Mapping& mapping) {
    for(auto i = std::size_t(1); i < subtree.size(); ++i) {
      auto copy = make_copy(document, subtree[i], mapping);
      transaction.append(mapping.at(document.get(subtree[i]).m_parent),
        std::move(copy.first), std::move(copy.second));
    }
  }

  void copy_overrides(const Document& document, const Document& source,
      Transaction& transaction, const std::vector<NodeId>& subtree,
      const Mapping& mapping) {
    auto layers = subtree;
    for(auto& id : subtree) {
      auto ids = find_mask_ids(source.get(id));
      layers.insert(layers.end(), ids.begin(), ids.end());
    }
    auto parent = document.get(subtree.front()).m_parent;
    for(auto owner = find_instance(document, parent); !owner.is_nil() &&
        !get_instance_role(document.get(owner))->m_is_main;
        owner = find_instance(document, document.get(owner).m_parent)) {
      auto group = *document.get(owner).get_group();
      auto& properties =
        group.m_component_instance->m_overrides.m_properties;
      auto is_changed = false;
      for(auto& layer : layers) {
        if(auto names = properties.find(layer); names != properties.end()) {
          properties.insert_or_assign(mapping.at(layer), names->second);
          is_changed = true;
        }
      }
      if(is_changed) {
        transaction.replace_payload(owner, std::move(group));
      }
    }
  }

  bool is_emptied(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    if(!node || !node->m_children.empty()) {
      return false;
    }
    auto rendered = find_rendered_node(document, id);
    auto group = rendered ? rendered->get_group() : nullptr;
    return !group || !group->m_mask;
  }

  std::vector<NodeId> get_parents(
      const Document& document, const std::vector<NodeId>& nodes) {
    auto parents = std::vector<NodeId>();
    for(auto& id : nodes) {
      auto& parent = document.get(id).m_parent;
      if(!parent.is_nil() &&
          std::find(parents.begin(), parents.end(), parent) == parents.end()) {
        parents.push_back(parent);
      }
    }
    return parents;
  }

  void remove_emptied(const Document& document, Transaction& transaction,
      const std::vector<NodeId>& parents, EmptiedParents emptied) {
    if(emptied == EmptiedParents::KEPT) {
      return;
    }
    auto nodes = std::vector<NodeId>();
    for(auto& parent : parents) {
      if(is_emptied(document, parent) && (emptied == EmptiedParents::ALL ||
          !document.get(parent).get_artboard())) {
        nodes.push_back(parent);
      }
    }
    remove_layers(document, transaction, std::move(nodes));
  }

  bool is_placed(const Document& document, const NodeId& id) {
    auto root = id;
    for(auto node = document.find(id); node;
        node = document.find(node->m_parent)) {
      root = node->get_id();
    }
    return document.is_on_canvas(root);
  }

  void drop_component(const Document& document, Transaction& transaction,
      const ComponentId& id) {
    auto& components = document.get_resources().m_components;
    auto component = components.find(id);
    if(component == components.end() ||
        !find_instances(document, id).empty()) {
      return;
    }
    auto states = std::unordered_set<StateId>();
    states.insert(component->second.m_default_state);
    for(auto& state : component->second.m_states) {
      states.insert(state.m_id);
    }
    for(auto& interaction :
        std::vector<Interaction>(document.get_prototype().m_interactions)) {
      if(auto transition =
          std::get_if<StateTransition>(&interaction.m_action);
          transition && states.contains(transition->m_state)) {
        transaction.remove_interaction(interaction.m_id);
      }
    }
    auto groups = document.get_resources().m_asset_groups;
    auto element = to_string(component->second.m_master);
    for(auto& group : groups) {
      std::erase(group.m_elements, element);
    }
    if(groups != document.get_resources().m_asset_groups) {
      transaction.set_asset_groups(std::move(groups));
    }
    transaction.remove_component(id);
  }
}

ArrangeCommand::ArrangeCommand(
  std::vector<NodeId> nodes, Arrangement arrangement) noexcept
  : ArrangeCommand(std::move(nodes), arrangement, std::nullopt) {}

ArrangeCommand::ArrangeCommand(std::vector<NodeId> nodes,
  Arrangement arrangement, std::optional<Orientation> stack) noexcept
  : m_nodes(std::move(nodes)),
    m_arrangement(arrangement),
    m_stack(stack) {}

std::string ArrangeCommand::get_label() const {
  if(m_stack) {
    auto is_horizontal = *m_stack == Orientation::HORIZONTAL;
    if(m_arrangement == Arrangement::BRING_FORWARD) {
      return is_horizontal ? "Move Left" : "Move Up";
    } else if(m_arrangement == Arrangement::SEND_BACKWARD) {
      return is_horizontal ? "Move Right" : "Move Down";
    } else if(m_arrangement == Arrangement::BRING_TO_FRONT) {
      return "Move First";
    }
    return "Move Last";
  }
  if(m_arrangement == Arrangement::BRING_FORWARD) {
    return "Bring Forward";
  } else if(m_arrangement == Arrangement::SEND_BACKWARD) {
    return "Send Backward";
  } else if(m_arrangement == Arrangement::BRING_TO_FRONT) {
    return "Bring to Front";
  }
  return "Send to Back";
}

void ArrangeCommand::apply(const Document& document, Transaction& transaction) {
  auto selections = std::map<NodeId, std::unordered_set<NodeId>>();
  for(auto& id : m_nodes) {
    if(document.find(id) && !is_tree_root(document, id)) {
      selections[document.get(id).m_parent].insert(id);
    }
  }
  for(auto& selection : selections) {
    auto& parent = selection.first;
    auto children = document.get_children(parent);
    auto background = NodeId();
    auto container = document.find(parent);
    if(container && container->get_reference()) {
      auto resolution = resolve_reference(document.get_nodes(), parent);
      container = resolution ? document.find(resolution->m_source) : nullptr;
    }
    if(container) {
      if(auto group = container->get_group(); group &&
          ((group->m_stack && group->m_stack->m_has_background) ||
            (group->m_padding && group->m_padding->m_has_background)) &&
          !children.empty()) {
        background = children.front();
      }
    }
    auto items = children;
    if(!background.is_nil()) {
      items.erase(items.begin());
    }
    auto order = arrange(document, items, selection.second, m_arrangement);
    if(!background.is_nil()) {
      order.insert(order.begin(), background);
    }
    if(order == children) {
      continue;
    }
    auto predecessor = NodeId();
    for(auto& id : order) {
      if(selection.second.contains(id)) {
        place_after(transaction, children, parent, id, predecessor);
      }
      predecessor = id;
    }
  }
}

ReparentCommand::ReparentCommand(std::vector<NodeId> nodes,
  const NodeId& parent, std::size_t index, EmptiedParents emptied) noexcept
  : m_nodes(std::move(nodes)),
    m_parent(parent),
    m_index(index),
    m_emptied(emptied) {}

std::string ReparentCommand::get_label() const {
  return "Move";
}

void ReparentCommand::apply(
    const Document& document, Transaction& transaction) {
  if(!m_parent.is_nil() && !document.find(m_parent)) {
    throw std::invalid_argument("Unknown container.");
  }
  auto nodes = get_top_level(document, m_nodes);
  sort_by_z_order(document, nodes);
  auto parents = get_parents(document, nodes);
  place(document, transaction, nodes);
  remove_emptied(document, transaction, parents, m_emptied);
}

void ReparentCommand::place(const Document& document,
    Transaction& transaction, const std::vector<NodeId>& nodes) const {
  auto index = m_index;
  if(m_parent.is_nil()) {
    auto is_artboard = [&] (const NodeId& id) {
      return document.get(id).get_artboard() != nullptr;
    };
    auto artboards = static_cast<std::size_t>(std::count_if(
      document.get_canvas().begin(), document.get_canvas().end(),
      [&] (const auto& id) {
        return is_artboard(id) &&
          std::find(nodes.begin(), nodes.end(), id) == nodes.end();
      }));
    if(std::all_of(nodes.begin(), nodes.end(), is_artboard)) {
      index = std::min(index, artboards);
    } else if(std::none_of(nodes.begin(), nodes.end(), is_artboard)) {
      index = std::max(index, artboards);
    } else {
      auto boards = std::vector<NodeId>();
      auto layers = std::vector<NodeId>();
      for(auto& id : nodes) {
        if(is_artboard(id)) {
          boards.push_back(id);
        } else {
          layers.push_back(id);
        }
      }
      reparent(document, transaction, boards, m_parent,
        std::min(index, artboards), true);
      reparent(document, transaction, layers, m_parent,
        std::max(index, artboards) + boards.size(), true);
      return;
    }
  }
  reparent(document, transaction, nodes, m_parent, index, true);
}

WrapperPlacement Rellu::find_wrapper_placement(const Document& document,
    const std::vector<NodeId>& nodes, const std::optional<NodeId>& container,
    WrapperLevel level) {
  auto parent = document.get(nodes.back()).m_parent;
  if(container && container->is_nil()) {
    parent = NodeId();
    auto frame = Rect();
    for(auto& id : nodes) {
      auto artboard = find_artboard(document, id);
      if(artboard.is_nil() || artboard == parent) {
        continue;
      }
      auto& candidate = document.get(artboard).get_artboard()->m_frame;
      if(parent.is_nil() || candidate.m_y < frame.m_y ||
          (candidate.m_y == frame.m_y && candidate.m_x < frame.m_x)) {
        parent = artboard;
        frame = candidate;
      }
    }
  } else if(container && document.find(*container) &&
      std::ranges::none_of(nodes, [&] (const auto& id) {
        return id == *container || is_ancestor(document, id, *container);
      })) {
    parent = *container;
  }
  auto find_child = [&] (const NodeId& id) {
    auto child = &document.get(id);
    while(child->m_parent != parent && !child->m_parent.is_nil()) {
      child = &document.get(child->m_parent);
    }
    if(child->m_parent != parent) {
      return NodeId();
    }
    return child->get_id();
  };
  auto index = document.get_children(parent).size();
  if(level == WrapperLevel::TOPMOST) {
    for(auto& id : std::views::reverse(nodes)) {
      if(auto child = find_child(id); !child.is_nil()) {
        index = get_index(document, child) + 1;
        break;
      }
    }
  } else {
    for(auto& id : nodes) {
      if(auto child = find_child(id); !child.is_nil()) {
        index = get_index(document, child);
        break;
      }
    }
  }
  return WrapperPlacement(parent, index);
}

std::vector<NodeId> Rellu::find_left_mains(const Document& document,
    const std::vector<NodeId>& nodes, const NodeId& destination) {
  auto mains = std::vector<NodeId>();
  for(auto& id : nodes) {
    auto instance = find_instance(document, document.get(id).m_parent);
    while(!instance.is_nil() && instance != destination &&
        !is_ancestor(document, instance, destination)) {
      if(get_instance_role(document.get(instance))->m_is_main &&
          std::ranges::find(mains, instance) == mains.end()) {
        mains.push_back(instance);
      }
      instance = find_instance(document, document.get(instance).m_parent);
    }
  }
  return mains;
}

GroupCommand::GroupCommand(std::vector<NodeId> nodes, TextMeasurer measurer)
  : GroupCommand(std::move(nodes), std::string(), std::move(measurer)) {}

GroupCommand::GroupCommand(std::vector<NodeId> nodes, std::string name,
  TextMeasurer measurer) noexcept
  : m_nodes(std::move(nodes)),
    m_name(std::move(name)),
    m_measurer(std::move(measurer)) {}

const NodeId& GroupCommand::get_group() const {
  return m_group;
}

std::string GroupCommand::get_label() const {
  return "Group";
}

void GroupCommand::apply(const Document& document, Transaction& transaction) {
  auto nodes = get_top_level(document, m_nodes);
  if(nodes.empty()) {
    throw std::invalid_argument("There is nothing to group.");
  }
  for(auto& id : nodes) {
    if(document.get(id).get_artboard()) {
      throw std::invalid_argument("An artboard can not be grouped.");
    } else if(is_tree_root(document, id)) {
      throw std::invalid_argument("A component tree can not be grouped.");
    }
  }
  sort_by_z_order(document, nodes);
  auto [parent, index] = find_wrapper_placement(document, nodes, m_container);
  if(!invert(get_world_transform(document, parent))) {
    throw std::invalid_argument("The container's transform is singular.");
  }
  auto header = NodeHeader();
  header.m_name = m_name;
  if(header.m_name.empty()) {
    header.m_name = make_node_name(
      document, std::string(localize("name", "Group")) + ' ');
  }
  header.m_stack_margin = get_wrapper_margin(document, parent, nodes);
  auto container = find_rendered_node(document, parent);
  if(container && container->get_group() &&
      container->get_group()->m_repeat_grid &&
      document.get(nodes.front()).m_parent == parent) {
    header.m_transform = get_transform(document, nodes.front());
  }
  m_group = transaction.insert(parent, index, std::move(header), Group());
  m_unedited_mains = m_container ?
    find_left_mains(document, nodes, parent) : std::vector<NodeId>();
  auto parents = get_parents(document, nodes);
  reparent(document, transaction, nodes, m_group, 0, false);
  remove_emptied(document, transaction, parents, EmptiedParents::GROUPS);
}

void GroupCommand::set_container(const NodeId& container) {
  m_container = container;
}

std::optional<std::vector<NodeId>> GroupCommand::get_selection() const {
  return std::vector{m_group};
}

std::vector<NodeId> GroupCommand::get_unedited_mains() const {
  return m_unedited_mains;
}

MaskCommand::MaskCommand(std::vector<NodeId> nodes, const NodeId& mask,
  TextMeasurer measurer) noexcept
  : m_nodes(std::move(nodes)),
    m_mask(mask),
    m_measurer(std::move(measurer)) {}

const NodeId& MaskCommand::get_group() const {
  return m_group;
}

std::string MaskCommand::get_label() const {
  return "Mask with Shape";
}

void MaskCommand::apply(const Document& document, Transaction& transaction) {
  auto node = find_rendered_node(document, m_mask);
  if(!node || !node->get_shape() ||
      std::find(m_nodes.begin(), m_nodes.end(), m_mask) == m_nodes.end()) {
    throw std::invalid_argument("There is no shape to mask with.");
  }
  auto nodes = get_top_level(document, m_nodes);
  sort_by_z_order(document, nodes);
  if(nodes.back() != m_mask) {
    auto parent = document.get(m_mask).m_parent;
    transaction.move(
      m_mask, parent, document.get_children(parent).size() - 1);
  }
  auto group = GroupCommand(m_nodes, make_node_name(document,
    std::string(localize("name", "Mask Group")) + ' '), m_measurer);
  if(m_container) {
    group.set_container(*m_container);
  }
  group.apply(document, transaction);
  m_group = group.get_group();
  m_unedited_mains = group.get_unedited_mains();
  auto& mask_node = *find_rendered_node(document, m_mask);
  auto& source = *mask_node.get_shape();
  auto shape = MaskShape();
  shape.m_transform = get_transform(document, m_mask);
  shape.m_geometry = source.m_geometry;
  shape.m_id = m_mask;
  shape.m_name = mask_node.m_header.m_name;
  shape.m_has_custom_name = mask_node.m_header.m_has_custom_name;
  shape.m_constraints = mask_node.m_header.m_constraints;
  shape.m_aspect_lock = mask_node.m_header.m_aspect_lock;
  shape.m_style = source.m_style;
  if(std::holds_alternative<CompoundShape>(source.m_geometry)) {
    shape.m_layers = copy_mask_layers(document, m_mask);
  }
  transaction.remove(m_mask);
  auto payload = *document.get(m_group).get_group();
  auto mask = Mask();
  mask.m_shapes.push_back(std::move(shape));
  payload.m_mask = std::move(mask);
  transaction.replace_payload(m_group, std::move(payload));
}

void MaskCommand::set_container(const NodeId& container) {
  m_container = container;
}

std::optional<std::vector<NodeId>> MaskCommand::get_selection() const {
  return std::vector{m_group};
}

std::vector<NodeId> MaskCommand::get_unedited_mains() const {
  return m_unedited_mains;
}

std::unique_ptr<Command> Rellu::make_mask_command(const Document& document,
    const std::vector<NodeId>& nodes, const TextMeasurer& measurer) {
  auto items = get_top_level(document, nodes);
  std::erase_if(items, [&] (const auto& id) {
    return !document.find(id) || is_tree_root(document, id);
  });
  if(items.size() < 2 || std::any_of(items.begin(), items.end(),
      [&] (const auto& id) { return document.get(id).get_artboard(); })) {
    return nullptr;
  }
  sort_by_z_order(document, items);
  auto is_media = [&] (const NodeId& id) {
    auto node = find_rendered_node(document, id);
    auto shape = node ? node->get_shape() : nullptr;
    return shape && (shape->m_video ||
      std::holds_alternative<ImageFill>(shape->m_style.m_fill));
  };
  auto mask = items.back();
  if(items.size() == 2 && !is_media(items.front()) && is_media(items.back())) {
    mask = items.front();
  }
  auto node = find_rendered_node(document, mask);
  auto shape = node ? node->get_shape() : nullptr;
  if(!shape || std::holds_alternative<LineShape>(shape->m_geometry)) {
    return nullptr;
  } else if(std::holds_alternative<CompoundShape>(shape->m_geometry)) {
    if(std::ranges::any_of(copy_mask_layers(document, mask).get_nodes(),
        [] (const auto& layer) {
          return get_instance_role(layer) != nullptr;
        })) {
      return nullptr;
    }
  } else if(is_media(mask)) {
    return nullptr;
  }
  auto bounds = get_world_bounds(
    document, mask, BoundsType::GEOMETRY, measurer);
  if(!bounds) {
    return nullptr;
  }
  auto artboard = find_artboard(document, mask);
  if(std::none_of(items.begin(), items.end(), [&] (const auto& id) {
      if(id == mask || find_artboard(document, id) != artboard) {
        return false;
      }
      auto other =
        get_world_bounds(document, id, BoundsType::GEOMETRY, measurer);
      return other && other->intersects(*bounds);
    })) {
    return nullptr;
  }
  return std::make_unique<MaskCommand>(std::move(items), mask, measurer);
}

void Rellu::remove_layers(const Document& document, Transaction& transaction,
    std::vector<NodeId> nodes) {
  auto components = std::vector<ComponentId>();
  auto states = std::vector<std::pair<ComponentId, StateId>>();
  for(auto i = std::size_t(0); i < nodes.size(); ++i) {
    auto id = nodes[i];
    auto node = document.find(id);
    if(!node || is_tree_root(document, id)) {
      continue;
    }
    if(auto role = get_instance_role(*node);
        role && role->m_is_main && node->m_children.empty()) {
      auto& definitions = document.get_resources().m_components;
      if(auto definition = definitions.find(role->m_component);
          definition != definitions.end()) {
        if(role->m_state.is_nil() ||
            role->m_state == definition->second.m_default_state) {
          for(auto& instance : find_instances(document, role->m_component)) {
            if(instance != id && is_placed(document, instance) &&
                find_mirrored_node(document, instance).is_nil()) {
              nodes.push_back(instance);
            }
          }
          components.push_back(role->m_component);
        } else {
          states.emplace_back(role->m_component, role->m_state);
        }
      }
    }
    auto parent = document.find(node->m_parent);
    auto rendered = parent ? find_rendered_node(document, parent->get_id()) :
      nullptr;
    auto group = rendered ? rendered->get_group() : nullptr;
    if(parent && parent->m_children.size() == 1 && !parent->get_artboard() &&
        !(group && group->m_mask) &&
        (!parent->m_parent.is_nil() || document.is_on_canvas(node->m_parent))) {
      auto container = find_rendered_node(document, parent->m_parent);
      auto container_group = container ? container->get_group() : nullptr;
      if(container_group && container_group->m_repeat_grid) {
        nodes.push_back(parent->m_parent);
      } else {
        nodes.push_back(node->m_parent);
      }
    }
    transaction.remove(id);
  }
  for(auto& component : components) {
    drop_component(document, transaction, component);
  }
  for(auto& state : states) {
    if(document.get_resources().m_components.contains(state.first)) {
      RemoveStateCommand(state.first, state.second).apply(
        document, transaction);
    }
  }
}

bool Rellu::is_ungroupable(const Document& document, const NodeId& id) {
  auto node = find_rendered_node(document, id);
  if(!node) {
    return false;
  }
  if(auto shape = node->get_shape()) {
    return std::holds_alternative<CompoundShape>(shape->m_geometry) &&
      !node->m_children.empty() && !is_tree_root(document, id);
  }
  auto group = node->get_group();
  return group && !group->m_component_instance &&
    !is_tree_root(document, id);
}

namespace {
  std::optional<Stack> find_stack(const Document& document, const NodeId& id) {
    auto node = find_rendered_node(document, id);
    auto group = node ? node->get_group() : nullptr;
    if(!group || !group->m_stack) {
      return std::nullopt;
    }
    return *group->m_stack;
  }

  std::optional<std::pair<double, double>> get_stack_span(
      const Document& document, const Stack& stack, const NodeId& id,
      const Matrix& transform, const TextMeasurer& measurer) {
    auto bounds =
      get_bounds(document, id, transform, BoundsType::GEOMETRY, measurer);
    if(!bounds) {
      return std::nullopt;
    } else if(stack.m_orientation == Orientation::VERTICAL) {
      return std::pair(bounds->get_top(), bounds->get_bottom());
    }
    return std::pair(bounds->get_left(), bounds->get_right());
  }

  void sort_stack_items(const Document& document, const Stack& stack,
      std::vector<NodeId>& items, const TextMeasurer& measurer) {
    auto starts = std::unordered_map<NodeId, double>();
    for(auto& item : items) {
      auto span = get_stack_span(
        document, stack, item, get_transform(document, item), measurer);
      if(!span) {
        return;
      }
      starts.emplace(item, span->first);
    }
    std::stable_sort(items.begin(), items.end(),
      [&] (const auto& left, const auto& right) {
        return starts.at(left) > starts.at(right);
      });
  }

  std::vector<std::optional<double>> make_stack_margins(
      const Document& document, const NodeId& id, const Stack& stack,
      const std::vector<NodeId>& items, const TextMeasurer& measurer) {
    auto& group = document.get(id);
    auto& siblings = document.get(group.m_parent).m_children;
    auto index = get_index(document, id);
    auto is_last = index == (stack.m_has_background ? 1 : 0);
    auto margin = get_item_margin(document, id);
    if(is_last) {
      margin = DEFAULT_STACK_MARGIN;
      if(index + 1 != siblings.size()) {
        margin = get_item_margin(document, siblings[index + 1]);
      }
    }
    auto margins = std::vector(items.size(), margin);
    if(is_last && !margins.empty()) {
      margins.front() = std::nullopt;
    }
    auto spans = std::vector<std::pair<double, double>>();
    for(auto& item : items) {
      auto span = get_stack_span(document, stack, item,
        group.m_header.m_transform * get_transform(document, item), measurer);
      if(!span || !spans.empty() && spans.back().first != 0 &&
          span->second > spans.back().first) {
        return margins;
      }
      spans.push_back(*span);
    }
    for(auto i = std::size_t(1); i < spans.size(); ++i) {
      margins[i] = spans[i - 1].first - spans[i].second;
    }
    return margins;
  }
}

UngroupCommand::UngroupCommand(std::vector<NodeId> nodes) noexcept
  : UngroupCommand(std::move(nodes), "Ungroup") {}

UngroupCommand::UngroupCommand(std::vector<NodeId> nodes, std::string label,
  TextMeasurer measurer) noexcept
  : m_nodes(std::move(nodes)),
    m_label(std::move(label)),
    m_measurer(std::move(measurer)) {}

std::string UngroupCommand::get_label() const {
  return m_label;
}

void UngroupCommand::apply(const Document& document, Transaction& transaction) {
  m_selection.clear();
  auto unchanged = std::vector<NodeId>();
  for(auto& id : get_top_level(document, m_nodes)) {
    if(!is_ungroupable(document, id)) {
      unchanged.push_back(id);
      continue;
    }
    auto is_reference = static_cast<bool>(document.get(id).get_reference());
    materialize_reference(document, transaction, id);
    auto& group = document.get(id);
    auto header = group.m_header;
    auto children = group.m_children;
    auto parent = group.m_parent;
    auto is_compound = static_cast<bool>(group.get_shape());
    auto masks = std::vector<MaskShape>();
    if(auto payload = group.get_group(); payload && payload->m_mask) {
      masks = payload->m_mask->m_shapes;
    }
    auto index = get_index(document, id);
    auto stack = find_stack(document, parent);
    if(stack && stack->m_has_background && index == 0) {
      stack = std::nullopt;
    }
    auto margins = std::vector<std::optional<double>>();
    if(stack) {
      sort_stack_items(document, *stack, children, m_measurer);
      margins = make_stack_margins(document, id, *stack, children, m_measurer);
    }
    if(auto container = document.find(parent); container && index == 0) {
      if(auto layout = container->get_group(); layout && !layout->m_stack &&
          layout->m_padding && layout->m_padding->m_has_background) {
        auto payload = *layout;
        payload.m_padding->m_has_background = false;
        transaction.replace_payload(parent, std::move(payload));
      }
    }
    for(auto i = std::size_t(0); i != children.size(); ++i) {
      auto& child = children[i];
      auto transform = get_transform(document, child);
      auto rotation = get_reparented_rotation(document, child);
      transaction.move(child, parent, index + i);
      set_transform(
        document, transaction, child, header.m_transform * transform);
      set_rotation(document, transaction, child, rotation);
      if(stack && document.get(child).m_header.m_stack_margin != margins[i]) {
        auto child_header = document.get(child).m_header;
        child_header.m_stack_margin = margins[i];
        transaction.replace_header(std::move(child_header));
      }
      if(is_compound && !document.get(child).m_header.m_is_visible) {
        auto child_header = document.get(child).m_header;
        child_header.m_is_visible = true;
        transaction.replace_header(std::move(child_header));
      }
      m_selection.push_back(child);
    }
    for(auto i = std::size_t(0); i != masks.size(); ++i) {
      auto& mask = masks[i];
      auto mask_header = NodeHeader();
      if(!is_reference && !document.find(mask.m_id)) {
        mask_header.m_id = mask.m_id;
      }
      mask_header.m_name = mask.m_name;
      mask_header.m_has_custom_name = mask.m_has_custom_name;
      mask_header.m_constraints = mask.m_constraints;
      mask_header.m_aspect_lock = mask.m_aspect_lock;
      mask_header.m_transform = header.m_transform * mask.m_transform;
      auto shape = Shape();
      shape.m_geometry = mask.m_geometry;
      if(mask.m_style) {
        shape.m_style = *mask.m_style;
      }
      auto mask_id = transaction.insert(
        parent, index + children.size() + i, std::move(mask_header), shape);
      m_selection.push_back(mask_id);
      auto mapping = Mapping();
      for(auto& layer : get_ids(mask.m_layers)) {
        if(!is_reference && !document.find(layer)) {
          mapping.emplace(layer, layer);
        }
      }
      auto layers = renew_ids(mask.m_layers, mapping);
      for(auto& layer : layers.get_nodes()) {
        transaction.append(layer.m_parent.is_nil() ? mask_id : layer.m_parent,
          layer.m_header, layer.m_payload);
      }
    }
    transaction.remove(id);
  }
  m_selection.insert(m_selection.end(), unchanged.begin(), unchanged.end());
}

std::optional<std::vector<NodeId>> UngroupCommand::get_selection() const {
  return m_selection;
}

DeleteCommand::DeleteCommand(
  std::vector<NodeId> nodes, bool is_emptying) noexcept
  : m_nodes(std::move(nodes)),
    m_is_emptying(is_emptying) {}

std::string DeleteCommand::get_label() const {
  return "Delete";
}

void DeleteCommand::apply(const Document& document, Transaction& transaction) {
  auto nodes = get_top_level(document, m_nodes);
  if(m_is_emptying) {
    remove_layers(document, transaction, std::move(nodes));
    return;
  }
  for(auto& id : nodes) {
    transaction.remove(id);
  }
}

std::optional<std::vector<NodeId>> DeleteCommand::get_selection() const {
  return std::vector<NodeId>();
}

std::vector<NodeId> DeleteCommand::get_edited() const {
  return m_nodes;
}

DuplicateCommand::DuplicateCommand(std::vector<NodeId> nodes)
  : DuplicateCommand(std::move(nodes), Point(0, 0)) {}

DuplicateCommand::DuplicateCommand(std::vector<NodeId> nodes, Point offset)
  : DuplicateCommand(std::move(nodes), offset, DuplicateMode::DESIGN) {}

DuplicateCommand::DuplicateCommand(
  std::vector<NodeId> nodes, Point offset, DuplicateMode mode)
  : m_nodes(std::move(nodes)),
    m_offset(offset),
    m_mode(mode) {}

DuplicateCommand::DuplicateCommand(
  std::vector<NodeId> nodes, const Rect& view, DuplicateMode mode)
  : m_nodes(std::move(nodes)),
    m_offset(0, 0),
    m_mode(mode),
    m_view(view) {}

const std::vector<NodeId>& DuplicateCommand::get_copies() const {
  return m_copies;
}

const std::unordered_map<NodeId, NodeId>&
    DuplicateCommand::get_mapping() const {
  return m_mapping;
}

std::string DuplicateCommand::get_label() const {
  return "Duplicate";
}

void DuplicateCommand::apply(
    const Document& document, Transaction& transaction) {
  m_copies.clear();
  m_mapping.clear();
  m_kept.clear();
  auto roots = get_top_level(document, m_nodes);
  std::erase_if(roots, [&] (const auto& id) {
    return is_tree_root(document, id);
  });
  sort_by_z_order(document, roots);
  auto detached = m_mode == DuplicateMode::CLONE ?
    std::unique_ptr<Document>() : detach(document, roots);
  auto& source = detached ? *detached : document;
  auto subtrees = std::vector<std::vector<NodeId>>();
  auto trees = std::vector<NodeId>();
  for(auto& root : roots) {
    subtrees.push_back(collect_subtree(source, root, m_mapping, trees));
  }
  auto tree_subtrees = std::vector<std::vector<NodeId>>();
  for(auto i = std::size_t(0); i != trees.size(); ++i) {
    auto tree = trees[i];
    if(!m_mapping.contains(tree)) {
      tree_subtrees.push_back(
        collect_subtree(source, tree, m_mapping, trees));
    }
  }
  auto is_placed = m_view && !roots.empty() &&
    std::all_of(roots.begin(), roots.end(), [&] (const auto& id) {
      return document.get(id).get_artboard();
    });
  auto offset = m_offset;
  if(is_placed) {
    auto bounds = Rect();
    for(auto& root : roots) {
      bounds = unite(bounds, document.get(root).get_artboard()->m_frame);
    }
    auto placed = place_artboards(document, m_nodes, *m_view, bounds);
    offset = Point(placed.m_x - bounds.m_x, placed.m_y - bounds.m_y);
  }
  for(auto& subtree : subtrees) {
    auto& root = subtree.front();
    auto parent = document.get(root).m_parent;
    auto index = get_index(document, root) + 1;
    if(is_placed) {
      index = get_artboard_index(document);
    }
    auto copy = make_copy(source, root, m_mapping);
    if(auto container = document.find(parent)) {
      if(auto group = container->get_group(); group && group->m_stack) {
        if(auto margin = group->m_stack->m_spacing.find(root);
            margin != group->m_stack->m_spacing.end()) {
          copy.first.m_stack_margin = margin->second;
        }
      }
    }
    m_copies.push_back(transaction.insert(
      parent, index, std::move(copy.first), std::move(copy.second)));
    insert_descendants(source, transaction, subtree, m_mapping);
    copy_overrides(document, source, transaction, subtree, m_mapping);
  }
  for(auto& subtree : tree_subtrees) {
    auto copy = make_copy(source, subtree.front(), m_mapping);
    transaction.insert_root(std::move(copy.first), std::move(copy.second));
    insert_descendants(source, transaction, subtree, m_mapping);
  }
  auto owners = std::unordered_set<NodeId>();
  for(auto& entry : m_mapping) {
    owners.insert(entry.first);
  }
  for(auto& interaction : transaction.find_interactions(owners)) {
    if(m_mode != DuplicateMode::DESIGN ||
        is_in_instance(document, interaction.m_owner)) {
      interaction.m_id = NodeId();
      remap(interaction.m_owner, m_mapping);
      remap(interaction.m_action, m_mapping);
      transaction.add_interaction(std::move(interaction));
    }
  }
  for(auto& copy : m_copies) {
    translate_node(document, transaction, copy, offset);
  }
  if(offset == Point()) {
    for(auto& root : roots) {
      cover_background(document, transaction, root);
    }
  }
  if(m_mode == DuplicateMode::CLONE) {
    return;
  }
  m_kept = find_kept_interiors(document, m_copies);
  auto namer = CopyNamer();
  for(auto& copy : m_copies) {
    if(!is_placed) {
      namer.name(document, transaction, copy, false);
    }
    auto& node = document.get(copy);
    if(auto artboard = node.get_artboard()) {
      if(!artboard->m_layout_grid && m_mode == DuplicateMode::DESIGN) {
        auto payload = *artboard;
        payload.m_layout_grid = make_initial_grid(
          payload, document.get_resources().m_grid_defaults);
        transaction.replace_payload(copy, std::move(payload));
      }
      auto header = document.get(copy).m_header;
      header.m_name = make_artboard_name(document, header.m_name, false);
      transaction.replace_header(std::move(header));
    }
  }
}

std::optional<std::vector<NodeId>> DuplicateCommand::get_selection() const {
  return m_copies;
}

std::vector<NodeId> DuplicateCommand::get_kept_interiors() const {
  return m_kept;
}

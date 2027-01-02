#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include "Rellu/Commands/AssetCommands.hpp"
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/Layouts.hpp"
#include "Rellu/Commands/ResponsiveResize.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Localization/Localization.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"

using namespace Rellu;

namespace {
  constexpr auto MARGIN_PROPERTY = std::string_view("contentStackMarginAfter");
  constexpr auto STATE_DURATION = static_cast<double>(0.3f);
  constexpr auto NUMBER_SEPARATOR = std::string_view(" \xE2\x80\x93 ");

  std::string get_prefix(std::string_view kind) {
    return std::string(localize("name", kind)) + ' ';
  }

  bool is_name_property(std::string_view name) {
    return name == "name" || name == "hasCustomName" ||
      name == "isCustomNameInherited";
  }

  bool is_renamed(const Node& node) {
    auto role = get_instance_role(node);
    return node.m_header.m_has_custom_name &&
      !(role && role->m_is_name_inherited);
  }

  std::size_t get_space_size(std::string_view text) {
    static constexpr auto SPACES = std::to_array<std::string_view>({" ", "\t",
      "\n", "\v", "\f", "\r", "\xC2\xA0", "\xE1\x9A\x80", "\xE2\x80\x80",
      "\xE2\x80\x81", "\xE2\x80\x82", "\xE2\x80\x83", "\xE2\x80\x84",
      "\xE2\x80\x85", "\xE2\x80\x86", "\xE2\x80\x87", "\xE2\x80\x88",
      "\xE2\x80\x89", "\xE2\x80\x8A", "\xE2\x80\xA8", "\xE2\x80\xA9",
      "\xE2\x80\xAF", "\xE2\x81\x9F", "\xE3\x80\x80", "\xEF\xBB\xBF"});
    for(auto& space : SPACES) {
      if(text.starts_with(space)) {
        return space.size();
      }
    }
    return 0;
  }

  std::string_view trim(std::string_view text) {
    while(auto size = get_space_size(text)) {
      text.remove_prefix(size);
    }
    auto end = text.size();
    for(auto i = std::size_t(0); i != text.size();) {
      if(auto size = get_space_size(text.substr(i))) {
        i += size;
      } else {
        ++i;
        end = i;
      }
    }
    return text.substr(0, end);
  }

  std::vector<std::string> split_path(std::string_view name) {
    auto parts = std::vector<std::string>();
    while(true) {
      auto separator = name.find('/');
      if(auto part = trim(name.substr(0, separator)); !part.empty()) {
        parts.emplace_back(part);
      }
      if(separator == std::string_view::npos) {
        return parts;
      }
      name.remove_prefix(separator + 1);
    }
  }

  std::string get_entered_name(std::string_view name) {
    auto parts = split_path(name);
    if(parts.empty()) {
      return std::string();
    }
    return parts.back();
  }

  std::vector<std::string> get_group_names(std::string_view name) {
    auto parts = split_path(name);
    if(!parts.empty()) {
      parts.pop_back();
    }
    return parts;
  }

  const ComponentInstance* find_rendered_role(
      const Document& document, const NodeId& id) {
    auto node = document.find(id);
    if(!node) {
      return nullptr;
    }
    if(auto role = get_instance_role(*node)) {
      return role;
    }
    if(!node->get_reference()) {
      return nullptr;
    }
    auto resolution = resolve_reference(document.get_nodes(), id);
    if(!resolution) {
      return nullptr;
    }
    if(auto source = document.find(resolution->m_source)) {
      return get_instance_role(*source);
    }
    return nullptr;
  }

  void take_name(const Document& document, Transaction& transaction,
      const NodeId& id, const std::string& name) {
    auto node = document.find(id);
    if(!node || !get_instance_role(*node)) {
      return;
    }
    auto group = *node->get_group();
    auto header = node->m_header;
    header.m_name = name;
    header.m_has_custom_name = true;
    if(header != node->m_header) {
      transaction.replace_header(std::move(header));
    }
    if(!group.m_component_instance->m_is_name_inherited) {
      group.m_component_instance->m_is_name_inherited = true;
      transaction.replace_payload(id, std::move(group));
    }
  }

  void inherit_name(const Document& document, Transaction& transaction,
      const NodeId& id, const std::string& name) {
    if(auto node = document.find(id); node && !is_renamed(*node)) {
      take_name(document, transaction, id, name);
    }
  }

  bool has_structure_overrides(const Overrides& overrides) {
    return !overrides.m_added.empty() || !overrides.m_removed.empty() ||
      !overrides.m_reordered.empty();
  }

  bool has_state_overrides(const Document& document,
      const ComponentId& component_id, const StateId& id, const NodeId& root,
      const Overrides& overrides, const Size& size) {
    constexpr auto TOLERANCE = 1e-4;
    if(has_structure_overrides(overrides)) {
      return true;
    }
    for(auto& entry : overrides.m_properties) {
      if(entry.first != root && !entry.second.empty()) {
        return true;
      }
    }
    auto& components = document.get_resources().m_components;
    if(auto component = components.find(component_id);
        component != components.end()) {
      auto expected = component->second.m_size;
      for(auto& state : component->second.m_states) {
        if(state.m_id == id) {
          expected = state.m_size;
        }
      }
      if(std::abs(expected.m_width - size.m_width) > TOLERANCE ||
          std::abs(expected.m_height - size.m_height) > TOLERANCE) {
        return true;
      }
    }
    auto pending = std::deque<NodeId>(document.get(root).m_children.begin(),
      document.get(root).m_children.end());
    while(!pending.empty()) {
      auto child = pending.front();
      pending.pop_front();
      auto node = document.find(child);
      if(!node) {
        continue;
      }
      if(auto nested = get_instance_role(*node)) {
        if(nested->m_overrides != Overrides()) {
          return true;
        }
      }
      pending.insert(
        pending.end(), node->m_children.begin(), node->m_children.end());
    }
    return false;
  }

  bool has_overrides(const Document& document, const NodeId& id) {
    auto& role = *get_instance_role(document.get(id));
    return std::ranges::any_of(role.m_states, [] (const auto& state) {
      return state.m_overrides != Overrides();
    }) || has_state_overrides(document, role.m_component, role.m_state, id,
      role.m_overrides, role.m_size);
  }

  NodeId find_sync_owner(const Document& document, const NodeId& id) {
    auto outermost = NodeId();
    for(auto ancestor = find_instance(document, document.get(id).m_parent);
        !ancestor.is_nil();
        ancestor = find_instance(document, document.get(ancestor).m_parent)) {
      outermost = ancestor;
    }
    if(outermost.is_nil()) {
      return id;
    }
    if(!get_instance_role(document.get(outermost))->m_is_main) {
      return id;
    }
    auto sources = find_sources(document, outermost, std::vector{id});
    auto entry = sources.find(id);
    if(entry == sources.end()) {
      return NodeId();
    }
    auto owner = document.find(entry->second);
    if(!owner) {
      return NodeId();
    }
    auto role = get_instance_role(*owner);
    if(!role || role->m_component !=
        get_instance_role(document.get(id))->m_component) {
      return NodeId();
    }
    return entry->second;
  }

  bool is_tree_root(const Document& document, const NodeId& id) {
    return document.get(id).m_parent.is_nil() && !document.is_on_canvas(id);
  }

  bool is_plain_group(const Node& node) {
    auto group = node.get_group();
    return group && !group->m_mask && !group->m_repeat_grid &&
      !group->m_scroll_group && !group->m_component_instance;
  }

  bool has_visual_styles(const Node& node) {
    auto& header = node.m_header;
    auto& transform = header.m_transform;
    return header.m_opacity != 1 || header.m_blend_mode != BlendMode::NORMAL ||
      header.m_is_isolated || header.m_transform_3d || transform.m_a != 1 ||
      transform.m_b != 0 || transform.m_c != 0 || transform.m_d != 1;
  }

  bool is_inside_instance(const Document& document, const NodeId& id) {
    return !find_instance(document, document.get(id).m_parent).is_nil();
  }

  std::vector<NodeId> get_instances(
      const Document& document, const std::vector<NodeId>& targets) {
    auto instances = std::vector<NodeId>();
    for(auto& id : get_top_level(document, targets)) {
      if(auto node = document.find(id); node && get_instance_role(*node)) {
        instances.push_back(id);
      }
    }
    return instances;
  }

  std::vector<NodeId> get_ungroupable_instances(
      const Document& document, const std::vector<NodeId>& targets) {
    auto instances = std::vector<NodeId>();
    for(auto& id : get_top_level(document, targets)) {
      auto node = find_rendered_node(document, id);
      auto role = node ? get_instance_role(*node) : nullptr;
      if(role && (!document.get(id).get_reference() ||
          !is_linked(document, role->m_component))) {
        instances.push_back(id);
      }
    }
    return instances;
  }

  const Component& get_component(
      const Document& document, const ComponentId& id) {
    auto& components = document.get_resources().m_components;
    auto entry = components.find(id);
    if(entry == components.end()) {
      throw std::invalid_argument("Unknown component.");
    }
    return entry->second;
  }

  const ComponentState* find_state(
      const Component& component, const StateId& id) {
    for(auto& state : component.m_states) {
      if(state.m_id == id) {
        return &state;
      }
    }
    return nullptr;
  }

  void collect(const Document& document, const NodeId& id,
      std::vector<NodeId>& nodes) {
    nodes.push_back(id);
    for(auto& child : document.get(id).m_children) {
      collect(document, child, nodes);
    }
  }

  std::optional<Node> resolve_node(const Document& document,
      const NodeId& id) {
    auto node = document.find(id);
    if(!node) {
      return std::nullopt;
    }
    if(!node->get_reference()) {
      return *node;
    }
    auto resolution = resolve_reference(document.get_nodes(), id);
    if(!resolution) {
      return std::nullopt;
    }
    auto source = *document.find(resolution->m_source);
    source.m_header.m_transform = resolution->m_transform;
    return source;
  }

  std::vector<NodeId> get_rendered_children(
      const Document& document, const NodeId& id) {
    auto node = document.find(id);
    if(!node) {
      return {};
    }
    if(auto reference = node->get_reference();
        reference && !reference->m_has_children) {
      if(auto resolution = resolve_reference(document.get_nodes(), id)) {
        if(auto source = document.find(resolution->m_child_source)) {
          return source->m_children;
        }
      }
      return {};
    }
    return node->m_children;
  }

  NodeId find_root(const Document& document, const NodeId& id) {
    auto root = id;
    while(!document.get(root).m_parent.is_nil()) {
      root = document.get(root).m_parent;
    }
    return root;
  }

  bool is_on_canvas_tree(const Document& document, const NodeId& id) {
    return document.is_on_canvas(find_root(document, id));
  }

  StateId get_shown_state(
      const Component& component, const ComponentInstance& role) {
    if(role.m_state.is_nil()) {
      return component.m_default_state;
    }
    return role.m_state;
  }

  std::vector<InteractionId> find_component_interactions(
      const Document& document, const Component& component) {
    auto trees = std::unordered_set<NodeId>({component.m_master});
    for(auto& state : component.m_states) {
      trees.insert(state.m_tree);
    }
    auto interactions = std::vector<InteractionId>();
    for(auto& interaction : document.get_prototype().m_interactions) {
      if(trees.contains(interaction.m_owner)) {
        interactions.push_back(interaction.m_id);
      }
    }
    return interactions;
  }

  std::unordered_set<InteractionId> derive_inherited(
      const std::vector<InteractionId>& interactions, const NodeId& id) {
    auto inherited = std::unordered_set<InteractionId>();
    for(auto& interaction : interactions) {
      inherited.insert(derive_inherited_id(interaction, id));
    }
    return inherited;
  }

  class StateSources {
    public:
      explicit StateSources(const Document& document)
        : m_document(&document),
          m_finder(document) {}

      const SourceFinder& get_finder() const {
        return m_finder;
      }

      const std::unordered_map<NodeId, NodeId>& load_masters(
          const ComponentId& id, const Component& component) {
        auto entry = m_masters.find(id);
        if(entry == m_masters.end()) {
          entry = m_masters.emplace(
            id, std::unordered_map<NodeId, NodeId>()).first;
          for(auto& state : component.m_states) {
            if(m_document->find(state.m_tree)) {
              auto nodes = std::vector<NodeId>();
              collect(*m_document, state.m_tree, nodes);
              nodes.erase(nodes.begin());
              entry->second.merge(m_finder.find(state.m_tree, nodes));
            }
          }
        }
        return entry->second;
      }

      const std::vector<InteractionId>& load_interactions(
          const ComponentId& id, const Component& component) {
        auto entry = m_interactions.find(id);
        if(entry == m_interactions.end()) {
          entry = m_interactions.emplace(
            id, find_component_interactions(*m_document, component)).first;
        }
        return entry->second;
      }

      void hold(const NodeId& instance, Interaction interaction) {
        m_held[instance].push_back(std::move(interaction));
      }

      void hold(const std::vector<NodeId>& instances) {
        for(auto& instance : instances) {
          m_held.try_emplace(instance);
        }
      }

      const std::vector<Interaction>* find_held(const NodeId& instance) const {
        auto entry = m_held.find(instance);
        return entry == m_held.end() ? nullptr : &entry->second;
      }

      void clear() {
        m_masters.clear();
        m_interactions.clear();
      }

    private:
      const Document* m_document;
      SourceFinder m_finder;
      std::unordered_map<ComponentId, std::unordered_map<NodeId, NodeId>>
        m_masters;
      std::unordered_map<ComponentId, std::vector<InteractionId>>
        m_interactions;
      std::unordered_map<NodeId, std::vector<Interaction>> m_held;
  };

  bool differs_from_sources(const Document& document, const NodeId& id,
      const std::vector<NodeId>& nodes, bool is_following,
      const SourceFinder& finder) {
    auto tree = get_source_tree(document, *get_instance_role(document.get(id)));
    auto is_nested = !is_following && is_inside_instance(document, id);
    auto pending = std::unordered_map<NodeId, std::vector<NodeId>>();
    for(auto& node : nodes) {
      auto reference = document.get(node).get_reference();
      if(is_nested || !reference || reference->m_transform) {
        pending[id].push_back(node);
      }
    }
    for(auto depth = 0; depth != 256 && !pending.empty(); ++depth) {
      auto next = std::unordered_map<NodeId, std::vector<NodeId>>();
      for(auto& [instance, layers] : pending) {
        auto sources = finder.find(instance, layers);
        if(sources.size() != layers.size()) {
          return true;
        }
        for(auto& [layer, source] : sources) {
          if(!find_differences(document, layer, source).empty()) {
            return true;
          }
          if(is_nested && find_root(document, source) != tree) {
            auto host = find_instance(document, document.get(source).m_parent);
            if(!host.is_nil()) {
              next[host].push_back(source);
            }
          }
        }
      }
      pending = std::move(next);
    }
    return false;
  }

  bool has_unrecorded_changes(const Document& document, const NodeId& id,
      bool is_following, StateSources& sources) {
    if(get_instance_role(document.get(id))->m_is_main) {
      return false;
    }
    auto is_in_main = false;
    for(auto ancestor = id; !ancestor.is_nil();
        ancestor = find_instance(document, document.get(ancestor).m_parent)) {
      is_in_main |= get_instance_role(document.get(ancestor))->m_is_main;
    }
    auto nodes = std::vector<NodeId>();
    collect(document, id, nodes);
    nodes.erase(nodes.begin());
    if(!is_in_main && differs_from_sources(
        document, id, nodes, is_following, sources.get_finder())) {
      return true;
    }
    auto layers = std::unordered_set<NodeId>(nodes.begin(), nodes.end());
    for(auto ancestor = find_instance(document, document.get(id).m_parent);
        !is_in_main && !ancestor.is_nil();
        ancestor = find_instance(document, document.get(ancestor).m_parent)) {
      auto& overrides = get_instance_role(document.get(ancestor))->m_overrides;
      if(std::ranges::any_of(overrides.m_properties, [&] (const auto& entry) {
            return !entry.second.empty() && layers.contains(entry.first);
          }) || std::ranges::any_of(overrides.m_added,
            [&] (const auto& layer) { return layers.contains(layer); })) {
        return true;
      }
    }
    auto inherited =
      std::unordered_map<NodeId, std::unordered_set<InteractionId>>();
    auto held = sources.find_held(id);
    for(auto& interaction :
        held ? *held : document.get_prototype().m_interactions) {
      auto& owner = interaction.m_owner;
      if(!layers.contains(owner)) {
        continue;
      }
      auto role = get_instance_role(document.get(owner));
      if(!role) {
        return true;
      }
      auto entry = inherited.find(owner);
      if(entry == inherited.end()) {
        entry = inherited.emplace(owner, derive_inherited(
          sources.load_interactions(role->m_component,
            get_component(document, role->m_component)), owner)).first;
      }
      if(!entry->second.contains(interaction.m_id)) {
        return true;
      }
    }
    return false;
  }

  bool has_own_changes(const Document& document, const NodeId& id,
      bool is_following, StateSources& sources) {
    return has_overrides(document, id) ||
      has_unrecorded_changes(document, id, is_following, sources);
  }

  bool is_state_kept(
      const Document& document, StateSources& sources, const NodeId& id) {
    return !is_on_canvas_tree(document, id) ||
      has_own_changes(document, id, false, sources);
  }

  void rekey_root(Overrides& overrides, const NodeId& from, const NodeId& to) {
    auto names = overrides.m_properties.extract(from);
    if(!names.empty()) {
      names.key() = to;
      overrides.m_properties.insert(std::move(names));
    }
  }

  struct Layer {
    NodeHeader m_header;
    Payload m_payload;
    std::vector<Layer> m_children;
  };

  std::vector<Layer> take_children(
      const Document& document, const NodeId& id) {
    auto layers = std::vector<Layer>();
    for(auto& child : document.get(id).m_children) {
      auto& node = document.get(child);
      layers.push_back(Layer(node.m_header, node.m_payload,
        take_children(document, child)));
    }
    return layers;
  }

  void put_layer(Transaction& transaction, const NodeId& parent,
      std::size_t index, Layer layer) {
    auto id = transaction.insert(parent, index, std::move(layer.m_header),
      std::move(layer.m_payload));
    for(auto i = std::size_t(0); i != layer.m_children.size(); ++i) {
      put_layer(transaction, id, i, std::move(layer.m_children[i]));
    }
  }

  void drop_kept(
      const Document& document, std::vector<Interaction>& interactions) {
    std::erase_if(interactions, [&] (const auto& interaction) {
      return document.find(interaction.m_owner);
    });
  }

  void edit_outer_overrides(const Document& document,
      Transaction& transaction, const NodeId& instance, auto edit) {
    auto is_shown = true;
    auto id = instance;
    for(auto depth = 0; depth != 256; ++depth) {
      auto parent = document.get(id).m_parent;
      if(!parent.is_nil()) {
        id = parent;
        if(get_instance_role(document.get(id))) {
          auto group = *document.get(id).get_group();
          auto& role = *group.m_component_instance;
          if(edit(role.m_overrides, is_shown && !role.m_is_main)) {
            transaction.replace_payload(id, std::move(group));
          }
        }
        continue;
      }
      if(document.is_on_canvas(id)) {
        return;
      }
      for(auto& entry : document.get_resources().m_components) {
        if(entry.second.m_master == id) {
          return;
        }
        for(auto i = std::size_t(0); i != entry.second.m_states.size(); ++i) {
          if(entry.second.m_states[i].m_tree == id) {
            auto component = entry.second;
            if(edit(component.m_states[i].m_overrides, is_shown)) {
              transaction.replace_component(std::move(component));
            }
            return;
          }
        }
      }
      auto owner = NodeId();
      document.get_nodes().for_each([&] (const Node& node) {
        auto role = get_instance_role(node);
        if(role && std::ranges::contains(
            role->m_states, id, &ComponentState::m_tree)) {
          owner = node.get_id();
        }
      });
      if(owner.is_nil()) {
        return;
      }
      auto group = *document.get(owner).get_group();
      for(auto& state : group.m_component_instance->m_states) {
        if(state.m_tree == id && edit(state.m_overrides, is_shown)) {
          transaction.replace_payload(owner, group);
          break;
        }
      }
      is_shown = false;
      id = owner;
    }
  }

  bool drop_names(const Overrides& source, Overrides& overrides) {
    return std::erase_if(overrides.m_properties, [&] (const auto& entry) {
      return source.m_properties.contains(entry.first);
    }) != 0;
  }

  class Rebuild {
    public:
      Rebuild(const Document& document, Transaction& transaction,
          StateSources& sources, const NodeId& instance)
          : m_document(&document),
            m_transaction(&transaction),
            m_sources(&sources),
            m_instance(instance),
            m_role(*get_instance_role(document.get(instance))),
            m_component(&get_component(document, m_role.m_component)) {}

      void run(const StateId& state, bool keeps_overrides,
          const NodeId& canonical, bool is_switched) {
        keeps_overrides = keeps_overrides && !m_role.m_is_main;
        is_switched = is_switched && !m_role.m_is_main;
        auto is_carried = keeps_overrides && !is_switched;
        auto is_kept = is_switched &&
          has_own_changes(
            *m_document, m_instance, !canonical.is_nil(), *m_sources);
        auto new_state = state;
        if(new_state == m_component->m_default_state) {
          new_state = StateId();
        }
        auto role = m_role;
        role.m_state = new_state;
        auto tree = canonical.is_nil() ?
          get_source_tree(*m_document, role) : canonical;
        if(tree.is_nil()) {
          throw std::invalid_argument("The component has no master.");
        }
        auto new_component_state = new_state.is_nil() ? nullptr :
          find_state(*m_component, new_state);
        if(new_component_state && new_component_state->m_tree != tree) {
          new_component_state = nullptr;
        }
        m_state_masters =
          &m_sources->load_masters(m_role.m_component, *m_component);
        if(!canonical.is_nil()) {
          auto nodes = std::vector<NodeId>();
          collect(*m_document, canonical, nodes);
          nodes.erase(nodes.begin());
          for(auto& [node, source] :
              m_sources->get_finder().find(canonical, nodes)) {
            m_masters.try_emplace(node, to_master(source));
          }
          for(auto& stored : get_instance_role(
              m_document->get(canonical))->m_states) {
            for(auto& [node, source] : stored.m_sync_map) {
              m_masters.try_emplace(node, to_master(source));
            }
          }
        }
        auto nodes = std::vector<NodeId>();
        collect(*m_document, m_instance, nodes);
        nodes.erase(nodes.begin());
        auto added = std::unordered_set<NodeId>();
        if(is_carried) {
          added.insert(m_role.m_overrides.m_added.begin(),
            m_role.m_overrides.m_added.end());
        }
        auto sources = is_kept ? std::unordered_map<NodeId, NodeId>() :
          m_sources->get_finder().find(m_instance, nodes);
        for(auto& id : nodes) {
          auto mirrored = sources.find(id);
          if(mirrored == sources.end()) {
            continue;
          }
          auto master = to_master(mirrored->second);
          m_old.try_emplace(master, id);
          if(is_carried) {
            if(auto names = find_names(id); !names.empty()) {
              if(std::ranges::contains(names, MARGIN_PROPERTY)) {
                m_margins.emplace(id, get_item_margin(*m_document, id));
              }
              if(auto resolved = resolve_node(*m_document, id)) {
                m_values.emplace(id, std::pair(*resolved, std::move(names)));
              }
              mark_overridden(id);
            }
          }
        }
        for(auto& removed : m_role.m_overrides.m_removed) {
          if(is_carried) {
            auto owner = m_role.m_overrides.m_owners.find(removed);
            m_removed.emplace(to_master(removed),
              owner == m_role.m_overrides.m_owners.end() ?
                NodeId() : owner->second);
          }
        }
        auto root_names = std::vector<std::string>();
        if(keeps_overrides) {
          if(auto names = m_role.m_overrides.m_properties.find(m_instance);
              names != m_role.m_overrides.m_properties.end()) {
            root_names = names->second;
          }
        }
        auto subtree = std::unordered_set<NodeId>(nodes.begin(), nodes.end());
        if(auto held = m_sources->find_held(m_instance)) {
          m_interactions = *held;
        } else {
          m_interactions = m_transaction->find_interactions(subtree);
        }
        auto active = is_kept ?
          take_children(*m_document, m_instance) : std::vector<Layer>();
        auto children =
          std::vector<NodeId>(m_document->get(m_instance).m_children);
        for(auto& child : children) {
          if(!added.contains(child)) {
            m_transaction->remove(child);
          }
        }
        drop_kept(*m_document, m_interactions);
        auto overflow = m_role.m_overflow;
        if(is_kept) {
          role.m_states.push_back(store(std::move(active)));
        }
        m_role = role;
        m_role.m_sync_map.clear();
        m_role.m_overrides.m_properties.clear();
        m_role.m_overrides.m_removed.clear();
        m_role.m_overrides.m_reordered.clear();
        m_role.m_overrides.m_owners.clear();
        if(!is_carried) {
          m_role.m_overrides = Overrides();
        } else {
          std::erase_if(m_role.m_overrides.m_added, [&] (const auto& id) {
            return !m_document->find(id);
          });
        }
        m_state = new_component_state;
        m_role.m_size =
          m_state ? m_state->m_size : m_component->m_size;
        m_role.m_overflow =
          m_state ? m_state->m_overflow : Margins();
        if(auto source = canonical.is_nil() ? nullptr :
            get_instance_role(m_document->get(canonical))) {
          m_role.m_size = source->m_size;
          m_role.m_overflow = source->m_overflow;
        }
        if(!m_removed.empty()) {
          find_opened(tree);
        }
        auto index = std::size_t(0);
        for(auto& child : m_document->get(tree).m_children) {
          if(build(child, m_instance, index)) {
            ++index;
          }
        }
        if(keeps_overrides) {
          for(auto& [master, owner] : m_removed) {
            auto source = to_source(master);
            m_role.m_overrides.m_removed.push_back(source);
            keep_owner(source, owner);
          }
          for(auto& [layer, owner] : role.m_overrides.m_owners) {
            if(std::ranges::contains(m_role.m_overrides.m_added, layer)) {
              keep_owner(layer, owner);
            }
          }
          if(!root_names.empty()) {
            m_role.m_overrides.m_properties.emplace(m_instance, root_names);
          }
        }
        auto group = *m_document->get(m_instance).get_group();
        if(auto values = resolve_node(*m_document, tree)) {
          auto root = m_document->get(m_instance);
          if(is_switched) {
            root.m_header.m_transform = root.m_header.m_transform *
              make_translation(overflow.m_left - m_role.m_overflow.m_left,
                overflow.m_top - m_role.m_overflow.m_top);
          }
          if(update_properties(root, *values, true, root_names) ||
              root.m_header != m_document->get(m_instance).m_header) {
            m_transaction->replace_header(root.m_header);
          }
          take_layout(group, *root.get_group(), *values);
        }
        group.m_component_instance = m_role;
        keep_margins(m_instance, group);
        m_transaction->replace_payload(m_instance, std::move(group));
        for(auto& interaction : m_interactions) {
          if(m_document->find(interaction.m_owner)) {
            m_transaction->add_interaction(interaction);
          }
        }
        if(is_kept) {
          drop_stored_names();
        }
      }

    private:
      const Document* m_document;
      Transaction* m_transaction;
      StateSources* m_sources;
      NodeId m_instance;
      ComponentInstance m_role;
      const Component* m_component;
      const ComponentState* m_state = nullptr;
      const std::unordered_map<NodeId, NodeId>* m_state_masters = nullptr;
      std::unordered_map<NodeId, NodeId> m_masters;
      std::unordered_map<NodeId, NodeId> m_old;
      std::unordered_map<NodeId, std::pair<Node, std::vector<std::string>>>
        m_values;
      std::unordered_map<NodeId, std::optional<double>> m_margins;
      std::unordered_set<NodeId> m_overridden;
      std::unordered_map<NodeId, NodeId> m_removed;
      std::unordered_set<NodeId> m_opened;
      std::vector<Interaction> m_interactions;
      std::vector<std::map<NodeId, std::vector<std::string>>> m_nested_names;
      std::unordered_map<NodeId, NodeId> m_built;

      void keep_owner(const NodeId& layer, const NodeId& owner) {
        auto& owners = m_role.m_overrides.m_owners;
        if(owner == m_instance || m_document->find(owner)) {
          owners.emplace(layer, owner);
        }
      }

      ComponentState store(std::vector<Layer> layers) {
        auto& node = m_document->get(m_instance);
        auto header = NodeHeader();
        header.m_id = generate_node_id();
        header.m_name = node.m_header.m_name;
        header.m_has_custom_name = node.m_header.m_has_custom_name;
        header.m_transform = node.m_header.m_transform;
        header.m_rotation = node.m_header.m_rotation;
        auto group = *node.get_group();
        group.m_component_instance = std::nullopt;
        auto state = ComponentState();
        state.m_id = get_shown_state(*m_component, m_role);
        state.m_name = header.m_name;
        state.m_tree =
          m_transaction->insert_root(std::move(header), std::move(group));
        state.m_sync_map = m_role.m_sync_map;
        state.m_overrides = m_role.m_overrides;
        rekey_root(state.m_overrides, m_instance, state.m_tree);
        state.m_size = m_role.m_size;
        state.m_overflow = m_role.m_overflow;
        for(auto i = std::size_t(0); i != layers.size(); ++i) {
          put_layer(*m_transaction, state.m_tree, i, std::move(layers[i]));
        }
        return state;
      }

      bool find_opened(const NodeId& id) {
        auto is_opened = false;
        for(auto& child : get_rendered_children(*m_document, id)) {
          if(m_removed.contains(to_master(child))) {
            is_opened = true;
          } else if(find_opened(child)) {
            is_opened = true;
          }
        }
        if(is_opened) {
          m_opened.insert(id);
        }
        return is_opened;
      }

      void drop_stored_names() {
        auto& stored = m_role.m_states.back().m_overrides;
        edit_outer_overrides(
          *m_document, *m_transaction, m_instance, [&] (auto& overrides, bool) {
            return drop_names(stored, overrides);
          });
      }

      std::vector<std::string> find_names(const NodeId& id) const {
        auto names = std::vector<std::string>();
        auto add = [&] (const Overrides& overrides) {
          if(auto entry = overrides.m_properties.find(id);
              entry != overrides.m_properties.end()) {
            for(auto& name : entry->second) {
              if(std::find(names.begin(), names.end(), name) == names.end()) {
                names.push_back(name);
              }
            }
          }
        };
        add(m_role.m_overrides);
        if(auto role = get_instance_role(m_document->get(id))) {
          add(role->m_overrides);
        }
        return names;
      }

      void mark_overridden(const NodeId& id) {
        for(auto current = id; !current.is_nil() && current != m_instance;
            current = m_document->get(current).m_parent) {
          if(!m_overridden.insert(current).second) {
            return;
          }
        }
      }

      void take_layout(
          Group& group, const Group& root, const Node& source) const {
        auto spacing = std::map<NodeId, double>();
        if(group.m_stack) {
          for(auto& [layer, margin] : group.m_stack->m_spacing) {
            if(std::ranges::contains(m_role.m_overrides.m_added, layer)) {
              spacing.emplace(layer, margin);
            }
          }
        }
        group.m_stack = root.m_stack;
        group.m_padding = root.m_padding;
        auto source_group = source.get_group();
        if(!group.m_stack || !source_group || !source_group->m_stack) {
          return;
        }
        for(auto& [layer, margin] : source_group->m_stack->m_spacing) {
          if(auto built = m_built.find(layer); built != m_built.end()) {
            spacing.emplace(built->second, margin);
          }
        }
        group.m_stack->m_spacing = std::move(spacing);
      }

      void keep_margins(const NodeId& id, Group& group) const {
        if(!group.m_stack) {
          return;
        }
        auto& spacing = group.m_stack->m_spacing;
        for(auto& child : m_document->get(id).m_children) {
          auto margin = m_margins.find(child);
          if(margin == m_margins.end()) {
            continue;
          }
          spacing.erase(child);
          if(margin->second) {
            spacing.emplace(child, *margin->second);
          }
        }
      }

      std::optional<NodeId> find_master(const NodeId& source) const {
        if(auto entry = m_state_masters->find(source);
            entry != m_state_masters->end()) {
          return entry->second;
        }
        if(auto entry = m_masters.find(source); entry != m_masters.end()) {
          return entry->second;
        }
        return std::nullopt;
      }

      NodeId to_master(const NodeId& source) const {
        return find_master(source).value_or(source);
      }

      NodeId to_source(const NodeId& master) const {
        if(m_state) {
          auto nodes = std::vector<NodeId>();
          collect(*m_document, m_state->m_tree, nodes);
          for(auto& node : nodes) {
            if(find_master(node) == master) {
              return node;
            }
          }
        }
        return master;
      }

      bool build(const NodeId& source, const NodeId& parent,
          std::size_t index) {
        auto master = to_master(source);
        if(m_removed.contains(master)) {
          return false;
        }
        auto id = generate_node_id();
        auto previous = NodeId();
        if(auto old = m_old.find(master); old != m_old.end() &&
            !m_document->find(old->second)) {
          previous = old->second;
          id = previous;
        }
        auto& parent_payload = m_document->get(parent).m_payload;
        auto rendered = find_rendered_node(*m_document, source);
        auto is_full =
          (!previous.is_nil() && m_overridden.contains(previous)) ||
          m_opened.contains(source) ||
          !can_contain(parent_payload, NodeKind::REFERENCE) ||
          rendered && get_instance_role(*rendered);
        if(!is_full) {
          auto header = NodeHeader();
          header.m_id = id;
          m_transaction->insert(parent, index, std::move(header),
            Reference(source));
          m_role.m_sync_map.emplace(id, source);
          m_built.emplace(source, id);
          return true;
        }
        auto values = resolve_node(*m_document, source);
        if(!values) {
          return false;
        }
        auto node = Node(values->m_header, values->m_payload, NodeId(),
          std::vector<NodeId>());
        node.m_header.m_id = id;
        auto names = static_cast<const std::vector<std::string>*>(nullptr);
        if(auto old = m_values.find(previous); old != m_values.end()) {
          names = &old->second.second;
          copy_properties(node, old->second.first, *names);
          if(auto role = get_instance_role(*values)) {
            auto& instance =
              *std::get<Group>(node.m_payload).m_component_instance;
            instance.m_size = role->m_size;
            instance.m_overflow = role->m_overflow;
          }
          m_role.m_overrides.m_properties.emplace(id, *names);
          for(auto& nested_names : m_nested_names) {
            nested_names.emplace(id, *names);
          }
        }
        auto nested = std::optional<ComponentInstance>();
        if(auto group = std::get_if<Group>(&node.m_payload);
            group && group->m_component_instance) {
          nested = *group->m_component_instance;
          auto& role = *group->m_component_instance;
          role.m_states.clear();
          role.m_is_main = false;
          role.m_sync_map.clear();
          role.m_overrides = Overrides();
          if(names) {
            role.m_overrides.m_properties.emplace(id, *names);
          }
        }
        m_transaction->insert(parent, index, std::move(node.m_header),
          std::move(node.m_payload));
        m_role.m_sync_map.emplace(id, source);
        m_built.emplace(source, id);
        if(nested) {
          m_nested_names.emplace_back();
        }
        auto child_index = std::size_t(0);
        auto sync_map = SyncMap();
        auto spacing = std::map<NodeId, double>();
        for(auto& child : get_rendered_children(*m_document, source)) {
          if(build(child, id, child_index)) {
            auto& children = m_document->get(id).m_children;
            auto built = children[child_index];
            auto mirrored = child;
            if(nested) {
              if(auto entry = nested->m_sync_map.find(child);
                  entry != nested->m_sync_map.end()) {
                mirrored = entry->second;
              }
            }
            sync_map.emplace(built, mirrored);
            if(auto margin = get_item_margin(*m_document, child)) {
              spacing.emplace(built, *margin);
            }
            ++child_index;
          }
        }
        if(auto built = m_document->get(id).get_group();
            built && built->m_stack) {
          auto group = *built;
          group.m_stack->m_spacing = std::move(spacing);
          keep_margins(id, group);
          m_transaction->replace_payload(id, std::move(group));
        }
        if(nested) {
          auto group = *m_document->get(id).get_group();
          group.m_component_instance->m_sync_map = std::move(sync_map);
          auto& properties =
            group.m_component_instance->m_overrides.m_properties;
          properties.merge(m_nested_names.back());
          m_nested_names.pop_back();
          if(m_role.m_is_main) {
            for(auto& [layer, names] : nested->m_overrides.m_properties) {
              if(auto built = m_built.find(layer); built != m_built.end()) {
                properties.emplace(built->second, names);
              }
            }
          }
          m_transaction->replace_payload(id, std::move(group));
        }
        return true;
      }
  };

  void rebuild(const Document& document, Transaction& transaction,
      const NodeId& instance, const StateId& state, bool keeps_overrides) {
    auto sources = StateSources(document);
    auto rebuild = Rebuild(document, transaction, sources, instance);
    rebuild.run(state, keeps_overrides, NodeId(), false);
  }

  void materialize_own(const Document& document, Transaction& transaction,
      const NodeId& instance) {
    auto pending = std::deque<NodeId>(document.get(instance).m_children.begin(),
      document.get(instance).m_children.end());
    while(!pending.empty()) {
      auto id = pending.front();
      pending.pop_front();
      auto node = document.find(id);
      if(!node) {
        continue;
      }
      if(node->get_reference() &&
          find_instance(document, node->m_parent) == instance) {
        materialize_reference(document, transaction, id);
        node = document.find(id);
        if(!node) {
          continue;
        }
      }
      if(!get_instance_role(*node)) {
        pending.insert(
          pending.end(), node->m_children.begin(), node->m_children.end());
      }
    }
  }

  NodeId renew(const Document& document, Transaction& transaction,
      const NodeId& id) {
    auto node = document.get(id);
    auto index = get_index(document, id);
    auto header = node.m_header;
    header.m_id = generate_node_id();
    auto interactions = std::vector<Interaction>();
    for(auto& interaction : document.get_prototype().m_interactions) {
      if(interaction.m_owner == id) {
        interactions.push_back(interaction);
      }
    }
    auto renewed = transaction.insert(
      node.m_parent, index, std::move(header), node.m_payload);
    for(auto i = std::size_t(0); i != node.m_children.size(); ++i) {
      transaction.move(node.m_children[i], renewed, i);
    }
    transaction.remove(id);
    for(auto& interaction : interactions) {
      interaction.m_owner = renewed;
      transaction.add_interaction(std::move(interaction));
    }
    if(auto parent = node.m_parent.is_nil() ? nullptr :
        document.find(node.m_parent)) {
      if(auto group = parent->get_group(); group && group->m_stack &&
          group->m_stack->m_spacing.contains(id)) {
        auto payload = *group;
        auto& spacing = payload.m_stack->m_spacing;
        auto margin = spacing.at(id);
        spacing.erase(id);
        spacing.emplace(renewed, margin);
        transaction.replace_payload(node.m_parent, std::move(payload));
      }
    }
    return renewed;
  }

  bool is_in_compound(const Document& document, const NodeId& id) {
    if(auto parent = document.find(document.get(id).m_parent)) {
      if(auto shape = parent->get_shape()) {
        return std::holds_alternative<CompoundShape>(shape->m_geometry);
      }
    }
    return false;
  }

  const ComponentState* find_stored_state(const Document& document,
      const Component& component, const ComponentInstance& role,
      const StateId& state) {
    auto target = state.is_nil() ? component.m_default_state : state;
    auto stored = std::ranges::find_if(role.m_states,
      [&] (const auto& candidate) {
        return candidate.m_id == target && document.find(candidate.m_tree);
      });
    return stored == role.m_states.end() ? nullptr : &*stored;
  }

  bool restore_state(const Document& document, Transaction& transaction,
      StateSources& sources, const NodeId& id, const StateId& state) {
    auto role = *get_instance_role(document.get(id));
    if(role.m_is_main) {
      return false;
    }
    auto& component = get_component(document, role.m_component);
    auto target = state.is_nil() ? component.m_default_state : state;
    auto stored = find_stored_state(document, component, role, state);
    if(!stored) {
      return false;
    }
    auto record = *stored;
    role.m_states.erase(
      role.m_states.begin() + (stored - role.m_states.data()));
    auto is_kept = is_state_kept(document, sources, id);
    auto header = document.get(id).m_header;
    auto tree_header = document.get(record.m_tree).m_header;
    auto group = *document.get(id).get_group();
    auto tree_group = Group();
    if(auto stored_group = document.get(record.m_tree).get_group()) {
      tree_group = *stored_group;
    }
    auto nodes = std::vector<NodeId>();
    collect(document, id, nodes);
    collect(document, record.m_tree, nodes);
    auto subtree = std::unordered_set<NodeId>(nodes.begin(), nodes.end());
    auto held = sources.find_held(id);
    auto interactions =
      held ? *held : transaction.find_interactions(subtree);
    auto active = take_children(document, id);
    auto shown = take_children(document, record.m_tree);
    for(auto& child : std::vector<NodeId>(document.get(id).m_children)) {
      transaction.remove(child);
    }
    for(auto& child :
        std::vector<NodeId>(document.get(record.m_tree).m_children)) {
      transaction.remove(child);
    }
    drop_kept(document, interactions);
    for(auto i = std::size_t(0); i != shown.size(); ++i) {
      put_layer(transaction, id, i, std::move(shown[i]));
    }
    if(is_kept) {
      for(auto i = std::size_t(0); i != active.size(); ++i) {
        put_layer(transaction, record.m_tree, i, std::move(active[i]));
      }
    }
    for(auto& interaction : interactions) {
      if(document.find(interaction.m_owner)) {
        transaction.add_interaction(interaction);
      }
    }
    auto current = ComponentState();
    current.m_id = get_shown_state(component, role);
    current.m_name = tree_header.m_name;
    current.m_tree = record.m_tree;
    current.m_sync_map = role.m_sync_map;
    current.m_overrides = role.m_overrides;
    rekey_root(current.m_overrides, id, record.m_tree);
    current.m_size = role.m_size;
    current.m_overflow = role.m_overflow;
    auto shift = Point(role.m_overflow.m_left - record.m_overflow.m_left,
      role.m_overflow.m_top - record.m_overflow.m_top);
    auto root_names = role.m_overrides.m_properties.find(id);
    auto overrides = record.m_overrides;
    overrides.m_properties.erase(record.m_tree);
    if(root_names != role.m_overrides.m_properties.end()) {
      overrides.m_properties.emplace(id, root_names->second);
    }
    role.m_state = target == component.m_default_state ? StateId() : target;
    role.m_size = record.m_size;
    role.m_overflow = record.m_overflow;
    role.m_sync_map = std::move(record.m_sync_map);
    auto hidden = std::exchange(role.m_overrides, std::move(overrides));
    if(is_kept) {
      role.m_states.push_back(std::move(current));
      auto stored_group = std::move(group);
      stored_group.m_component_instance = std::nullopt;
      tree_header.m_transform = header.m_transform;
      transaction.replace_payload(record.m_tree, std::move(stored_group));
      transaction.replace_header(std::move(tree_header));
    } else {
      transaction.remove(record.m_tree);
    }
    auto shown_names = role.m_overrides.m_properties;
    shown_names.erase(id);
    hidden.m_properties.erase(id);
    tree_group.m_component_instance = std::move(role);
    transaction.replace_payload(id, std::move(tree_group));
    edit_outer_overrides(document, transaction, id,
      [&] (auto& overrides, auto is_shown) {
        auto is_changed = drop_names(hidden, overrides);
        if(is_shown) {
          for(auto& [layer, names] : shown_names) {
            is_changed |=
              overrides.m_properties.emplace(layer, names).second;
          }
        }
        return is_changed;
      });
    header.m_transform =
      header.m_transform * make_translation(shift.m_x, shift.m_y);
    transaction.replace_header(std::move(header));
    return true;
  }

  bool restore_state(const Document& document, Transaction& transaction,
      const NodeId& id, const StateId& state) {
    auto sources = StateSources(document);
    return restore_state(document, transaction, sources, id, state);
  }

  void hold_interactions(const Document& document, Transaction& transaction,
      StateSources& sources, const std::vector<NodeId>& instances,
      const StateId& state) {
    if(instances.size() < 2) {
      return;
    }
    auto selected =
      std::unordered_set<NodeId>(instances.begin(), instances.end());
    auto roots = std::unordered_map<NodeId, NodeId>();
    auto switched = std::vector<NodeId>();
    for(auto& id : instances) {
      auto& node = document.get(id);
      auto& role = *get_instance_role(node);
      if(role.m_is_main || !is_on_canvas_tree(document, id)) {
        return;
      }
      for(auto parent = node.m_parent; !parent.is_nil();
          parent = document.get(parent).m_parent) {
        if(selected.contains(parent)) {
          return;
        }
      }
      auto& component = get_component(document, role.m_component);
      auto target = state.is_nil() ? component.m_default_state : state;
      if(get_shown_state(component, role) == target) {
        continue;
      }
      switched.push_back(id);
      roots.emplace(id, id);
      if(auto stored = find_stored_state(document, component, role, state)) {
        roots.emplace(stored->m_tree, id);
      }
    }
    auto hosts = std::unordered_map<NodeId, NodeId>();
    auto owners = std::unordered_set<NodeId>();
    for(auto& interaction : document.get_prototype().m_interactions) {
      auto& owner = interaction.m_owner;
      for(auto parent = document.get(owner).m_parent; !parent.is_nil();
          parent = document.get(parent).m_parent) {
        if(auto root = roots.find(parent); root != roots.end()) {
          hosts.emplace(owner, root->second);
          owners.insert(owner);
          break;
        }
      }
    }
    sources.hold(switched);
    for(auto& interaction : transaction.take_interactions(owners)) {
      auto host = hosts.at(interaction.m_owner);
      sources.hold(host, std::move(interaction));
    }
  }

  NodeId find_canonical(
      const Document& document, const NodeId& id, const StateId& state) {
    auto& role = *get_instance_role(document.get(id));
    if(role.m_is_main) {
      return NodeId();
    }
    auto canonical = NodeId();
    for(auto instance = find_instance(document, document.get(id).m_parent);
        !instance.is_nil() &&
          !get_instance_role(document.get(instance))->m_is_main;
        instance = find_instance(document, document.get(instance).m_parent)) {
      auto sources = find_sources(document, instance, std::vector{id});
      auto source = sources.find(id);
      auto shown = source == sources.end() ? nullptr :
        find_rendered_node(document, source->second);
      auto shown_role = shown ? get_instance_role(*shown) : nullptr;
      if(shown_role && shown_role->m_component == role.m_component) {
        auto& component = get_component(document, role.m_component);
        canonical = get_shown_state(component, *shown_role) ==
          (state.is_nil() ? component.m_default_state : state) ?
          shown->get_id() : NodeId();
      }
    }
    return canonical;
  }

  bool is_in_repeat_grid(const Document& document, const NodeId& id) {
    auto current = document.get(id).m_parent;
    for(auto depth = 0; depth != 256 && !current.is_nil(); ++depth) {
      auto& node = document.get(current);
      if(auto group = node.get_group(); group && group->m_repeat_grid) {
        return true;
      }
      current = node.m_parent;
    }
    return false;
  }

  NodeId swap_instance(const Document& document, Transaction& transaction,
      const NodeId& id, const ComponentId& component,
      const TextMeasurer& measurer) {
    auto node = document.get(id);
    auto& role = *get_instance_role(node);
    auto has_custom_name = is_renamed(node);
    auto is_nested = is_inside_instance(document, id);
    if(auto parent = document.find(node.m_parent);
        parent && parent->get_reference()) {
      materialize_reference(document, transaction, node.m_parent);
    }
    auto inherited = derive_inherited(find_component_interactions(
      document, get_component(document, role.m_component)), id);
    auto interactions = std::vector<Interaction>();
    for(auto& interaction : document.get_prototype().m_interactions) {
      if(interaction.m_owner == id && !inherited.contains(interaction.m_id)) {
        interactions.push_back(interaction);
      }
    }
    auto& transform = node.m_header.m_transform;
    auto rotation = make_rotation(std::atan2(transform.m_b, transform.m_a));
    auto bounds =
      get_local_bounds(document, id, BoundsType::GEOMETRY, measurer);
    auto spacing = std::optional<double>();
    if(auto parent = document.find(node.m_parent)) {
      if(auto group = parent->get_group(); group && group->m_stack) {
        if(auto entry = group->m_stack->m_spacing.find(id);
            entry != group->m_stack->m_spacing.end()) {
          spacing = entry->second;
        }
      }
    }
    auto index = get_index(document, id);
    transaction.remove(id);
    auto swapped = insert_instance(
      document, transaction, component, node.m_parent, index, rotation,
      measurer);
    auto header = document.get(swapped).m_header;
    if(has_custom_name) {
      header.m_name = node.m_header.m_name;
      header.m_has_custom_name = true;
    }
    header.m_is_locked = node.m_header.m_is_locked;
    header.m_opacity = node.m_header.m_opacity;
    header.m_blend_mode = node.m_header.m_blend_mode;
    header.m_is_isolated = node.m_header.m_is_isolated;
    header.m_is_visible = node.m_header.m_is_visible;
    header.m_is_fixed_position = node.m_header.m_is_fixed_position;
    header.m_is_marked_for_export = node.m_header.m_is_marked_for_export;
    if(is_nested) {
      header.m_constraints = node.m_header.m_constraints;
    }
    if(bounds) {
      if(auto swapped_bounds = get_local_bounds(
          document, swapped, BoundsType::GEOMETRY, measurer)) {
        auto from = transform.map(*bounds);
        auto to = rotation.map(*swapped_bounds);
        header.m_transform =
          make_translation(from.m_x - to.m_x, from.m_y - to.m_y) * rotation;
      }
    }
    transaction.replace_header(std::move(header));
    if(spacing) {
      auto group = *document.get(node.m_parent).get_group();
      group.m_stack->m_spacing.erase(id);
      group.m_stack->m_spacing.emplace(swapped, *spacing);
      transaction.replace_payload(node.m_parent, std::move(group));
    }
    for(auto& interaction : interactions) {
      interaction.m_owner = swapped;
      transaction.add_interaction(std::move(interaction));
    }
    return swapped;
  }

  void materialize_ancestors(const Document& document,
      Transaction& transaction, const NodeId& id) {
    auto ancestors = std::vector<NodeId>();
    for(auto parent = document.get(id).m_parent; !parent.is_nil();
        parent = document.get(parent).m_parent) {
      if(!document.get(parent).get_reference()) {
        break;
      }
      ancestors.push_back(parent);
    }
    for(auto i = ancestors.rbegin(); i != ancestors.rend(); ++i) {
      materialize_reference(document, transaction, *i);
    }
  }

  void check_editable(const Document& document, const ComponentId& id) {
    get_component(document, id);
    if(is_linked(document, id)) {
      throw std::invalid_argument("A linked component can not be edited.");
    }
  }

  void drop_inherited_overrides(const Document& document,
      Transaction& transaction, const NodeId& id,
      const Overrides& overrides) {
    if(!get_instance_role(document.get(id))) {
      return;
    }
    auto group = *document.get(id).get_group();
    std::erase_if(group.m_component_instance->m_overrides.m_properties,
      [&] (auto& entry) {
        auto names = overrides.m_properties.find(entry.first);
        std::erase_if(entry.second, [&] (const auto& name) {
          return names == overrides.m_properties.end() ||
            std::find(names->second.begin(), names->second.end(), name) ==
              names->second.end();
        });
        return entry.second.empty();
      });
    if(group != *document.get(id).get_group()) {
      transaction.replace_payload(id, std::move(group));
    }
  }

  Overrides remap_overrides(Overrides overrides,
      const std::unordered_map<NodeId, NodeId>& mapping) {
    auto remap = [&] (const NodeId& id) {
      if(auto entry = mapping.find(id); entry != mapping.end()) {
        return entry->second;
      }
      return id;
    };
    for(auto& id : overrides.m_added) {
      id = remap(id);
    }
    for(auto& id : overrides.m_removed) {
      id = remap(id);
    }
    auto reordered = std::map<NodeId, NodeId>();
    for(auto& entry : overrides.m_reordered) {
      reordered.emplace(remap(entry.first), remap(entry.second));
    }
    overrides.m_reordered = std::move(reordered);
    auto properties = std::map<NodeId, std::vector<std::string>>();
    for(auto& entry : overrides.m_properties) {
      properties.emplace(remap(entry.first), entry.second);
    }
    overrides.m_properties = std::move(properties);
    auto owners = std::map<NodeId, NodeId>();
    for(auto& entry : overrides.m_owners) {
      owners.emplace(remap(entry.first), remap(entry.second));
    }
    overrides.m_owners = std::move(owners);
    return overrides;
  }

  void add_state_interactions(Transaction& transaction,
      const Component& component, const ComponentState& state,
      StateKind kind) {
    auto animation =
      Animation(Transition::AUTO_ANIMATE, Easing::EASE_OUT, STATE_DURATION);
    if(kind == StateKind::HOVER) {
      transaction.add_interaction(Interaction(InteractionId(),
        component.m_master, HoverTrigger(),
        StateTransition(state.m_id, animation)));
    } else if(kind == StateKind::TOGGLE) {
      transaction.add_interaction(Interaction(InteractionId(),
        component.m_master, TapTrigger(),
        StateTransition(state.m_id, animation)));
      transaction.add_interaction(Interaction(InteractionId(), state.m_tree,
        TapTrigger(), StateTransition(component.m_default_state, animation)));
    }
  }
}

MakeComponentCommand::MakeComponentCommand(
  std::vector<NodeId> nodes, TextMeasurer measurer) noexcept
  : m_nodes(std::move(nodes)),
    m_measurer(std::move(measurer)) {}

const ComponentId& MakeComponentCommand::get_component() const {
  return m_component;
}

const NodeId& MakeComponentCommand::get_main() const {
  return m_main;
}

std::string MakeComponentCommand::get_label() const {
  return "Make Component";
}

void MakeComponentCommand::apply(
    const Document& document, Transaction& transaction) {
  auto nodes = get_top_level(document, m_nodes);
  std::erase_if(nodes, [&] (const auto& id) {
    return is_tree_root(document, id);
  });
  if(nodes.empty()) {
    throw std::invalid_argument("There is nothing to make a component of.");
  }
  auto is_nested = false;
  for(auto& id : nodes) {
    if(document.get(id).get_artboard()) {
      throw std::invalid_argument("An artboard can not be a component.");
    }
    if(is_inside_instance(document, id)) {
      is_nested = true;
      materialize_ancestors(document, transaction, id);
    }
  }
  if(is_nested) {
    materialize_references(document, transaction, nodes);
  }
  auto name = std::string();
  auto constraints = std::optional<Constraints>();
  auto path = std::vector<std::string>();
  if(nodes.size() == 1) {
    auto& header = document.get(nodes.front()).m_header;
    if(header.m_has_custom_name) {
      name = get_entered_name(header.m_name);
    }
    path = get_group_names(header.m_name);
    if(header.m_constraints.m_is_custom) {
      constraints = header.m_constraints;
    }
  }
  auto is_named = !name.empty();
  if(!is_named) {
    name = make_node_name(document, get_prefix("Component"));
  }
  m_placed.clear();
  m_unedited_mains.clear();
  if(nodes.size() == 1 && is_plain_group(document.get(nodes.front())) &&
      !has_visual_styles(document.get(nodes.front()))) {
    m_main = renew(document, transaction, nodes.front());
    m_placed.push_back(m_main);
  } else {
    for(auto& id : nodes) {
      if(document.get(id).m_header.m_constraints.m_is_custom) {
        auto header = document.get(id).m_header;
        header.m_constraints.m_is_custom = false;
        transaction.replace_header(std::move(header));
      }
    }
    auto group = GroupCommand(std::move(nodes), name);
    if(m_container) {
      group.set_container(*m_container);
    }
    group.apply(document, transaction);
    m_main = group.get_group();
    m_unedited_mains = group.get_unedited_mains();
    if(constraints) {
      auto header = document.get(m_main).m_header;
      header.m_constraints = *constraints;
      transaction.replace_header(std::move(header));
    }
  }
  auto main_header = document.get(m_main).m_header;
  main_header.m_has_custom_name = is_named;
  if(is_named) {
    main_header.m_name = name;
  } else {
    main_header.m_name = name + std::string(NUMBER_SEPARATOR) + "1";
  }
  if(main_header != document.get(m_main).m_header) {
    transaction.replace_header(std::move(main_header));
  }
  auto mapping = std::unordered_map<NodeId, NodeId>();
  auto master = clone_tree(document, transaction, m_main, mapping);
  if(!m_placed.empty()) {
    m_placed.push_back(master);
  }
  auto master_header = document.get(master).m_header;
  master_header.m_name = name;
  master_header.m_transform = Matrix();
  master_header.m_transform_3d = std::nullopt;
  master_header.m_opaque = OpaqueData();
  transaction.replace_header(std::move(master_header));
  auto size = Size(0, 0);
  if(auto bounds = get_local_bounds(
      document, m_main, BoundsType::GEOMETRY, m_measurer)) {
    size = Size(bounds->m_width, bounds->m_height);
  }
  auto component = Component();
  component.m_name = name;
  component.m_master = master;
  component.m_size = size;
  m_component = transaction.add_component(std::move(component));
  if(path.empty()) {
    place_new_assets(document, transaction, COMPONENT_SECTION);
  } else {
    file_asset(document, transaction, master, path);
  }
  auto role = ComponentInstance();
  role.m_component = m_component;
  role.m_size = size;
  for(auto& entry : mapping) {
    if(entry.first != m_main) {
      role.m_sync_map.emplace(entry.first, entry.second);
    }
  }
  role.m_is_main = true;
  role.m_is_name_inherited = document.get(m_main).m_header.m_has_custom_name;
  auto group = *document.get(m_main).get_group();
  group.m_component_instance = std::move(role);
  transaction.replace_payload(m_main, std::move(group));
  record_constraints(document, transaction, m_main, m_measurer);
  for(auto& [id, source] : mapping) {
    auto& constraints = document.get(id).m_header.m_constraints;
    if(id != m_main &&
        document.get(source).m_header.m_constraints != constraints) {
      auto header = document.get(source).m_header;
      header.m_constraints = constraints;
      transaction.replace_header(std::move(header));
    }
  }
  if(is_nested) {
    auto moved = std::vector<NodeId>();
    collect(document, m_main, moved);
    for(auto instance = find_instance(document, document.get(m_main).m_parent);
        !instance.is_nil(); instance = find_instance(
          document, document.get(instance).m_parent)) {
      auto outer = *document.get(instance).get_group();
      auto& sync_map = outer.m_component_instance->m_sync_map;
      auto size = sync_map.size();
      for(auto& id : moved) {
        sync_map.erase(id);
      }
      if(sync_map.size() != size) {
        transaction.replace_payload(instance, std::move(outer));
      }
    }
  }
}

void MakeComponentCommand::set_container(const NodeId& container) {
  m_container = container;
}

std::optional<std::vector<NodeId>> MakeComponentCommand::get_selection() const {
  return std::vector{m_main};
}

std::vector<NodeId> MakeComponentCommand::get_placed() const {
  return m_placed;
}

std::vector<NodeId> MakeComponentCommand::get_unedited_mains() const {
  return m_unedited_mains;
}

UngroupComponentCommand::UngroupComponentCommand(
  std::vector<NodeId> nodes, TextMeasurer measurer) noexcept
  : m_nodes(std::move(nodes)),
    m_measurer(std::move(measurer)) {}

std::string UngroupComponentCommand::get_label() const {
  if(m_nodes.size() > 1) {
    return "Ungroup Components";
  }
  return "Ungroup Component";
}

void UngroupComponentCommand::apply(
    const Document& document, Transaction& transaction) {
  m_selection.clear();
  auto instances = get_ungroupable_instances(document, m_nodes);
  if(instances.empty()) {
    throw std::invalid_argument("There is no component instance to ungroup.");
  }
  for(auto& id : instances) {
    materialize_reference(document, transaction, id);
    materialize_own(document, transaction, id);
    auto header = document.get(id).m_header;
    header.m_opaque = OpaqueData();
    transaction.replace_header(std::move(header));
    auto group = *document.get(id).get_group();
    for(auto& state : group.m_component_instance->m_states) {
      if(document.find(state.m_tree)) {
        transaction.remove(state.m_tree);
      }
    }
    group.m_component_instance = std::nullopt;
    transaction.replace_payload(id, std::move(group));
  }
  auto ungroup = UngroupCommand(instances, "Ungroup", m_measurer);
  ungroup.apply(document, transaction);
  if(auto selection = ungroup.get_selection()) {
    m_selection = std::move(*selection);
  }
}

std::optional<std::vector<NodeId>>
    UngroupComponentCommand::get_selection() const {
  return m_selection;
}

namespace {
  std::vector<NodeId> find_stored_instances(
      const Document& document, const NodeId& id) {
    auto instances = std::vector<NodeId>();
    auto component = get_instance_role(document.get(id))->m_component;
    for(auto ancestor = find_instance(document, document.get(id).m_parent);
        !ancestor.is_nil();
        ancestor = find_instance(document, document.get(ancestor).m_parent)) {
      if(!get_instance_role(document.get(ancestor))->m_is_main) {
        continue;
      }
      auto sources = find_sources(document, ancestor, std::vector{id});
      auto source = sources.find(id);
      auto node =
        source == sources.end() ? nullptr : document.find(source->second);
      auto role = node ? get_instance_role(*node) : nullptr;
      if(role && !role->m_is_main && role->m_component == component) {
        instances.push_back(source->second);
      }
    }
    return instances;
  }

  bool has_missing_source(
      const Document& document, const ComponentInstance& instance) {
    return std::ranges::any_of(instance.m_sync_map, [&] (const auto& entry) {
      return document.find(entry.first) && !document.find(entry.second);
    });
  }

  std::vector<NodeId> find_unlinked_counterparts(
      const Document& document, const std::vector<NodeId>& instances) {
    auto components = std::unordered_set<ComponentId>();
    for(auto& instance : instances) {
      components.insert(
        get_instance_role(document.get(instance))->m_component);
    }
    auto candidates = std::vector<NodeId>();
    document.get_nodes().for_each([&] (const Node& node) {
      auto role = get_instance_role(node);
      if(role && !role->m_is_main && components.contains(role->m_component) &&
          has_missing_source(document, *role) &&
          !std::ranges::contains(instances, node.get_id())) {
        candidates.push_back(node.get_id());
      }
    });
    if(candidates.empty()) {
      return {};
    }
    auto finder = SourceFinder(document);
    auto counterparts = std::vector<std::pair<int, NodeId>>();
    for(auto& candidate : candidates) {
      auto current = candidate;
      for(auto depth = 0; depth != 256; ++depth) {
        auto holder = find_instance(document, document.get(current).m_parent);
        if(holder.is_nil()) {
          holder = find_root(document, current);
        }
        auto sources = finder.find(holder, std::vector{current});
        auto source = sources.find(current);
        if(source == sources.end() || source->second == current ||
            !document.find(source->second)) {
          break;
        }
        current = source->second;
        if(std::ranges::contains(instances, current)) {
          counterparts.emplace_back(depth, candidate);
          break;
        }
      }
    }
    std::ranges::stable_sort(
      counterparts, {}, &std::pair<int, NodeId>::first);
    auto ids = std::vector<NodeId>();
    for(auto& counterpart : counterparts) {
      ids.push_back(counterpart.second);
    }
    return ids;
  }

  void relink(const Document& document, const NodeId& source,
      const NodeId& parent, SyncMap& sync_map) {
    auto sources = get_rendered_children(document, source);
    for(auto& child : document.get(parent).m_children) {
      auto node = find_rendered_node(document, child);
      if(!node) {
        continue;
      }
      auto match = std::ranges::find_if(sources, [&] (const auto& id) {
        auto candidate = find_rendered_node(document, id);
        return candidate &&
          candidate->m_header.m_name == node->m_header.m_name &&
          candidate->m_payload.index() == node->m_payload.index();
      });
      if(match == sources.end()) {
        continue;
      }
      auto link = sync_map.find(child);
      if(link == sync_map.end() || !document.find(link->second)) {
        sync_map.insert_or_assign(child, *match);
      }
      if(!get_instance_role(*node)) {
        relink(document, *match, child, sync_map);
      }
      sources.erase(match);
    }
  }

  void reset_unlinked(const Document& document, Transaction& transaction,
      const NodeId& instance) {
    auto layers = std::vector<NodeId>();
    collect(document, instance, layers);
    layers.erase(layers.begin());
    auto group = *document.get(instance).get_group();
    auto& role = *group.m_component_instance;
    auto state = role.m_state;
    relink(
      document, get_source_tree(document, role), instance, role.m_sync_map);
    transaction.replace_payload(instance, std::move(group));
    rebuild(document, transaction, instance, state, true);
    edit_outer_overrides(document, transaction, instance,
      [&] (auto& overrides, auto) {
        auto count = overrides.m_properties.size();
        for(auto& layer : layers) {
          if(!document.find(layer)) {
            overrides.m_properties.erase(layer);
          }
        }
        return overrides.m_properties.size() != count;
      });
  }

  using SourceMaps = std::map<NodeId, std::map<NodeId, NodeId>>;

  NodeId find_mirrored(const Document& document, const NodeId& source) {
    auto instance = find_instance(document, document.get(source).m_parent);
    if(instance.is_nil()) {
      return source;
    }
    auto& sync_map = get_instance_role(document.get(instance))->m_sync_map;
    auto entry = sync_map.find(source);
    return entry == sync_map.end() ? source : entry->second;
  }

  void restore_ids(const Document& document, Transaction& transaction,
      const NodeId& id, const NodeId& holder,
      const std::unordered_map<NodeId, NodeId>& ids, SourceMaps& maps) {
    auto node = document.find(id);
    if(!node) {
      return;
    } else if(!node->get_reference()) {
      auto owner = get_instance_role(*node) ? id : holder;
      for(auto& child : std::vector<NodeId>(node->m_children)) {
        restore_ids(document, transaction, child, owner, ids, maps);
      }
      return;
    } else if(node->get_reference()->m_has_children) {
      return;
    }
    auto reference = *node->get_reference();
    auto sources = get_rendered_children(document, reference.m_source);
    auto is_kept = std::ranges::any_of(sources, [&] (const auto& source) {
      auto kept = ids.find(source);
      return kept != ids.end() && !document.find(kept->second);
    });
    if(!is_kept) {
      return;
    }
    auto rendered = find_rendered_node(document, reference.m_source);
    auto is_nested = rendered && get_instance_role(*rendered);
    auto owner = is_nested ? id : holder;
    reference.m_has_children = true;
    transaction.replace_payload(id, std::move(reference));
    for(auto& source : sources) {
      auto header = NodeHeader();
      header.m_id = generate_node_id();
      if(auto kept = ids.find(source);
          kept != ids.end() && !document.find(kept->second)) {
        header.m_id = kept->second;
      }
      auto child = header.m_id;
      transaction.append(id, std::move(header), Reference(source));
      maps[owner].emplace(child, find_mirrored(document, source));
      restore_ids(document, transaction, child, owner, ids, maps);
    }
    if(is_nested) {
      materialize_reference(document, transaction, id);
    }
  }

  void restore_ids(const Document& document, Transaction& transaction,
      const NodeId& instance, const std::unordered_map<NodeId, NodeId>& ids) {
    auto maps = SourceMaps();
    restore_ids(document, transaction, instance, instance, ids, maps);
    for(auto& [holder, sources] : maps) {
      auto group = *document.get(holder).get_group();
      auto& sync_map = group.m_component_instance->m_sync_map;
      for(auto& [child, source] : sources) {
        sync_map.insert_or_assign(child, source);
      }
      transaction.replace_payload(holder, std::move(group));
    }
  }

  std::unordered_map<NodeId, NodeId> find_ids(
      const Document& document, const NodeId& instance) {
    auto nodes = std::vector<NodeId>();
    collect(document, instance, nodes);
    nodes.erase(nodes.begin());
    auto ids = std::unordered_map<NodeId, NodeId>();
    for(auto& entry : find_sources(document, instance, nodes)) {
      ids.emplace(entry.second, entry.first);
    }
    return ids;
  }
}

ResetOverridesCommand::ResetOverridesCommand(
  std::vector<NodeId> nodes) noexcept
  : m_nodes(std::move(nodes)) {}

std::string ResetOverridesCommand::get_label() const {
  return "Reset to Main State";
}

void ResetOverridesCommand::apply(
    const Document& document, Transaction& transaction) {
  auto instances = std::vector<std::pair<NodeId, bool>>();
  for(auto& id : get_instances(document, m_nodes)) {
    if(get_instance_role(document.get(id))->m_is_main) {
      continue;
    }
    for(auto& stored : find_stored_instances(document, id)) {
      instances.emplace_back(stored, true);
    }
    instances.emplace_back(id, false);
  }
  auto stored = std::vector<NodeId>();
  for(auto& [id, is_stored] : instances) {
    if(is_stored) {
      stored.push_back(id);
    }
  }
  auto counterparts = find_unlinked_counterparts(document, stored);
  for(auto& [id, is_stored] : instances) {
    auto role = *get_instance_role(document.get(id));
    auto names = std::vector<std::string>();
    if(auto entry = role.m_overrides.m_properties.find(id);
        entry != role.m_overrides.m_properties.end()) {
      names = entry->second;
    }
    auto& component = get_component(document, role.m_component);
    auto has_custom_name = is_renamed(document.get(id));
    auto ids = std::unordered_map<NodeId, NodeId>();
    if(is_stored) {
      ids = find_ids(document, id);
    }
    rebuild(document, transaction, id, role.m_state, false);
    if(is_stored) {
      restore_ids(document, transaction, id, ids);
    }
    role.m_overrides.m_properties.erase(id);
    edit_outer_overrides(document, transaction, id,
      [&] (auto& overrides, auto) {
        return drop_names(role.m_overrides, overrides);
      });
    std::erase_if(names, [&] (const auto& name) {
      return name == "width" || name == "height" ||
        has_custom_name && is_name_property(name);
    });
    if(!names.empty()) {
      auto group = *document.get(id).get_group();
      group.m_component_instance->m_overrides.m_properties.insert_or_assign(
        id, std::move(names));
      transaction.replace_payload(id, std::move(group));
    }
    if(has_custom_name) {
      auto is_inherited = false;
      auto name = component.m_name;
      if(auto master = document.find(component.m_master)) {
        is_inherited = master->m_header.m_has_custom_name;
        name = master->m_header.m_name;
      }
      auto header = document.get(id).m_header;
      header.m_has_custom_name = is_inherited;
      if(is_inherited) {
        header.m_name = std::move(name);
      } else {
        header.m_name = make_instance_name(document, role.m_component);
      }
      if(header != document.get(id).m_header) {
        transaction.replace_header(std::move(header));
      }
      auto group = *document.get(id).get_group();
      if(group.m_component_instance->m_is_name_inherited != is_inherited) {
        group.m_component_instance->m_is_name_inherited = is_inherited;
        transaction.replace_payload(id, std::move(group));
      }
    }
  }
  for(auto& id : counterparts) {
    if(document.find(id)) {
      reset_unlinked(document, transaction, id);
    }
  }
}

SetInstanceStateCommand::SetInstanceStateCommand(
  std::vector<NodeId> nodes, const StateId& state) noexcept
  : m_nodes(std::move(nodes)),
    m_state(state) {}

std::string SetInstanceStateCommand::get_label() const {
  return "Change State";
}

void SetInstanceStateCommand::apply(
    const Document& document, Transaction& transaction) {
  auto instances = get_instances(document, m_nodes);
  auto selected =
    std::unordered_set<NodeId>(instances.begin(), instances.end());
  auto followers = std::unordered_set<NodeId>();
  for(auto i = std::size_t(0), count = instances.size(); i != count; ++i) {
    auto role = *get_instance_role(document.get(instances[i]));
    if(role.m_is_main || followers.contains(instances[i])) {
      continue;
    }
    for(auto& id : find_cell_counterparts(document, instances[i])) {
      auto rendered = find_rendered_node(document, id);
      auto counterpart = rendered ? get_instance_role(*rendered) : nullptr;
      if(counterpart && !counterpart->m_is_main &&
          counterpart->m_component == role.m_component) {
        followers.insert(id);
        if(selected.insert(id).second) {
          materialize_reference(document, transaction, id);
          instances.push_back(id);
        }
      }
    }
  }
  auto sources = StateSources(document);
  hold_interactions(document, transaction, sources, instances, m_state);
  for(auto& id : instances) {
    auto role = *get_instance_role(document.get(id));
    auto& component = get_component(document, role.m_component);
    auto state = m_state;
    if(state == component.m_default_state) {
      state = StateId();
    }
    if(!state.is_nil() && !find_state(component, state)) {
      throw std::invalid_argument("Unknown state.");
    }
    if(role.m_state == state ||
        role.m_state == component.m_default_state && state.is_nil()) {
      continue;
    }
    if(restore_state(document, transaction, sources, id, state)) {
      continue;
    }
    auto rebuild = Rebuild(document, transaction, sources, id);
    rebuild.run(state, true, find_canonical(document, id, state), true);
    if(!is_on_canvas_tree(document, id)) {
      sources.clear();
    }
  }
}

void Rellu::follow_instance_state(const Document& document,
    Transaction& transaction, const NodeId& copy, const NodeId& canonical) {
  auto state = get_instance_role(document.get(canonical))->m_state;
  auto sources = StateSources(document);
  if(restore_state(document, transaction, sources, copy, state)) {
    return;
  }
  auto rebuild = Rebuild(document, transaction, sources, copy);
  rebuild.run(state, true, canonical, true);
}

void Rellu::resync_instance(
    const Document& document, Transaction& transaction, const NodeId& id) {
  rebuild(document, transaction, id,
    get_instance_role(document.get(id))->m_state, true);
}

void Rellu::resync_instance_state(const Document& document,
    Transaction& transaction, const NodeId& id, const StateId& state) {
  auto transform = document.get(id).m_header.m_transform;
  auto shown = get_instance_role(document.get(id))->m_state;
  if(!restore_state(document, transaction, id, state)) {
    return;
  }
  rebuild(document, transaction, id, state, true);
  if(!restore_state(document, transaction, id, shown)) {
    rebuild(document, transaction, id, shown, true);
  }
  auto header = document.get(id).m_header;
  header.m_transform = transform;
  transaction.replace_header(std::move(header));
}

SwapComponentCommand::SwapComponentCommand(std::vector<NodeId> nodes,
  const ComponentId& component, TextMeasurer measurer) noexcept
  : m_nodes(std::move(nodes)),
    m_component(component),
    m_measurer(std::move(measurer)) {}

std::string SwapComponentCommand::get_label() const {
  return "Replace Component";
}

void SwapComponentCommand::apply(
    const Document& document, Transaction& transaction) {
  get_component(document, m_component);
  m_selection.clear();
  for(auto& id : m_nodes) {
    auto node = document.find(id);
    if(!node || !node->get_reference() || !is_inside_instance(document, id)) {
      continue;
    }
    if(auto resolution = resolve_reference(document.get_nodes(), id);
        resolution && get_instance_role(document.get(resolution->m_source))) {
      materialize_reference(document, transaction, id);
    }
  }
  auto selected = std::unordered_set<NodeId>(m_nodes.begin(), m_nodes.end());
  auto targets = std::vector<NodeId>();
  auto add = [&] (const NodeId& id) {
    if(std::find(targets.begin(), targets.end(), id) == targets.end()) {
      targets.push_back(id);
    }
  };
  for(auto& id : get_instances(document, m_nodes)) {
    auto& role = *get_instance_role(document.get(id));
    if(role.m_component == m_component) {
      m_selection.push_back(id);
    } else if(role.m_is_main && !is_inside_instance(document, id)) {
      for(auto& instance : find_instances(document, role.m_component)) {
        if(is_on_canvas_tree(document, instance) &&
            !is_inside_instance(document, instance) &&
            !is_in_repeat_grid(document, instance)) {
          add(instance);
        }
      }
      add(id);
    } else {
      add(id);
    }
  }
  for(auto& id : targets) {
    if(!document.find(id)) {
      continue;
    }
    auto swapped =
      swap_instance(document, transaction, id, m_component, m_measurer);
    if(selected.contains(id)) {
      m_selection.push_back(swapped);
    }
  }
}

std::optional<std::vector<NodeId>> SwapComponentCommand::get_selection() const {
  return m_selection;
}

InsertInstanceCommand::InsertInstanceCommand(const ComponentId& component,
  const NodeId& parent, const Matrix& transform, TextMeasurer measurer) noexcept
  : m_component(component),
    m_parent(parent),
    m_transform(transform),
    m_measurer(std::move(measurer)) {}

const NodeId& InsertInstanceCommand::get_instance() const {
  return m_instance;
}

std::string InsertInstanceCommand::get_label() const {
  return "Add Component";
}

void InsertInstanceCommand::apply(
    const Document& document, Transaction& transaction) {
  auto count = document.get_children(m_parent).size();
  m_instance = insert_instance(document, transaction, m_component, m_parent,
    count, m_transform, m_measurer);
}

std::optional<std::vector<NodeId>>
    InsertInstanceCommand::get_selection() const {
  return std::vector{m_instance};
}

RestoreMainComponentCommand::RestoreMainComponentCommand(
  const ComponentId& component, const Matrix& transform,
  TextMeasurer measurer) noexcept
  : RestoreMainComponentCommand(
      component, transform, StateId(), std::move(measurer)) {}

RestoreMainComponentCommand::RestoreMainComponentCommand(
  const ComponentId& component, const Matrix& transform,
  const StateId& state, TextMeasurer measurer) noexcept
  : m_component(component),
    m_transform(transform),
    m_state(state),
    m_measurer(std::move(measurer)) {}

const NodeId& RestoreMainComponentCommand::get_main() const {
  return m_main;
}

std::string RestoreMainComponentCommand::get_label() const {
  return "Edit Main Component";
}

void RestoreMainComponentCommand::apply(
    const Document& document, Transaction& transaction) {
  check_editable(document, m_component);
  if(!find_main_component(document, m_component).is_nil()) {
    throw std::invalid_argument("The component has a main component.");
  }
  m_main = insert_instance(document, transaction, m_component, NodeId(),
    document.get_canvas().size(), m_transform, m_measurer);
  auto group = *document.get(m_main).get_group();
  group.m_component_instance->m_is_main = true;
  transaction.replace_payload(m_main, std::move(group));
  if(!m_state.is_nil()) {
    SetInstanceStateCommand(std::vector{m_main}, m_state).apply(
      document, transaction);
  }
}

std::optional<std::vector<NodeId>>
    RestoreMainComponentCommand::get_selection() const {
  return std::vector{m_main};
}

MakeEditableCommand::MakeEditableCommand(
  std::vector<NodeId> nodes, std::string label) noexcept
  : m_nodes(std::move(nodes)),
    m_label(std::move(label)) {}

std::string MakeEditableCommand::get_label() const {
  return m_label;
}

void MakeEditableCommand::apply(
    const Document& document, Transaction& transaction) {
  materialize_references(document, transaction, m_nodes);
}

AddStateCommand::AddStateCommand(const ComponentId& component,
  std::string name, StateKind kind) noexcept
  : m_component(component),
    m_name(std::move(name)),
    m_kind(kind) {}

const StateId& AddStateCommand::get_state() const {
  return m_state;
}

std::string AddStateCommand::get_label() const {
  return "Add State";
}

void AddStateCommand::apply(
    const Document& document, Transaction& transaction) {
  check_editable(document, m_component);
  auto component = get_component(document, m_component);
  auto main = find_main_component(document, m_component);
  auto shown = std::optional<ComponentState>();
  if(!main.is_nil()) {
    if(auto current = find_state(
        component, get_instance_role(document.get(main))->m_state);
        current && document.find(current->m_tree)) {
      shown = *current;
    }
  }
  auto source = shown ? shown->m_tree : component.m_master;
  auto mapping = std::unordered_map<NodeId, NodeId>();
  auto tree = clone_tree(document, transaction, source, mapping);
  auto header = document.get(tree).m_header;
  header.m_name = m_name;
  header.m_has_custom_name = true;
  header.m_opaque = OpaqueData();
  transaction.replace_header(std::move(header));
  auto state = ComponentState();
  state.m_id = tree;
  state.m_name = m_name;
  state.m_tree = tree;
  state.m_size = shown ? shown->m_size : component.m_size;
  if(shown) {
    state.m_overflow = shown->m_overflow;
  }
  for(auto& entry : mapping) {
    if(entry.first == source) {
      continue;
    }
    if(!shown) {
      state.m_sync_map.emplace(entry.second, entry.first);
    } else if(auto master = shown->m_sync_map.find(entry.first);
        master != shown->m_sync_map.end()) {
      state.m_sync_map.emplace(entry.second, master->second);
    }
  }
  if(shown) {
    state.m_overrides = remap_overrides(shown->m_overrides, mapping);
  }
  for(auto& entry : mapping) {
    drop_inherited_overrides(
      document, transaction, entry.second, state.m_overrides);
  }
  if(component.m_default_state.is_nil()) {
    component.m_default_state = component.m_id;
  }
  component.m_states.push_back(state);
  transaction.replace_component(component);
  m_state = state.m_id;
  add_state_interactions(transaction, component, state, m_kind);
  if(!main.is_nil()) {
    rebuild(document, transaction, main, m_state, false);
  }
}

RemoveStateCommand::RemoveStateCommand(
  const ComponentId& component, const StateId& state) noexcept
  : m_component(component),
    m_state(state) {}

std::string RemoveStateCommand::get_label() const {
  return "Delete State";
}

void RemoveStateCommand::apply(
    const Document& document, Transaction& transaction) {
  check_editable(document, m_component);
  auto component = get_component(document, m_component);
  auto state = find_state(component, m_state);
  if(!state) {
    throw std::invalid_argument("Unknown state.");
  }
  auto tree = state->m_tree;
  for(auto& id : find_instances(document, m_component)) {
    if(get_instance_role(document.get(id))->m_state == m_state &&
        !restore_state(document, transaction, id, StateId())) {
      rebuild(document, transaction, id, StateId(), true);
    }
    auto group = *document.get(id).get_group();
    auto& owned = group.m_component_instance->m_states;
    auto trees = std::vector<NodeId>();
    for(auto& candidate : owned) {
      if(candidate.m_id == m_state) {
        trees.push_back(candidate.m_tree);
      }
    }
    if(trees.empty()) {
      continue;
    }
    std::erase_if(owned, [&] (const auto& candidate) {
      return candidate.m_id == m_state;
    });
    transaction.replace_payload(id, std::move(group));
    for(auto& owned_tree : trees) {
      if(document.find(owned_tree)) {
        transaction.remove(owned_tree);
      }
    }
  }
  auto interactions = document.get_prototype().m_interactions;
  for(auto& interaction : interactions) {
    if(auto transition = std::get_if<StateTransition>(&interaction.m_action);
        transition && transition->m_state == m_state) {
      transaction.remove_interaction(interaction.m_id);
    }
  }
  std::erase_if(component.m_states, [&] (const auto& candidate) {
    return candidate.m_id == m_state;
  });
  if(component.m_states.empty()) {
    component.m_default_state = StateId();
  }
  transaction.replace_component(std::move(component));
  if(document.find(tree)) {
    transaction.remove(tree);
  }
}

RenameStateCommand::RenameStateCommand(const ComponentId& component,
  const StateId& state, std::string name) noexcept
  : m_component(component),
    m_state(state),
    m_name(std::move(name)) {}

std::string RenameStateCommand::get_label() const {
  return "Rename Component State";
}

void RenameStateCommand::apply(
    const Document& document, Transaction& transaction) {
  check_editable(document, m_component);
  auto component = get_component(document, m_component);
  auto is_found = false;
  for(auto& state : component.m_states) {
    if(state.m_id != m_state) {
      continue;
    }
    is_found = true;
    if(state.m_name == m_name) {
      return;
    }
    state.m_name = m_name;
    if(auto tree = document.find(state.m_tree)) {
      auto header = tree->m_header;
      header.m_name = m_name;
      transaction.replace_header(std::move(header));
    }
  }
  if(!is_found) {
    throw std::invalid_argument("Unknown state.");
  }
  transaction.replace_component(std::move(component));
}

bool RenameStateCommand::merge(const Command& command) {
  auto rename = dynamic_cast<const RenameStateCommand*>(&command);
  if(!rename || rename->m_component != m_component ||
      rename->m_state != m_state) {
    return false;
  }
  m_name = rename->m_name;
  return true;
}

ReorderStateCommand::ReorderStateCommand(const ComponentId& component,
  const StateId& state, std::size_t index) noexcept
  : m_component(component),
    m_state(state),
    m_index(index) {}

std::string ReorderStateCommand::get_label() const {
  return "Reorder Component State";
}

void ReorderStateCommand::apply(
    const Document& document, Transaction& transaction) {
  check_editable(document, m_component);
  auto component = get_component(document, m_component);
  auto& states = component.m_states;
  auto state = std::ranges::find(states, m_state, &ComponentState::m_id);
  if(state == states.end()) {
    throw std::invalid_argument("Unknown state.");
  }
  auto target = states.begin() + std::min(m_index, states.size() - 1);
  if(state == target) {
    return;
  } else if(state < target) {
    std::rotate(state, state + 1, target + 1);
  } else {
    std::rotate(target, state, state + 1);
  }
  transaction.replace_component(std::move(component));
}

RenameComponentCommand::RenameComponentCommand(
  const ComponentId& component, std::string name) noexcept
  : m_component(component),
    m_name(std::move(name)) {}

std::string RenameComponentCommand::get_label() const {
  return "Rename Component";
}

void RenameComponentCommand::apply(
    const Document& document, Transaction& transaction) {
  check_editable(document, m_component);
  if(get_component(document, m_component).m_name == m_name) {
    return;
  }
  rename_component(document, transaction, m_component, m_name);
}

bool RenameComponentCommand::merge(const Command& command) {
  auto rename = dynamic_cast<const RenameComponentCommand*>(&command);
  if(!rename || rename->m_component != m_component) {
    return false;
  }
  m_name = rename->m_name;
  return true;
}

UnlinkComponentCommand::UnlinkComponentCommand(
  std::vector<NodeId> nodes) noexcept
  : m_nodes(std::move(nodes)) {}

std::string UnlinkComponentCommand::get_label() const {
  if(m_nodes.size() > 1) {
    return "Unlink Components";
  }
  return "Unlink Component";
}

void UnlinkComponentCommand::apply(
    const Document& document, Transaction& transaction) {
  m_selection.clear();
  auto instances = get_instances(document, m_nodes);
  if(instances.empty()) {
    throw std::invalid_argument("There is no component instance to unlink.");
  }
  for(auto& id : instances) {
    materialize_ancestors(document, transaction, id);
    materialize_references(document, transaction, std::vector{id});
    auto node = document.get(id);
    auto nodes = std::vector<NodeId>();
    collect(document, id, nodes);
    auto subtree = std::unordered_set<NodeId>(nodes.begin(), nodes.end());
    auto interactions = std::vector<Interaction>();
    for(auto& interaction : document.get_prototype().m_interactions) {
      if(subtree.contains(interaction.m_owner)) {
        interactions.push_back(interaction);
      }
    }
    auto spacing = std::optional<double>();
    if(auto parent = document.find(node.m_parent)) {
      if(auto group = parent->get_group(); group && group->m_stack) {
        if(auto entry = group->m_stack->m_spacing.find(id);
            entry != group->m_stack->m_spacing.end()) {
          spacing = entry->second;
        }
      }
    }
    auto mapping = std::unordered_map<NodeId, NodeId>();
    auto copy = clone_subtree(document, transaction, id, node.m_parent,
      get_index(document, id), mapping);
    transaction.remove(id);
    for(auto& entry : mapping) {
      auto& copied = document.get(entry.second);
      if(!get_instance_role(copied)) {
        continue;
      }
      auto header = copied.m_header;
      header.m_opaque = OpaqueData();
      transaction.replace_header(std::move(header));
      auto group = *document.get(entry.second).get_group();
      group.m_component_instance = std::nullopt;
      transaction.replace_payload(entry.second, std::move(group));
    }
    if(spacing) {
      auto group = *document.get(node.m_parent).get_group();
      group.m_stack->m_spacing.erase(id);
      group.m_stack->m_spacing.emplace(copy, *spacing);
      transaction.replace_payload(node.m_parent, std::move(group));
    }
    for(auto& interaction : interactions) {
      interaction.m_id = InteractionId();
      interaction.m_owner = mapping.at(interaction.m_owner);
      transaction.add_interaction(std::move(interaction));
    }
    m_selection.push_back(copy);
  }
}

std::optional<std::vector<NodeId>>
    UnlinkComponentCommand::get_selection() const {
  return m_selection;
}

void Rellu::rename_component(const Document& document,
    Transaction& transaction, const ComponentId& component,
    const std::string& name) {
  auto definition = get_component(document, component);
  definition.m_name = name;
  auto master = definition.m_master;
  transaction.replace_component(std::move(definition));
  if(auto node = document.find(master)) {
    auto header = node->m_header;
    header.m_name = name;
    header.m_has_custom_name = true;
    if(header != node->m_header) {
      transaction.replace_header(std::move(header));
    }
  }
  for(auto& id : find_instances(document, component)) {
    inherit_name(document, transaction, id, name);
  }
}

bool Rellu::rename_instance(const Document& document,
    Transaction& transaction, const NodeId& id, std::string_view name) {
  auto role = find_rendered_role(document, id);
  if(!role) {
    return false;
  }
  auto entered = get_entered_name(name);
  auto rendered = find_rendered_header(document, id);
  if(entered.empty() || !rendered) {
    return true;
  }
  auto component = role->m_component;
  if(role->m_is_main && !is_linked(document, component)) {
    auto is_new_name = rendered->m_name != entered;
    file_asset(document, transaction,
      get_component(document, component).m_master, get_group_names(name));
    if(!is_new_name) {
      return true;
    }
    if(get_component(document, component).m_name != entered) {
      rename_component(document, transaction, component, entered);
    }
    take_name(document, transaction, id, entered);
    return true;
  }
  if(rendered->m_name == entered) {
    return true;
  }
  edit_rendered_header(document, transaction, id,
    [&] (const auto&, auto& header) {
      header.m_name = entered;
      header.m_has_custom_name = true;
    });
  if(auto node = document.find(id)) {
    if(auto group = node->get_group(); group && group->m_component_instance &&
        group->m_component_instance->m_is_name_inherited) {
      auto payload = *group;
      payload.m_component_instance->m_is_name_inherited = false;
      transaction.replace_payload(id, std::move(payload));
    }
  }
  return true;
}

namespace {
  using Replacements = std::unordered_map<NodeId, NodeId>;
  using SyncMaps = std::unordered_map<NodeId, SyncMap>;

  bool is_container(const Node& node) {
    if(node.get_group()) {
      return true;
    }
    auto shape = node.get_shape();
    return shape && std::holds_alternative<CompoundShape>(shape->m_geometry);
  }

  void collect_instances(const Document& document, const NodeId& id,
      const ComponentId& component, std::vector<NodeId>& instances) {
    auto node = document.find(id);
    if(!node) {
      return;
    }
    if(auto role = get_instance_role(*node);
        role && role->m_component == component) {
      instances.push_back(id);
    }
    for(auto& child : node->m_children) {
      collect_instances(document, child, component, instances);
    }
  }

  std::vector<NodeId> list_instances(
      const Document& document, const ComponentId& component) {
    auto instances = std::vector<NodeId>();
    for(auto& id : document.get_canvas()) {
      collect_instances(document, id, component, instances);
    }
    auto roots = std::vector<NodeId>();
    document.get_nodes().for_each([&] (const Node& node) {
      if(node.m_parent.is_nil() && !document.is_on_canvas(node.get_id())) {
        roots.push_back(node.get_id());
      }
    });
    std::sort(roots.begin(), roots.end());
    for(auto& id : roots) {
      collect_instances(document, id, component, instances);
    }
    return instances;
  }

  SyncMaps collect_state_maps(const Document& document) {
    auto maps = SyncMaps();
    for(auto& entry : document.get_resources().m_components) {
      for(auto& state : entry.second.m_states) {
        maps.emplace(state.m_tree, state.m_sync_map);
      }
    }
    document.get_nodes().for_each([&] (const Node& node) {
      if(auto role = get_instance_role(node)) {
        for(auto& state : role->m_states) {
          maps.emplace(state.m_tree, state.m_sync_map);
        }
      }
    });
    return maps;
  }

  NodeId find_sync_source(
      const Document& document, const SyncMaps& maps, const NodeId& id) {
    auto root = id;
    for(auto current = document.get(id).m_parent; !current.is_nil();
        current = document.get(current).m_parent) {
      if(auto role = get_instance_role(document.get(current))) {
        if(auto entry = role->m_sync_map.find(id);
            entry != role->m_sync_map.end()) {
          return entry->second;
        }
        return NodeId();
      }
      root = current;
    }
    if(auto map = maps.find(root); map != maps.end()) {
      if(auto entry = map->second.find(id); entry != map->second.end()) {
        return entry->second;
      }
    }
    return NodeId();
  }

  NodeId find_grid(const Document& document, const NodeId& id) {
    auto grid = NodeId();
    for(auto current = document.get(id).m_parent; !current.is_nil();
        current = document.get(current).m_parent) {
      auto& node = document.get(current);
      if(get_instance_role(node)) {
        break;
      }
      if(auto group = node.get_group(); group && group->m_repeat_grid) {
        grid = current;
      }
    }
    return grid;
  }

  void move_spacing(const Document& document, Transaction& transaction,
      const NodeId& parent, const NodeId& from, const NodeId& to) {
    auto node = parent.is_nil() ? nullptr : document.find(parent);
    auto group = node ? node->get_group() : nullptr;
    if(!group || !group->m_stack || !group->m_stack->m_spacing.contains(from)) {
      return;
    }
    auto payload = *group;
    auto margin = payload.m_stack->m_spacing.at(from);
    payload.m_stack->m_spacing.erase(from);
    payload.m_stack->m_spacing.emplace(to, margin);
    transaction.replace_payload(parent, std::move(payload));
  }

  void clear_custom_constraints(
      const Document& document, Transaction& transaction, const NodeId& id) {
    if(document.get(id).m_header.m_constraints.m_is_custom) {
      auto header = document.get(id).m_header;
      header.m_constraints.m_is_custom = false;
      transaction.replace_header(std::move(header));
    }
    if(get_instance_role(document.get(id))) {
      return;
    }
    auto children = document.get(id).m_children;
    for(auto& child : children) {
      clear_custom_constraints(document, transaction, child);
    }
  }

  NodeId convert_instance(const Document& document, Transaction& transaction,
      const NodeId& id, std::unordered_set<NodeId>& removed) {
    auto role = *get_instance_role(document.get(id));
    for(auto& state : role.m_states) {
      if(document.find(state.m_tree)) {
        auto nodes = std::vector<NodeId>();
        collect(document, state.m_tree, nodes);
        removed.insert(nodes.begin(), nodes.end());
        transaction.remove(state.m_tree);
      }
    }
    materialize_references(document, transaction, std::vector{id});
    auto node = document.get(id);
    auto& old = node.m_header;
    auto group = *node.get_group();
    group.m_component_instance = std::nullopt;
    transaction.replace_payload(id, std::move(group));
    for(auto& child : node.m_children) {
      clear_custom_constraints(document, transaction, child);
    }
    if(node.m_children.size() == 1 &&
        is_container(document.get(node.m_children.front()))) {
      auto child = node.m_children.front();
      auto header = document.get(child).m_header;
      header.m_transform = old.m_transform * header.m_transform;
      header.m_opacity *= old.m_opacity;
      header.m_is_locked = old.m_is_locked;
      header.m_is_visible = old.m_is_visible;
      if(old.m_has_custom_name && !header.m_has_custom_name) {
        header.m_name = old.m_name;
        header.m_has_custom_name = true;
      }
      transaction.move(child, node.m_parent, get_index(document, id));
      transaction.replace_header(std::move(header));
      for(auto interaction : document.get_prototype().m_interactions) {
        if(interaction.m_owner == id) {
          interaction.m_owner = child;
          transaction.replace_interaction(std::move(interaction));
        }
      }
      move_spacing(document, transaction, node.m_parent, id, child);
      transaction.remove(id);
      removed.insert(id);
      return child;
    }
    auto header = NodeHeader();
    header.m_id = generate_node_id();
    header.m_transform = old.m_transform;
    header.m_transform_3d = old.m_transform_3d;
    header.m_opacity = old.m_opacity;
    header.m_is_visible = old.m_is_visible;
    header.m_is_locked = old.m_is_locked;
    if(old.m_has_custom_name) {
      header.m_name = old.m_name;
      header.m_has_custom_name = true;
    } else {
      header.m_name = make_node_name(document, get_prefix("Group"));
    }
    auto payload = *document.get(id).get_group();
    auto replacement = transaction.insert(node.m_parent,
      get_index(document, id), std::move(header), std::move(payload));
    for(auto i = std::size_t(0); i != node.m_children.size(); ++i) {
      transaction.move(node.m_children[i], replacement, i);
    }
    for(auto interaction : document.get_prototype().m_interactions) {
      if(interaction.m_owner == id) {
        interaction.m_owner = replacement;
        transaction.replace_interaction(std::move(interaction));
      }
    }
    move_spacing(document, transaction, node.m_parent, id, replacement);
    transaction.remove(id);
    removed.insert(id);
    return replacement;
  }

  NodeId remap(const Replacements& replacements, const NodeId& id) {
    if(auto replacement = replacements.find(id);
        replacement != replacements.end()) {
      return replacement->second;
    }
    return id;
  }

  template<typename V>
  std::map<NodeId, V> remap_map(const Replacements& replacements,
      const std::map<NodeId, V>& map) {
    auto remapped = std::map<NodeId, V>();
    for(auto& entry : map) {
      remapped.insert_or_assign(remap(replacements, entry.first), entry.second);
    }
    return remapped;
  }

  bool clean(SyncMap& sync_map, const Replacements& replacements,
      const std::unordered_set<NodeId>& removed) {
    auto cleaned = SyncMap();
    for(auto& entry : sync_map) {
      auto key = remap(replacements, entry.first);
      auto value = remap(replacements, entry.second);
      if(!removed.contains(key) && !removed.contains(value)) {
        cleaned.insert_or_assign(key, value);
      }
    }
    if(cleaned == sync_map) {
      return false;
    }
    sync_map = std::move(cleaned);
    return true;
  }

  bool clean(Overrides& overrides, const Replacements& replacements,
      const std::unordered_set<NodeId>& removed,
      const std::unordered_set<NodeId>& cleared) {
    auto before = overrides;
    auto is_removed = [&] (const NodeId& id) {
      return removed.contains(id);
    };
    for(auto ids : {&overrides.m_added, &overrides.m_removed}) {
      for(auto& id : *ids) {
        id = remap(replacements, id);
      }
      std::erase_if(*ids, is_removed);
    }
    auto reordered = std::map<NodeId, NodeId>();
    for(auto& entry : overrides.m_reordered) {
      reordered.insert_or_assign(remap(replacements, entry.first),
        remap(replacements, entry.second));
    }
    overrides.m_reordered = std::move(reordered);
    std::erase_if(overrides.m_reordered, [&] (const auto& entry) {
      return is_removed(entry.first) || is_removed(entry.second);
    });
    std::erase_if(overrides.m_properties, [&] (const auto& entry) {
      return cleared.contains(entry.first);
    });
    overrides.m_properties = remap_map(replacements, overrides.m_properties);
    std::erase_if(overrides.m_properties, [&] (const auto& entry) {
      return is_removed(entry.first);
    });
    auto owners = std::map<NodeId, NodeId>();
    for(auto& entry : overrides.m_owners) {
      owners.insert_or_assign(remap(replacements, entry.first),
        remap(replacements, entry.second));
    }
    overrides.m_owners = std::move(owners);
    std::erase_if(overrides.m_owners, [&] (const auto& entry) {
      return is_removed(entry.first) || is_removed(entry.second);
    });
    return !(overrides == before);
  }

  bool is_in_linked_tree(const Document& document, const NodeId& id) {
    auto& components = document.get_resources().m_components;
    auto root = id;
    for(auto current = document.get(id).m_parent; !current.is_nil();
        current = document.get(current).m_parent) {
      if(auto role = get_instance_role(document.get(current));
          role && is_linked(document, role->m_component)) {
        return true;
      }
      root = current;
    }
    for(auto& entry : components) {
      if(!entry.second.m_link) {
        continue;
      }
      if(entry.second.m_master == root) {
        return true;
      }
      for(auto& state : entry.second.m_states) {
        if(state.m_tree == root) {
          return true;
        }
      }
    }
    return false;
  }
}

bool Rellu::can_delete_component(
    const Document& document, const ComponentId& component) {
  auto& components = document.get_resources().m_components;
  if(!components.contains(component) || is_linked(document, component)) {
    return false;
  }
  for(auto& id : find_instances(document, component)) {
    if(is_in_linked_tree(document, id)) {
      return false;
    }
  }
  return true;
}

void Rellu::delete_component(const Document& document,
    Transaction& transaction, const ComponentId& component,
    std::unordered_map<NodeId, NodeId>* out) {
  auto definition = get_component(document, component);
  auto instances = list_instances(document, component);
  auto members = std::unordered_set<NodeId>(instances.begin(), instances.end());
  auto maps = collect_state_maps(document);
  auto roots = std::vector<NodeId>();
  auto copies = std::vector<std::pair<NodeId, NodeId>>();
  for(auto& id : instances) {
    auto source = find_sync_source(document, maps, id);
    if(!source.is_nil() && members.contains(source)) {
      copies.emplace_back(id, source);
    } else {
      roots.push_back(id);
    }
  }
  auto removed = std::unordered_set<NodeId>();
  auto cleared = std::unordered_set<NodeId>();
  auto replacements = Replacements();
  auto grids = std::unordered_map<NodeId, NodeId>();
  for(auto& id : roots) {
    if(!document.find(id)) {
      continue;
    }
    auto grid = find_grid(document, id);
    if(auto first = grids.find(grid);
        !grid.is_nil() && first != grids.end()) {
      auto parent = document.get(id).m_parent;
      auto index = get_index(document, id);
      auto nodes = std::vector<NodeId>();
      collect(document, id, nodes);
      removed.insert(nodes.begin(), nodes.end());
      transaction.remove(id);
      auto mapping = std::unordered_map<NodeId, NodeId>();
      auto copy =
        clone_subtree(document, transaction, first->second, parent, index,
          mapping);
      move_spacing(document, transaction, parent, id, copy);
      replacements.insert_or_assign(id, copy);
      continue;
    }
    auto replacement = convert_instance(document, transaction, id, removed);
    replacements.insert_or_assign(id, replacement);
    if(!grid.is_nil()) {
      grids.emplace(grid, replacement);
    }
  }
  for(auto& copy : copies) {
    auto node = document.find(copy.first);
    if(!node) {
      continue;
    }
    auto nodes = std::vector<NodeId>();
    collect(document, copy.first, nodes);
    removed.insert(nodes.begin() + 1, nodes.end());
    cleared.insert(copy.first);
    auto parent = node->m_parent;
    auto index = get_index(document, copy.first);
    transaction.remove(copy.first);
    auto header = NodeHeader();
    header.m_id = copy.first;
    transaction.insert(parent, index, std::move(header),
      Reference(copy.second));
  }
  auto states = std::unordered_set<StateId>();
  states.insert(definition.m_default_state);
  for(auto& state : definition.m_states) {
    states.insert(state.m_id);
  }
  for(auto& interaction :
      std::vector<Interaction>(document.get_prototype().m_interactions)) {
    if(auto transition = std::get_if<StateTransition>(&interaction.m_action);
        transition && states.contains(transition->m_state)) {
      transaction.remove_interaction(interaction.m_id);
    }
  }
  auto trees = std::vector<NodeId>({definition.m_master});
  for(auto& state : definition.m_states) {
    trees.push_back(state.m_tree);
  }
  for(auto& tree : trees) {
    if(document.find(tree)) {
      auto nodes = std::vector<NodeId>();
      collect(document, tree, nodes);
      removed.insert(nodes.begin(), nodes.end());
    }
  }
  auto groups = document.get_resources().m_asset_groups;
  auto element = to_string(definition.m_master);
  for(auto& group : groups) {
    std::erase(group.m_elements, element);
  }
  if(groups != document.get_resources().m_asset_groups) {
    transaction.set_asset_groups(std::move(groups));
  }
  transaction.remove_component(component);
  auto references = std::vector<std::pair<NodeId, Reference>>();
  auto roles = std::vector<NodeId>();
  document.get_nodes().for_each([&] (const Node& node) {
    if(auto reference = node.get_reference()) {
      if(auto replacement = replacements.find(reference->m_source);
          replacement != replacements.end() &&
            replacement->second != reference->m_source) {
        auto payload = *reference;
        payload.m_source = replacement->second;
        references.emplace_back(node.get_id(), payload);
      }
    } else if(get_instance_role(node)) {
      roles.push_back(node.get_id());
    }
  });
  for(auto& reference : references) {
    transaction.replace_payload(reference.first, reference.second);
  }
  for(auto& id : roles) {
    auto group = *document.get(id).get_group();
    auto& role = *group.m_component_instance;
    auto is_changed = clean(role.m_sync_map, replacements, removed);
    is_changed |= clean(role.m_overrides, replacements, removed, cleared);
    for(auto& state : role.m_states) {
      is_changed |= clean(state.m_sync_map, replacements, removed);
      is_changed |=
        clean(state.m_overrides, replacements, removed, cleared);
    }
    if(is_changed) {
      transaction.replace_payload(id, std::move(group));
    }
  }
  for(auto& entry :
      std::map<ComponentId, Component>(document.get_resources().m_components)) {
    auto other = entry.second;
    auto is_changed = false;
    for(auto& state : other.m_states) {
      is_changed |= clean(state.m_sync_map, replacements, removed);
      is_changed |=
        clean(state.m_overrides, replacements, removed, cleared);
    }
    if(is_changed) {
      transaction.replace_component(std::move(other));
    }
  }
  for(auto interaction :
      std::vector<Interaction>(document.get_prototype().m_interactions)) {
    auto is_changed = false;
    auto update = [&] (NodeId& id) {
      if(auto replacement = remap(replacements, id); replacement != id) {
        id = replacement;
        is_changed = true;
      }
    };
    update(interaction.m_owner);
    if(auto transition =
        std::get_if<ArtboardTransition>(&interaction.m_action)) {
      update(transition->m_destination);
    } else if(auto overlay = std::get_if<Overlay>(&interaction.m_action)) {
      update(overlay->m_destination);
    } else if(auto video = std::get_if<VideoPlayback>(&interaction.m_action)) {
      update(video->m_target);
    } else if(auto scroll =
        std::get_if<ScrollTransition>(&interaction.m_action)) {
      update(scroll->m_destination);
    }
    if(is_changed) {
      transaction.replace_interaction(std::move(interaction));
    }
  }
  if(out) {
    for(auto& entry : replacements) {
      out->insert_or_assign(entry.first, entry.second);
    }
  }
}

std::vector<NodeId> Rellu::remap_selection(const Document& document,
    const std::vector<NodeId>& selection,
    const std::unordered_map<NodeId, NodeId>& replacements) {
  auto remapped = std::vector<NodeId>();
  for(auto& id : selection) {
    auto current = id;
    for(auto depth = 0; depth != 256; ++depth) {
      auto replacement = replacements.find(current);
      if(replacement == replacements.end()) {
        break;
      }
      current = replacement->second;
    }
    if(document.find(current) && std::find(remapped.begin(),
        remapped.end(), current) == remapped.end()) {
      remapped.push_back(current);
    }
  }
  return remapped;
}

DeleteComponentsCommand::DeleteComponentsCommand(
  std::vector<ComponentId> components, std::vector<NodeId> selection) noexcept
  : m_components(std::move(components)),
    m_selection(std::move(selection)) {}

std::string DeleteComponentsCommand::get_label() const {
  return "Delete Components";
}

void DeleteComponentsCommand::apply(
    const Document& document, Transaction& transaction) {
  auto is_deleted = false;
  auto replacements = std::unordered_map<NodeId, NodeId>();
  for(auto& component : m_components) {
    if(can_delete_component(document, component)) {
      delete_component(document, transaction, component, &replacements);
      is_deleted = true;
    }
  }
  if(!is_deleted) {
    throw std::invalid_argument("No component can be deleted.");
  }
  m_remapped = remap_selection(document, m_selection, replacements);
}

bool DeleteComponentsCommand::is_selection_edit() const {
  return false;
}

std::optional<std::vector<NodeId>>
    DeleteComponentsCommand::get_selection() const {
  return m_remapped;
}

std::unique_ptr<Command> Rellu::make_unlink_component(
    const Document& document, const std::vector<NodeId>& targets) {
  auto nodes = get_top_level(document, targets);
  if(nodes.empty() || std::any_of(nodes.begin(), nodes.end(),
      [&] (const auto& id) {
        auto role = get_instance_role(document.get(id));
        return !role || !is_linked(document, role->m_component);
      })) {
    return nullptr;
  }
  return std::make_unique<UnlinkComponentCommand>(std::move(nodes));
}

std::unique_ptr<Command> Rellu::make_ungroup_component(
    const Document& document, const std::vector<NodeId>& targets,
    const TextMeasurer& measurer) {
  auto instances = get_ungroupable_instances(document, targets);
  if(instances.empty()) {
    return nullptr;
  }
  return std::make_unique<UngroupComponentCommand>(
    std::move(instances), measurer);
}

bool Rellu::has_instance_overrides(
    const Document& document, const NodeId& id) {
  auto node = document.find(id);
  auto role = node ? get_instance_role(*node) : nullptr;
  if(!role || role->m_is_main) {
    return false;
  }
  auto owner = find_sync_owner(document, id);
  return !owner.is_nil() && has_overrides(document, owner);
}

std::vector<StateId> Rellu::get_overridden_states(
    const Document& document, const NodeId& id) {
  auto states = std::vector<StateId>();
  auto node = document.find(id);
  auto role = node ? get_instance_role(*node) : nullptr;
  if(!role || role->m_is_main) {
    return states;
  }
  auto owner = find_sync_owner(document, id);
  auto& components = document.get_resources().m_components;
  auto component = components.find(role->m_component);
  if(owner.is_nil() || component == components.end()) {
    return states;
  }
  auto& source = *get_instance_role(document.get(owner));
  auto shown = get_shown_state(component->second, source);
  if(has_state_overrides(document, source.m_component, shown, owner,
      source.m_overrides, source.m_size)) {
    states.push_back(shown);
  }
  for(auto& state : source.m_states) {
    if(state.m_id != shown && document.find(state.m_tree) &&
        has_state_overrides(document, source.m_component, state.m_id,
          state.m_tree, state.m_overrides, state.m_size)) {
      states.push_back(state.m_id);
    }
  }
  return states;
}

void Rellu::add_component_commands(
    CommandRegistry& registry, TextMeasurer measurer) {
  registry.add("object.make_component", [=] (const auto& document,
      const auto& targets) -> std::unique_ptr<Command> {
    auto nodes = get_top_level(document, targets);
    if(nodes.empty() || nodes.size() == 1 &&
        get_instance_role(document.get(nodes.front())) ||
        std::any_of(nodes.begin(), nodes.end(), [&] (const auto& id) {
          return document.get(id).get_artboard() ||
            is_tree_root(document, id) || is_in_compound(document, id);
        })) {
      return nullptr;
    }
    return std::make_unique<MakeComponentCommand>(std::move(nodes), measurer);
  }, CommandScope::WHOLE_MAINS);
  registry.add("object.ungroup_component",
    [=] (const auto& document, const auto& targets) {
      return make_ungroup_component(document, targets, measurer);
    });
  registry.add("object.reset_main_state", [] (const auto& document,
      const auto& targets) -> std::unique_ptr<Command> {
    if(targets.size() != 1) {
      return nullptr;
    }
    auto instances = get_instances(document, targets);
    if(instances.size() != 1 ||
        !has_instance_overrides(document, instances.front())) {
      return nullptr;
    }
    return std::make_unique<ResetOverridesCommand>(std::move(instances));
  });
}

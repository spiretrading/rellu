#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/Detachment.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "Rellu/Model/Transaction.hpp"

using namespace Rellu;

namespace {
  constexpr auto MAXIMUM_LINKS = 64;

  using Mapping = std::unordered_map<NodeId, NodeId>;

  struct Stray {
    NodeId m_reference;
    NodeId m_instance;
    NodeId m_state;
  };

  struct OuterSource {
    NodeId m_instance;
    NodeId m_state;
    NodeId m_layer;
    NodeId m_source;
    bool m_is_separate;
  };

  struct InheritedState {
    NodeId m_instance;
    NodeId m_source;
    StateId m_state;
  };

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

  NodeId get_root(const Document& document, NodeId id) {
    while(!document.get(id).m_parent.is_nil()) {
      id = document.get(id).m_parent;
    }
    return id;
  }

  void collect_trees(const Document& document,
      std::vector<ComponentId> components, std::unordered_set<NodeId>& trees) {
    auto& resources = document.get_resources().m_components;
    auto added = std::unordered_set<ComponentId>();
    for(auto i = std::size_t(0); i != components.size(); ++i) {
      auto component = resources.find(components[i]);
      if(component == resources.end() ||
          !added.insert(component->first).second) {
        continue;
      }
      auto nested = std::vector<NodeId>({component->second.m_master});
      for(auto& state : component->second.m_states) {
        nested.push_back(state.m_tree);
      }
      while(!nested.empty()) {
        auto id = nested.back();
        nested.pop_back();
        auto node = document.find(id);
        if(!node || (node->m_parent.is_nil() && !trees.insert(id).second)) {
          continue;
        }
        if(auto group = node->get_group();
            group && group->m_component_instance) {
          components.push_back(group->m_component_instance->m_component);
          for(auto& state : group->m_component_instance->m_states) {
            nested.push_back(state.m_tree);
          }
        }
        nested.insert(
          nested.end(), node->m_children.begin(), node->m_children.end());
      }
    }
  }

  std::vector<Stray> find_strays(
      const Document& document, const std::vector<NodeId>& roots) {
    auto strays = std::vector<Stray>();
    auto components = std::vector<ComponentId>();
    auto trees = std::unordered_set<NodeId>();
    auto pending = std::vector<Stray>();
    for(auto& root : roots) {
      pending.push_back(Stray(root, NodeId(), NodeId()));
    }
    while(!pending.empty()) {
      auto entry = pending.back();
      pending.pop_back();
      auto node = document.find(entry.m_reference);
      if(!node) {
        continue;
      }
      if(node->get_reference()) {
        strays.push_back(entry);
      } else if(auto group = node->get_group();
          group && group->m_component_instance) {
        entry.m_instance = entry.m_reference;
        entry.m_state = NodeId();
        components.push_back(group->m_component_instance->m_component);
        for(auto& state : group->m_component_instance->m_states) {
          if(trees.insert(state.m_tree).second) {
            pending.push_back(
              Stray(state.m_tree, entry.m_instance, state.m_tree));
          }
        }
      }
      for(auto& child : node->m_children) {
        pending.push_back(Stray(child, entry.m_instance, entry.m_state));
      }
    }
    if(strays.empty()) {
      return strays;
    }
    collect_trees(document, std::move(components), trees);
    std::erase_if(strays, [&] (const auto& stray) {
      auto& source = document.get(stray.m_reference).get_reference()->m_source;
      return !document.find(source) ||
        trees.contains(get_root(document, source));
    });
    return strays;
  }

  const ComponentInstance* find_role(
      const Document& document, const NodeId& id) {
    if(id.is_nil()) {
      return nullptr;
    }
    auto group = document.get(id).get_group();
    return group && group->m_component_instance ?
      &*group->m_component_instance : nullptr;
  }

  bool is_separate(const Document& document, NodeId source,
      const std::unordered_set<NodeId>& trees) {
    for(auto i = 0; i != MAXIMUM_LINKS && document.find(source); ++i) {
      if(trees.contains(get_root(document, source))) {
        return false;
      }
      auto role = find_role(document,
        find_instance(document, document.get(source).m_parent));
      if(!role) {
        return true;
      }
      auto entry = role->m_sync_map.find(source);
      if(entry == role->m_sync_map.end()) {
        return true;
      }
      source = entry->second;
    }
    return true;
  }

  std::vector<OuterSource> find_outer_sources(
      const Document& document, const std::vector<NodeId>& roots) {
    auto components = std::vector<ComponentId>();
    auto trees = std::unordered_set<NodeId>();
    auto instances = std::vector<NodeId>();
    auto pending = roots;
    while(!pending.empty()) {
      auto id = pending.back();
      pending.pop_back();
      auto node = document.find(id);
      if(!node) {
        continue;
      }
      if(auto role = get_instance_role(*node)) {
        instances.push_back(id);
        components.push_back(role->m_component);
        for(auto& state : role->m_states) {
          if(trees.insert(state.m_tree).second) {
            pending.push_back(state.m_tree);
          }
        }
      }
      pending.insert(
        pending.end(), node->m_children.begin(), node->m_children.end());
    }
    collect_trees(document, std::move(components), trees);
    auto sources = std::vector<OuterSource>();
    for(auto& instance : instances) {
      auto add = [&] (const SyncMap& sync_map, const NodeId& state) {
        for(auto& entry : sync_map) {
          if(document.find(entry.second) &&
              !trees.contains(get_root(document, entry.second))) {
            sources.push_back(OuterSource(
              instance, state, entry.first, entry.second,
              is_separate(document, entry.second, trees)));
          }
        }
      };
      auto& role = *find_role(document, instance);
      add(role.m_sync_map, NodeId());
      for(auto& state : role.m_states) {
        add(state.m_sync_map, state.m_tree);
      }
    }
    return sources;
  }

  void separate_layers(const Document& document, Transaction& transaction,
      const std::vector<OuterSource>& sources) {
    auto instances = std::map<NodeId, std::vector<OuterSource>>();
    auto separated = std::unordered_set<NodeId>();
    for(auto& source : sources) {
      auto layer = document.find(source.m_layer);
      if(source.m_is_separate && layer && !layer->get_reference()) {
        separated.insert(source.m_layer);
        instances[source.m_instance].push_back(source);
      }
    }
    for(auto& entry : instances) {
      auto payload = *document.get(entry.first).get_group();
      auto& role = *payload.m_component_instance;
      auto separate = [&] (const NodeId& layer, auto& state) {
        state.m_sync_map.erase(layer);
        auto& added = state.m_overrides.m_added;
        if(!separated.contains(document.get(layer).m_parent) &&
            !std::ranges::contains(added, layer)) {
          added.push_back(layer);
        }
      };
      for(auto& source : entry.second) {
        if(source.m_state.is_nil()) {
          separate(source.m_layer, role);
        } else {
          for(auto& state : role.m_states) {
            if(state.m_tree == source.m_state) {
              separate(source.m_layer, state);
            }
          }
        }
      }
      transaction.replace_payload(entry.first, std::move(payload));
    }
  }

  void inherit(const Document& document, Transaction& transaction,
      const Stray& stray, const NodeId& source,
      const std::vector<NodeId>& children) {
    auto target = find_role(document, stray.m_instance);
    auto mirrors = SyncMap();
    auto properties = std::map<NodeId, std::vector<std::string>>();
    if(auto role = find_role(document,
        find_instance(document, document.get(source).m_parent))) {
      if(!target || role->m_component != target->m_component) {
        return;
      }
      mirrors = role->m_sync_map;
      properties = role->m_overrides.m_properties;
    } else {
      auto root = get_root(document, source);
      document.get_nodes().for_each([&] (const auto& node) {
        if(auto role = find_role(document, node.get_id())) {
          for(auto& state : role->m_states) {
            if(state.m_tree == root) {
              mirrors = state.m_sync_map;
              properties = state.m_overrides.m_properties;
            }
          }
        }
      });
    }
    if(!target) {
      return;
    }
    auto payload = *document.get(stray.m_instance).get_group();
    auto edit = [&] (auto& sync_map, auto& overrides) {
      auto& sources = document.get(source).m_children;
      for(auto i = std::size_t(0);
          i != children.size() && i != sources.size(); ++i) {
        if(auto entry = mirrors.find(sources[i]); entry != mirrors.end()) {
          sync_map.insert_or_assign(children[i], entry->second);
        }
      }
      if(auto entry = properties.find(source); entry != properties.end()) {
        auto& names = overrides.m_properties[stray.m_reference];
        for(auto& name : entry->second) {
          if(std::find(names.begin(), names.end(), name) == names.end()) {
            names.push_back(name);
          }
        }
      }
    };
    auto& instance = *payload.m_component_instance;
    if(stray.m_state.is_nil()) {
      edit(instance.m_sync_map, instance.m_overrides);
    } else {
      for(auto& state : instance.m_states) {
        if(state.m_tree == stray.m_state) {
          edit(state.m_sync_map, state.m_overrides);
        }
      }
    }
    transaction.replace_payload(stray.m_instance, std::move(payload));
  }

  void relink(const Document& document, Transaction& transaction,
      const NodeId& id, const Node& source) {
    auto reference = *document.get(id).get_reference();
    auto& linked = *source.get_reference();
    reference.m_source = linked.m_source;
    if(!reference.m_transform) {
      reference.m_transform = linked.m_transform;
    }
    auto children = std::vector<NodeId>();
    if(!reference.m_has_children && linked.m_has_children) {
      reference.m_has_children = true;
      children = source.m_children;
    }
    transaction.replace_payload(id, std::move(reference));
    for(auto& child : children) {
      transaction.append(id, NodeHeader(), Reference(child));
    }
  }

  StateId get_shown_state(
      const Component& component, const ComponentInstance& role) {
    return role.m_state.is_nil() ? component.m_default_state : role.m_state;
  }

  bool is_changed(const Overrides& overrides, const NodeId& root) {
    return !overrides.m_added.empty() || !overrides.m_removed.empty() ||
      !overrides.m_reordered.empty() ||
      std::ranges::any_of(overrides.m_properties, [&] (const auto& entry) {
        return entry.first != root;
      });
  }

  void add_inherited_states(const Document& document,
      Transaction& transaction, const std::vector<InheritedState>& states) {
    for(auto& inherited : states) {
      auto source = Node(document.get(inherited.m_source));
      auto& role = *get_instance_role(source);
      auto stored = std::ranges::find(
        role.m_states, inherited.m_state, &ComponentState::m_id);
      auto state = ComponentState();
      if(stored != role.m_states.end()) {
        state = *stored;
      } else {
        state.m_id = inherited.m_state;
        state.m_name = source.m_header.m_name;
        state.m_tree = inherited.m_source;
        state.m_sync_map = role.m_sync_map;
        state.m_overrides = role.m_overrides;
        state.m_size = role.m_size;
        state.m_overflow = role.m_overflow;
      }
      auto mapping = Mapping();
      auto tree = clone_tree(document, transaction, state.m_tree, mapping);
      remap(state.m_tree, mapping);
      remap(state.m_sync_map, mapping);
      remap(state.m_overrides, mapping);
      auto header = document.get(tree).m_header;
      header.m_transform =
        document.get(inherited.m_instance).m_header.m_transform;
      transaction.replace_header(std::move(header));
      auto group = *document.get(tree).get_group();
      group.m_component_instance = std::nullopt;
      transaction.replace_payload(tree, std::move(group));
      auto instance = *document.get(inherited.m_instance).get_group();
      instance.m_component_instance->m_states.push_back(std::move(state));
      transaction.replace_payload(inherited.m_instance, std::move(instance));
    }
  }

  std::vector<InheritedState> find_inherited_states(
      const Document& document, const std::vector<NodeId>& roots) {
    auto& components = document.get_resources().m_components;
    auto inherited = std::vector<InheritedState>();
    auto finder = std::optional<SourceFinder>();
    for(auto& root : roots) {
      auto hosts = std::vector<NodeId>();
      auto host = find_instance(document, document.get(root).m_parent);
      while(!host.is_nil() && !find_role(document, host)->m_is_main) {
        hosts.push_back(host);
        host = find_instance(document, document.get(host).m_parent);
      }
      if(hosts.empty()) {
        continue;
      }
      auto instances = std::vector<NodeId>();
      auto states = std::unordered_map<NodeId, std::vector<StateId>>();
      auto pending = std::vector<NodeId>({root});
      while(!pending.empty()) {
        auto id = pending.back();
        pending.pop_back();
        if(auto role = find_role(document, id);
            role && components.contains(role->m_component)) {
          instances.push_back(id);
          auto& held = states[id];
          held.push_back(
            get_shown_state(components.at(role->m_component), *role));
          for(auto& state : role->m_states) {
            held.push_back(state.m_id);
          }
        }
        auto& children = document.get(id).m_children;
        pending.insert(pending.end(), children.begin(), children.end());
      }
      if(instances.empty()) {
        continue;
      }
      if(!finder) {
        finder.emplace(document);
      }
      for(auto& host : hosts | std::views::reverse) {
        for(auto& entry : finder->find(host, instances)) {
          auto source = find_rendered_node(document, entry.second);
          auto role = source ? get_instance_role(*source) : nullptr;
          auto& component = find_role(document, entry.first)->m_component;
          if(!role || role->m_component != component) {
            continue;
          }
          auto& held = states.at(entry.first);
          auto add = [&] (const StateId& state, const Overrides& overrides,
              const NodeId& tree) {
            if(!std::ranges::contains(held, state) &&
                is_changed(overrides, tree)) {
              held.push_back(state);
              inherited.push_back(
                InheritedState(entry.first, source->get_id(), state));
            }
          };
          add(get_shown_state(components.at(component), *role),
            role->m_overrides, source->get_id());
          for(auto& state : role->m_states) {
            if(document.find(state.m_tree)) {
              add(state.m_id, state.m_overrides, state.m_tree);
            }
          }
        }
      }
    }
    return inherited;
  }

  void insert_tree(const Document& document, Transaction& transaction,
      const NodeId& root, std::unordered_set<NodeId>& inserted) {
    auto pending = std::vector<NodeId>({root});
    while(!pending.empty()) {
      auto id = pending.back();
      pending.pop_back();
      if(!inserted.insert(id).second) {
        continue;
      }
      auto& node = document.get(id);
      if(id != root) {
        transaction.append(node.m_parent, node.m_header, node.m_payload);
      } else if(document.is_on_canvas(id)) {
        transaction.append(NodeId(), node.m_header, node.m_payload);
      } else {
        transaction.insert_root(node.m_header, node.m_payload);
      }
      pending.insert(
        pending.end(), node.m_children.rbegin(), node.m_children.rend());
    }
  }

  void duplicate(const Document& document,
      const std::vector<NodeId>& roots,
      const std::vector<InheritedState>& inherited,
      const std::vector<OuterSource>& sources, Document& copy) {
    auto& resources = document.get_resources().m_components;
    auto components = std::unordered_set<ComponentId>();
    auto trees = std::vector<NodeId>();
    auto visited = std::unordered_set<NodeId>();
    auto pending = roots;
    for(auto& state : inherited) {
      pending.push_back(get_root(document, state.m_source));
    }
    for(auto& source : sources) {
      pending.push_back(get_root(document, source.m_source));
    }
    while(!pending.empty()) {
      auto id = pending.back();
      pending.pop_back();
      auto node = document.find(id);
      if(!node || !visited.insert(id).second) {
        continue;
      }
      if(auto reference = node->get_reference()) {
        if(document.find(reference->m_source)) {
          pending.push_back(get_root(document, reference->m_source));
        }
      } else if(auto group = node->get_group();
          group && group->m_component_instance) {
        auto& instance = *group->m_component_instance;
        if(auto component = resources.find(instance.m_component);
            component != resources.end()) {
          components.insert(component->first);
          pending.push_back(component->second.m_master);
          for(auto& state : component->second.m_states) {
            pending.push_back(state.m_tree);
          }
        }
        for(auto& state : instance.m_states) {
          pending.push_back(state.m_tree);
        }
      }
      if(node->m_parent.is_nil() && !document.is_on_canvas(id)) {
        trees.push_back(id);
      }
      pending.insert(
        pending.end(), node->m_children.begin(), node->m_children.end());
    }
    auto transaction = Transaction(copy);
    for(auto& image : document.get_resources().m_images) {
      transaction.add_image(image.second);
    }
    auto collected = std::unordered_set<NodeId>();
    for(auto& tree : trees) {
      insert_tree(document, transaction, tree, collected);
    }
    for(auto& component : components) {
      transaction.add_component(resources.at(component));
    }
    for(auto& root : roots) {
      auto tree = get_root(document, root);
      if(!collected.contains(tree)) {
        insert_tree(document, transaction, tree, collected);
      }
    }
    for(auto& interaction : document.get_prototype().m_interactions) {
      if(collected.contains(interaction.m_owner)) {
        transaction.add_interaction(interaction);
      }
    }
    transaction.commit();
  }
}

void Rellu::duplicate_layers(const Document& document,
    const std::vector<NodeId>& roots, Document& copy) {
  duplicate(document, roots, {}, {}, copy);
}

std::unique_ptr<Document> Rellu::detach_layers(
    const Document& document, const std::vector<NodeId>& roots) {
  auto states = find_inherited_states(document, roots);
  auto sources = find_outer_sources(document, roots);
  if(states.empty() && find_strays(document, roots).empty() &&
      std::ranges::none_of(sources, &OuterSource::m_is_separate)) {
    return nullptr;
  }
  auto detached = std::make_unique<Document>();
  duplicate(document, roots, states, sources, *detached);
  auto transaction = Transaction(*detached);
  add_inherited_states(*detached, transaction, states);
  for(auto i = 0; i != MAXIMUM_LINKS; ++i) {
    auto strays = find_strays(*detached, roots);
    if(strays.empty()) {
      break;
    }
    for(auto& stray : strays) {
      auto node = detached->find(stray.m_reference);
      if(!node || !node->get_reference()) {
        continue;
      }
      auto id = node->get_reference()->m_source;
      auto source = detached->find(id);
      if(!source) {
        continue;
      } else if(!stray.m_instance.is_nil() && source->get_reference()) {
        relink(*detached, transaction, stray.m_reference, Node(*source));
      } else {
        auto children =
          materialize_reference(*detached, transaction, stray.m_reference);
        if(!stray.m_instance.is_nil()) {
          inherit(*detached, transaction, stray, id, children);
        }
      }
    }
  }
  separate_layers(*detached, transaction, sources);
  transaction.commit();
  return detached;
}

std::unordered_map<NodeId, ComponentInstance> Rellu::find_detached_roles(
    const Document& document, const NodeId& root) {
  auto roles = std::unordered_map<NodeId, ComponentInstance>();
  if(find_instance(document, document.get(root).m_parent).is_nil()) {
    return roles;
  }
  auto nearest = std::unordered_map<NodeId, NodeId>();
  auto outermost = std::unordered_map<NodeId, NodeId>();
  auto owners = std::unordered_map<NodeId, NodeId>();
  auto layers = std::unordered_map<NodeId, std::vector<NodeId>>();
  auto pending = std::vector<NodeId>({root});
  while(!pending.empty()) {
    auto id = pending.back();
    pending.pop_back();
    auto& node = document.get(id);
    auto owner = NodeId();
    if(auto parent = nearest.find(node.m_parent); parent != nearest.end()) {
      owner = parent->second;
    }
    if(!owner.is_nil()) {
      owners.emplace(id, owner);
      layers[outermost.at(owner)].push_back(id);
    }
    if(auto role = get_instance_role(node)) {
      roles.emplace(id, *role);
      nearest.emplace(id, id);
      outermost.emplace(id, owner.is_nil() ? id : outermost.at(owner));
      layers[outermost.at(id)];
    } else {
      nearest.emplace(id, owner);
    }
    pending.insert(
      pending.end(), node.m_children.rbegin(), node.m_children.rend());
  }
  for(auto& layer : layers) {
    auto& instance = layer.first;
    for(auto& source : find_sources(document, instance, layer.second)) {
      roles.at(owners.at(source.first)).m_sync_map.insert_or_assign(
        source.first, source.second);
    }
    auto ids = layer.second;
    ids.push_back(instance);
    for(auto& entry : find_overridden(document, instance, ids)) {
      auto add = [&] (const NodeId& role) {
        roles.at(role).m_overrides.m_properties.insert_or_assign(
          entry.first, entry.second);
      };
      add(instance);
      if(auto owner = owners.find(entry.first); owner != owners.end()) {
        add(owner->second);
      }
      if(roles.contains(entry.first)) {
        add(entry.first);
      }
    }
  }
  return roles;
}

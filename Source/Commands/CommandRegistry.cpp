#include <algorithm>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/Locks.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/StackCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"

using namespace Rellu;

namespace {
  constexpr auto LARGE_NUDGE = 10.0;

  bool is_tree_root(const Document& document, const NodeId& id) {
    return document.get(id).m_parent.is_nil() && !document.is_on_canvas(id);
  }

  std::vector<NodeId> get_movable(
      const Document& document, const std::vector<NodeId>& targets) {
    auto nodes = get_top_level(document, targets);
    std::erase_if(nodes, [&] (const auto& id) {
      return is_tree_root(document, id);
    });
    return nodes;
  }

  std::vector<NodeId> get_whole_mains(
      const Document& document, const std::vector<NodeId>& targets) {
    if(targets.size() < 2) {
      return targets;
    }
    auto for_each_main = [&] (const NodeId& id, auto action) {
      auto instance = find_instance(document, id);
      while(!instance.is_nil()) {
        auto& node = document.get(instance);
        if(get_instance_role(node)->m_is_main) {
          action(instance);
        }
        instance = find_instance(document, node.m_parent);
      }
    };
    auto counts = std::unordered_map<NodeId, std::size_t>();
    for(auto& id : targets) {
      for_each_main(id, [&] (const auto& main) { ++counts[main]; });
    }
    if(counts.empty()) {
      return targets;
    }
    auto visited = std::unordered_set<NodeId>();
    auto nodes = std::vector<NodeId>();
    for(auto& id : targets) {
      auto node = id;
      for_each_main(id, [&] (const auto& main) {
        if(counts[main] != targets.size()) {
          node = main;
        }
      });
      if(visited.insert(node).second) {
        nodes.push_back(node);
      }
    }
    return nodes;
  }

  std::vector<NodeId> get_distinct(
      const Document& document, const std::vector<NodeId>& targets) {
    auto visited = std::unordered_set<NodeId>();
    auto nodes = std::vector<NodeId>();
    for(auto& id : targets) {
      if(document.find(id) && visited.insert(id).second) {
        nodes.push_back(id);
      }
    }
    return nodes;
  }

  CommandFactory make_arrange_factory(Arrangement arrangement) {
    return [=] (const auto& document, const auto& targets) ->
        std::unique_ptr<Command> {
      auto nodes = get_movable(document, targets);
      if(nodes.empty()) {
        return nullptr;
      }
      auto stack = std::optional<Orientation>();
      if(auto parent = document.find(document.get(nodes.front()).m_parent)) {
        if(auto group = parent->get_group(); group && group->m_stack) {
          stack = group->m_stack->m_orientation;
        }
      }
      return std::make_unique<ArrangeCommand>(
        std::move(nodes), arrangement, stack);
    };
  }

  CommandFactory make_nudge_factory(Point delta) {
    return [=] (const auto& document, const auto& targets) ->
        std::unique_ptr<Command> {
      auto nodes = get_movable(document, targets);
      if(nodes.empty()) {
        return nullptr;
      }
      return make_nudge_command(std::move(nodes), delta);
    };
  }

  std::unique_ptr<Command> make_delete(
      const Document& document, const std::vector<NodeId>& targets) {
    auto nodes = get_movable(document, targets);
    if(nodes.empty()) {
      return nullptr;
    }
    return std::make_unique<DeleteCommand>(std::move(nodes), true);
  }

  std::unique_ptr<Command> make_duplicate(
      const Document& document, const std::vector<NodeId>& targets) {
    auto nodes = get_movable(document, targets);
    if(nodes.empty()) {
      return nullptr;
    }
    return std::make_unique<DuplicateCommand>(std::move(nodes));
  }

  CommandFactory make_group_factory(TextMeasurer measurer) {
    return [measurer = std::move(measurer)] (const auto& document,
        const auto& targets) -> std::unique_ptr<Command> {
      auto nodes = get_movable(document, targets);
      if(nodes.empty() || std::any_of(nodes.begin(), nodes.end(),
          [&] (const auto& id) { return document.get(id).get_artboard(); })) {
        return nullptr;
      }
      return std::make_unique<GroupCommand>(std::move(nodes), measurer);
    };
  }

  std::unique_ptr<Command> make_ungroup(const Document& document,
      const std::vector<NodeId>& targets, const TextMeasurer& measurer) {
    if(auto command =
        make_ungroup_grid_command(document, targets, measurer)) {
      return command;
    }
    if(auto command = make_unlink_component(document, targets)) {
      return command;
    }
    auto nodes = get_top_level(document, targets);
    auto ungroupable = std::count_if(nodes.begin(), nodes.end(),
      [&] (const auto& id) { return is_ungroupable(document, id); });
    if(ungroupable == 0) {
      return make_ungroup_component(document, nodes, measurer);
    }
    auto masks = std::count_if(nodes.begin(), nodes.end(),
      [&] (const auto& id) {
        auto node = find_rendered_node(document, id);
        auto group = node ? node->get_group() : nullptr;
        return group && group->m_mask && is_ungroupable(document, id);
      });
    if(masks == ungroupable) {
      return std::make_unique<UngroupCommand>(std::move(nodes),
        masks > 1 ? "Ungroup Masks" : "Ungroup Mask", measurer);
    }
    return std::make_unique<UngroupCommand>(
      std::move(nodes), "Ungroup", measurer);
  }

  std::unique_ptr<Command> make_lock_toggle(
      const Document& document, const std::vector<NodeId>& targets) {
    auto nodes = get_distinct(document, targets);
    std::erase_if(nodes, [&] (const auto& id) {
      return document.get(id).get_artboard();
    });
    if(nodes.empty()) {
      return nullptr;
    }
    auto is_locked = std::any_of(nodes.begin(), nodes.end(),
      [&] (const auto& id) {
        auto header = find_rendered_header(document, id);
        return header && !header->m_is_locked;
      });
    return std::make_unique<SetLockCommand>(std::move(nodes), is_locked);
  }

  std::unique_ptr<Command> make_visibility_toggle(
      const Document& document, const std::vector<NodeId>& targets) {
    auto nodes = get_distinct(document, targets);
    std::erase_if(nodes, [&] (const auto& id) {
      return document.get(id).get_artboard() ||
        is_inside_compound(document, id);
    });
    if(nodes.empty()) {
      return nullptr;
    }
    auto is_visible = std::none_of(nodes.begin(), nodes.end(),
      [&] (const auto& id) {
        auto header = find_rendered_header(document, id);
        return header && header->m_is_visible;
      });
    return std::make_unique<SetVisibilityCommand>(
      std::move(nodes), is_visible);
  }
}

void CommandRegistry::add(
    std::string name, CommandFactory factory, CommandScope scope) {
  if(m_factories.contains(name)) {
    throw std::invalid_argument("Duplicate command: " + name);
  }
  m_factories.emplace(
    std::move(name), std::pair(std::move(factory), scope));
}

bool CommandRegistry::contains(std::string_view name) const {
  return m_factories.find(name) != m_factories.end();
}

std::vector<std::string> CommandRegistry::get_names() const {
  auto names = std::vector<std::string>();
  names.reserve(m_factories.size());
  for(auto& entry : m_factories) {
    names.push_back(entry.first);
  }
  return names;
}

std::unique_ptr<Command> CommandRegistry::make(std::string_view name,
    const Document& document, const std::vector<NodeId>& targets) const {
  auto entry = m_factories.find(name);
  if(entry == m_factories.end()) {
    throw std::out_of_range("Unknown command: " + std::string(name));
  }
  auto& [factory, scope] = entry->second;
  if(scope == CommandScope::EDITABLE || scope == CommandScope::WHOLE_MAINS) {
    if(m_editable.m_document != &document ||
        m_editable.m_version != document.get_version() ||
        m_editable.m_targets != targets) {
      m_editable.m_document = &document;
      m_editable.m_version = document.get_version();
      m_editable.m_targets = targets;
      m_editable.m_nodes = get_editable(document, targets);
      m_editable.m_whole.reset();
    }
    if(scope == CommandScope::WHOLE_MAINS) {
      if(!m_editable.m_whole) {
        m_editable.m_whole = get_whole_mains(document, m_editable.m_nodes);
      }
      return factory(document, *m_editable.m_whole);
    }
    return factory(document, m_editable.m_nodes);
  } else if(scope == CommandScope::UNLOCKED_CONTAINERS) {
    auto nodes = targets;
    std::erase_if(nodes, [&] (const auto& id) {
      return !document.find(id) || has_locked_container(document, id);
    });
    return factory(document, nodes);
  }
  return factory(document, targets);
}

void Rellu::add_standard_commands(
    CommandRegistry& registry, TextMeasurer measurer) {
  registry.add("edit.delete", make_delete);
  registry.add("edit.duplicate", make_duplicate);
  registry.add("object.mask", [=] (const auto& document, const auto& targets) {
    return make_mask_command(document, targets, measurer);
  }, CommandScope::WHOLE_MAINS);
  registry.add("object.stack.make_background",
    [=] (const auto& document, const auto& targets) {
      return make_stack_background_command(document, targets, false, measurer);
    }, CommandScope::UNLOCKED_CONTAINERS);
  registry.add("object.stack.replace_background",
    [=] (const auto& document, const auto& targets) {
      return make_stack_background_command(document, targets, true, measurer);
    }, CommandScope::UNLOCKED_CONTAINERS);
  registry.add("object.group", make_group_factory(measurer),
    CommandScope::WHOLE_MAINS);
  registry.add("object.ungroup",
    [=] (const auto& document, const auto& targets) {
      return make_ungroup(document, targets, measurer);
    });
  registry.add("object.toggle_lock", make_lock_toggle,
    CommandScope::UNLOCKED_CONTAINERS);
  registry.add("object.toggle_visibility", make_visibility_toggle,
    CommandScope::ALL);
  registry.add("arrange.bring_to_front",
    make_arrange_factory(Arrangement::BRING_TO_FRONT));
  registry.add("arrange.bring_forward",
    make_arrange_factory(Arrangement::BRING_FORWARD));
  registry.add("arrange.send_backward",
    make_arrange_factory(Arrangement::SEND_BACKWARD));
  registry.add("arrange.send_to_back",
    make_arrange_factory(Arrangement::SEND_TO_BACK));
  registry.add("object.nudge_left", make_nudge_factory(Point(-1, 0)));
  registry.add("object.nudge_right", make_nudge_factory(Point(1, 0)));
  registry.add("object.nudge_up", make_nudge_factory(Point(0, -1)));
  registry.add("object.nudge_down", make_nudge_factory(Point(0, 1)));
  registry.add(
    "object.nudge_left_large", make_nudge_factory(Point(-LARGE_NUDGE, 0)));
  registry.add(
    "object.nudge_right_large", make_nudge_factory(Point(LARGE_NUDGE, 0)));
  registry.add(
    "object.nudge_up_large", make_nudge_factory(Point(0, -LARGE_NUDGE)));
  registry.add(
    "object.nudge_down_large", make_nudge_factory(Point(0, LARGE_NUDGE)));
}

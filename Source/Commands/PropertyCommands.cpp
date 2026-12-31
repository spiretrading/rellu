#include <algorithm>
#include <array>
#include <map>
#include <unordered_set>
#include <utility>
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"

using namespace Rellu;

namespace {
  constexpr auto PASS_THROUGH = -1;
  const auto BLEND_MODES = std::to_array({BlendMode::NORMAL,
    BlendMode::DARKEN, BlendMode::MULTIPLY, BlendMode::COLOR_BURN,
    BlendMode::LIGHTEN, BlendMode::SCREEN, BlendMode::COLOR_DODGE,
    BlendMode::OVERLAY, BlendMode::SOFT_LIGHT, BlendMode::HARD_LIGHT,
    BlendMode::DIFFERENCE, BlendMode::EXCLUSION, BlendMode::HUE,
    BlendMode::SATURATION, BlendMode::COLOR, BlendMode::LUMINOSITY});

  bool is_graphic(const Node& node) {
    return node.get_shape() || node.get_text();
  }

  int get_blend_entry(const Node& node) {
    auto& header = node.m_header;
    auto index = static_cast<int>(
      std::find(BLEND_MODES.begin(), BLEND_MODES.end(), header.m_blend_mode) -
        BLEND_MODES.begin());
    if(index == 0 && (is_graphic(node) || !header.m_is_isolated)) {
      return PASS_THROUGH;
    }
    return index;
  }

  void edit_headers(const Document& document, Transaction& transaction,
      const std::vector<NodeId>& nodes, auto edit) {
    auto visited = std::unordered_set<NodeId>();
    for(auto& id : nodes) {
      if(visited.insert(id).second) {
        edit_rendered_header(document, transaction, id,
          [&] (const auto&, auto& header) { edit(header); });
      }
    }
  }

  std::vector<NodeId> get_blended(const Document& document,
      Transaction& transaction, const std::vector<NodeId>& nodes) {
    auto targets = extend_to_compounds(document, transaction, nodes);
    std::erase_if(targets, [&] (const auto& id) {
      auto node = document.find(id);
      return node && node->get_group() &&
        std::ranges::find(nodes, id) == nodes.end();
    });
    return targets;
  }
}

SetOpacityCommand::SetOpacityCommand(
  std::vector<NodeId> nodes, double opacity) noexcept
  : m_nodes(std::move(nodes)),
    m_opacity(std::clamp(opacity, 0.0, 1.0)) {}

std::string SetOpacityCommand::get_label() const {
  return "Opacity";
}

void SetOpacityCommand::apply(
    const Document& document, Transaction& transaction) {
  auto nodes = get_blended(document, transaction, m_nodes);
  edit_headers(document, transaction, nodes, [&] (auto& header) {
    header.m_opacity = m_opacity;
  });
}

bool SetOpacityCommand::merge(const Command& command) {
  auto opacity = dynamic_cast<const SetOpacityCommand*>(&command);
  if(!opacity || opacity->m_nodes != m_nodes) {
    return false;
  }
  m_opacity = opacity->m_opacity;
  return true;
}

SetBlendModeCommand::SetBlendModeCommand(
  std::vector<NodeId> nodes, BlendMode blend_mode) noexcept
  : SetBlendModeCommand(std::move(nodes), blend_mode, std::nullopt) {}

SetBlendModeCommand::SetBlendModeCommand(std::vector<NodeId> nodes,
  BlendMode blend_mode, std::optional<bool> is_isolated) noexcept
  : m_nodes(std::move(nodes)),
    m_blend_mode(blend_mode),
    m_is_isolated(is_isolated) {}

std::string SetBlendModeCommand::get_label() const {
  return "Set Blend Mode";
}

void SetBlendModeCommand::apply(
    const Document& document, Transaction& transaction) {
  auto nodes = get_blended(document, transaction, m_nodes);
  edit_headers(document, transaction, nodes, [&] (auto& header) {
    header.m_blend_mode = m_blend_mode;
    if(m_is_isolated) {
      header.m_is_isolated = *m_is_isolated;
    }
  });
}

std::unique_ptr<Command> Rellu::make_blend_mode_step(const Document& document,
    const std::vector<NodeId>& nodes, bool is_forward) {
  auto targets = std::vector<NodeId>();
  for(auto& id : nodes) {
    auto node = document.find(id);
    if(node && !node->get_artboard() &&
        std::find(targets.begin(), targets.end(), id) == targets.end()) {
      targets.push_back(id);
    }
  }
  if(targets.empty()) {
    return nullptr;
  }
  auto has_graphic = std::any_of(targets.begin(), targets.end(),
    [&] (const auto& id) { return is_graphic(document.get(id)); });
  auto has_scroll = std::any_of(targets.begin(), targets.end(),
    [&] (const auto& id) {
      auto group = document.get(id).get_group();
      return group && group->m_scroll_group;
    });
  auto entries = std::vector<int>();
  if(!has_scroll || has_graphic) {
    entries.push_back(PASS_THROUGH);
  }
  for(auto i = 0; i != static_cast<int>(BLEND_MODES.size()); ++i) {
    if(i != 0 || !has_graphic) {
      entries.push_back(i);
    }
  }
  auto ordered = targets;
  sort_by_z_order(document, ordered);
  auto current = std::find(entries.begin(), entries.end(),
    get_blend_entry(document.get(ordered.back())));
  auto index = current == entries.end() ? 0 : current - entries.begin();
  auto count = static_cast<std::ptrdiff_t>(entries.size());
  auto entry = entries[(index + (is_forward ? 1 : count - 1)) % count];
  auto changes =
    std::map<std::pair<int, int>, std::vector<NodeId>>();
  for(auto& id : targets) {
    auto& node = document.get(id);
    if(is_graphic(node)) {
      changes[std::pair(std::max(entry, 0), -1)].push_back(id);
    } else if(entry == PASS_THROUGH && !has_graphic) {
      changes[std::pair(0, 0)].push_back(id);
    } else if(entry <= 0) {
      changes[std::pair(0, 1)].push_back(id);
    } else {
      changes[std::pair(entry, -1)].push_back(id);
    }
  }
  auto commands = std::vector<std::unique_ptr<Command>>();
  for(auto& [key, ids] : changes) {
    auto isolation = std::optional<bool>();
    if(key.second >= 0) {
      isolation = key.second == 1;
    }
    commands.push_back(std::make_unique<SetBlendModeCommand>(
      std::move(ids), BLEND_MODES[key.first], isolation));
  }
  if(commands.size() == 1) {
    return std::move(commands.front());
  }
  return std::make_unique<CompositeCommand>(
    "Set Blend Mode", std::move(commands));
}

SetVisibilityCommand::SetVisibilityCommand(
  std::vector<NodeId> nodes, bool is_visible) noexcept
  : m_nodes(std::move(nodes)),
    m_is_visible(is_visible) {}

std::string SetVisibilityCommand::get_label() const {
  if(m_is_visible) {
    return "Show";
  }
  return "Hide";
}

void SetVisibilityCommand::apply(
    const Document& document, Transaction& transaction) {
  edit_headers(document, transaction, m_nodes, [&] (auto& header) {
    header.m_is_visible = m_is_visible;
  });
}

SetLockCommand::SetLockCommand(
  std::vector<NodeId> nodes, bool is_locked) noexcept
  : m_nodes(std::move(nodes)),
    m_is_locked(is_locked) {}

std::string SetLockCommand::get_label() const {
  if(m_is_locked) {
    return "Lock";
  }
  return "Unlock";
}

void SetLockCommand::apply(
    const Document& document, Transaction& transaction) {
  edit_headers(document, transaction, m_nodes, [&] (auto& header) {
    header.m_is_locked = m_is_locked;
  });
}

RenameCommand::RenameCommand(const NodeId& id, std::string name) noexcept
  : m_id(id),
    m_name(std::move(name)) {}

std::string RenameCommand::get_label() const {
  return "Rename";
}

void RenameCommand::apply(const Document& document, Transaction& transaction) {
  if(rename_instance(document, transaction, m_id, m_name)) {
    return;
  }
  edit_headers(document, transaction, std::vector{m_id}, [&] (auto& header) {
    header.m_name = m_name;
    header.m_has_custom_name = true;
    header.m_has_external_name = false;
  });
}

bool RenameCommand::merge(const Command& command) {
  auto rename = dynamic_cast<const RenameCommand*>(&command);
  if(!rename || rename->m_id != m_id) {
    return false;
  }
  m_name = rename->m_name;
  return true;
}

SetColorProfileCommand::SetColorProfileCommand(ColorProfile profile) noexcept
  : m_profile(profile) {}

std::string SetColorProfileCommand::get_label() const {
  if(m_profile == ColorProfile::SRGB) {
    return "sRGB";
  }
  return "Unmanaged";
}

void SetColorProfileCommand::apply(
    const Document& document, Transaction& transaction) {
  auto profile = document.get_resources().m_color_profile;
  if(profile == ColorProfile::NONE) {
    profile = ColorProfile::UNMANAGED;
  }
  if(profile != m_profile) {
    transaction.set_color_profile(m_profile);
  }
}

bool SetColorProfileCommand::is_selection_edit() const {
  return false;
}

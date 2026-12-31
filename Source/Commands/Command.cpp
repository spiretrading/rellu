#include "Rellu/Commands/Command.hpp"

using namespace Rellu;

bool Command::merge(const Command& command) {
  return false;
}

void Command::set_container(const NodeId& container) {}

std::optional<std::vector<NodeId>> Command::get_selection() const {
  return std::nullopt;
}

bool Command::is_selection_edit() const {
  return true;
}

std::vector<NodeId> Command::get_kept_interiors() const {
  return {};
}

std::vector<NodeId> Command::get_placed() const {
  return {};
}

std::vector<NodeId> Command::get_unedited_mains() const {
  return {};
}

std::vector<NodeId> Command::get_edited() const {
  return {};
}

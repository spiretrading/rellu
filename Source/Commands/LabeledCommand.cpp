#include "Rellu/Commands/LabeledCommand.hpp"

using namespace Rellu;

LabeledCommand::LabeledCommand(
  std::string label, std::unique_ptr<Command> command) noexcept
  : m_label(std::move(label)),
    m_command(std::move(command)) {}

const Command& LabeledCommand::get_command() const {
  return *m_command;
}

std::string LabeledCommand::get_label() const {
  return m_label;
}

void LabeledCommand::apply(const Document& document, Transaction& transaction) {
  m_command->apply(document, transaction);
}

bool LabeledCommand::merge(const Command& command) {
  auto labeled = dynamic_cast<const LabeledCommand*>(&command);
  return labeled && labeled->m_label == m_label &&
    m_command->merge(*labeled->m_command);
}

void LabeledCommand::set_container(const NodeId& container) {
  m_command->set_container(container);
}

std::optional<std::vector<NodeId>> LabeledCommand::get_selection() const {
  return m_command->get_selection();
}

bool LabeledCommand::is_selection_edit() const {
  return m_command->is_selection_edit();
}

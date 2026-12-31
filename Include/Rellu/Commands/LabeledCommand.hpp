#ifndef RELLU_COMMANDS_LABELED_COMMAND_HPP
#define RELLU_COMMANDS_LABELED_COMMAND_HPP
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "Rellu/Commands/Command.hpp"

namespace Rellu {

  /** Applies a command under another label. */
  class LabeledCommand : public Command {
    public:

      /**
       * Constructs a LabeledCommand.
       * @param label The label naming the operation.
       * @param command The command to apply.
       */
      LabeledCommand(
        std::string label, std::unique_ptr<Command> command) noexcept;

      /** Returns the command applied. */
      const Command& get_command() const;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

      /**
       * Combines a LabeledCommand of the same label whose command combines
       * with this one's.
       */
      bool merge(const Command& command) override;

      void set_container(const NodeId& container) override;
      std::optional<std::vector<NodeId>> get_selection() const override;
      bool is_selection_edit() const override;

    private:
      std::string m_label;
      std::unique_ptr<Command> m_command;
  };
}

#endif

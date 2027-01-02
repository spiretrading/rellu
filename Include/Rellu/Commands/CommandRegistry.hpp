#ifndef RELLU_COMMANDS_COMMAND_REGISTRY_HPP
#define RELLU_COMMANDS_COMMAND_REGISTRY_HPP
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/Command.hpp"

namespace Rellu {

  /**
   * Makes a command acting on target nodes, such as the selection, or
   * returns <code>nullptr</code> when the command does not apply to them.
   */
  using CommandFactory = std::function<std::unique_ptr<Command> (
    const Document& document, const std::vector<NodeId>& targets)>;

  /** Lists the targets a command acts on, as Adobe XD selects them. */
  enum class CommandScope : unsigned char {

    /** The targets neither locked nor inside a locked container. */
    EDITABLE,

    /**
     * The targets EDITABLE lists, with a main component in place of its
     * layers when other targets are outside of it.
     */
    WHOLE_MAINS,

    /** The targets not inside a locked container, locked or not. */
    UNLOCKED_CONTAINERS,

    /** Every target. */
    ALL
  };

  /** Names the commands available to menus, shortcuts and scripts. */
  class CommandRegistry {
    public:

      /** Constructs an empty CommandRegistry. */
      CommandRegistry() = default;

      /**
       * Adds a command, throwing std::invalid_argument if the name is taken.
       * @param name The command's name, such as object.group.
       * @param factory The function making the command.
       * @param scope The targets the command acts on.
       */
      void add(std::string name, CommandFactory factory,
        CommandScope scope = CommandScope::EDITABLE);

      /** Returns <code>true</code> iff a command has the given name. */
      bool contains(std::string_view name) const;

      /** Returns the names of every command, in lexicographic order. */
      std::vector<std::string> get_names() const;

      /**
       * Makes a command, throwing std::out_of_range if none has the name.
       * @param name The command's name.
       * @param document The document the command acts on.
       * @param targets The nodes the command acts on, reduced to those in
       *        the command's scope.
       * @return The command, or <code>nullptr</code> if it does not apply to
       *         the <i>targets</i>.
       */
      std::unique_ptr<Command> make(std::string_view name,
        const Document& document, const std::vector<NodeId>& targets) const;

    private:
      struct Editable {
        const Document* m_document = nullptr;
        std::uint64_t m_version = 0;
        std::vector<NodeId> m_targets;
        std::vector<NodeId> m_nodes;
        std::optional<std::vector<NodeId>> m_whole;
      };
      std::map<std::string, std::pair<CommandFactory, CommandScope>,
        std::less<>> m_factories;
      mutable Editable m_editable;
  };

  /**
   * Adds the standard commands acting on targets: edit.delete,
   * edit.duplicate, object.group, object.ungroup (Ungroup Grid when the
   * targets are repeat grids), object.toggle_lock,
   * object.toggle_visibility, arrange.bring_to_front, arrange.bring_forward,
   * arrange.send_backward, arrange.send_to_back, and object.nudge_left,
   * object.nudge_right, object.nudge_up and object.nudge_down by one pixel
   * with their _large variants by ten.
   * @param registry The registry to add to.
   * @param measurer The function measuring text wherever the commands
   *        measure bounds.
   */
  void add_standard_commands(CommandRegistry& registry,
    TextMeasurer measurer = estimate_text_bounds);
}

#endif

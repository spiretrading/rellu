#ifndef RELLU_COMMANDS_COMMAND_HPP
#define RELLU_COMMANDS_COMMAND_HPP
#include <optional>
#include <string>
#include <vector>
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/Transaction.hpp"

namespace Rellu {

  /**
   * A named, user-level operation on a document, applied through a single
   * transaction so that it forms one undoable step. A command may be applied
   * again after the changes of its previous application were undone, so its
   * effect must depend only on its parameters and the document it applies
   * to.
   */
  class Command {
    public:
      virtual ~Command() = default;

      /** Returns the label naming the operation, such as Move. */
      virtual std::string get_label() const = 0;

      /**
       * Applies the operation, throwing std::invalid_argument if it does not
       * apply to the document.
       * @param document The document to change.
       * @param transaction The open transaction on the <i>document</i>
       *        through which every change is made.
       */
      virtual void apply(
        const Document& document, Transaction& transaction) = 0;

      /**
       * Combines a command that follows this one into this one, so that
       * applying this command has the effect of applying both in turn.
       * @param command The command following this one.
       * @return <code>true</code> iff the <i>command</i> was combined.
       */
      virtual bool merge(const Command& command);

      /**
       * Sets the container being edited, in which the command places what it
       * wraps layers in. A command not given one places it beside the layers.
       * @param container The container, or nil if none is entered.
       */
      virtual void set_container(const NodeId& container);

      /**
       * Returns the nodes to select once the command has applied, or
       * <code>std::nullopt</code> to keep the selection.
       */
      virtual std::optional<std::vector<NodeId>> get_selection() const;

      /** Returns whether the command edits the selected layers. */
      virtual bool is_selection_edit() const;

      /**
       * Returns the nodes the command inserted as copies whose contents are
       * kept exactly as copied, as Adobe XD keeps those of a paste, leaving
       * only where they are placed to follow from the layouts around them.
       */
      virtual std::vector<NodeId> get_kept_interiors() const;

      /**
       * Returns the groups the last application left where they are shown
       * with all their layers, so that neither they nor the layers around
       * them are laid out again.
       */
      virtual std::vector<NodeId> get_placed() const;

      /**
       * Returns the main components the last application took layers out of
       * without editing them, whose components and other instances keep
       * those layers, as Adobe XD keeps them.
       */
      virtual std::vector<NodeId> get_unedited_mains() const;

      /**
       * Returns the nodes the last application set, whether or not their
       * values changed, which layouts treat as edited.
       */
      virtual std::vector<NodeId> get_edited() const;
  };
}

#endif

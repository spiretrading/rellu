#ifndef RELLU_COMMANDS_SCROLL_GROUP_COMMANDS_HPP
#define RELLU_COMMANDS_SCROLL_GROUP_COMMANDS_HPP
#include <string>
#include "Rellu/Commands/Command.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Model/NodeId.hpp"

namespace Rellu {

  /**
   * Tests whether a node is a group with the scroll group role.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  bool is_scroll_group(const Document& document, const NodeId& id);

  /**
   * Moves the edges of a scroll group's viewport, labelled Resize Scroll
   * Group, keeping its content in place.
   */
  class SetScrollViewportCommand : public Command {
    public:

      /**
       * Constructs a SetScrollViewportCommand.
       * @param group The scroll group.
       * @param viewport The viewport in the group's local space, applied
       *        along the axes the group scrolls in.
       */
      SetScrollViewportCommand(const NodeId& group, const Rect& viewport)
        noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

    private:
      NodeId m_group;
      Rect m_viewport;
  };
}

#endif

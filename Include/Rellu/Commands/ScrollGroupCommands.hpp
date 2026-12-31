#ifndef RELLU_COMMANDS_SCROLL_GROUP_COMMANDS_HPP
#define RELLU_COMMANDS_SCROLL_GROUP_COMMANDS_HPP
#include <optional>
#include <string>
#include <vector>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/Command.hpp"
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Model/Group.hpp"

namespace Rellu {

  /**
   * Tests whether a node is a group with the scroll group role.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  bool is_scroll_group(const Document& document, const NodeId& id);

  /**
   * Makes nodes scroll in a direction as Adobe XD's Make Scroll Group
   * commands do, labelled Horizontal Scroll, Vertical Scroll or Horizontal
   * & Vertical Scroll: a scroll group selected alone turns to the direction,
   * or is ungrouped if it already scrolls in it, and any other nodes are
   * grouped into a new scroll group named Scroll Group N. The viewport
   * along each axis that starts scrolling is fitted within the artboard and
   * clear of the nodes drawn over it, or otherwise inset by a twentieth of
   * its length on each side.
   */
  class ScrollGroupCommand : public Command {
    public:

      /**
       * Constructs a ScrollGroupCommand.
       * @param nodes The nodes, none of them an artboard.
       * @param direction The direction scrolled in.
       * @param measurer The function measuring text.
       */
      ScrollGroupCommand(std::vector<NodeId> nodes, ScrollDirection direction,
        TextMeasurer measurer = estimate_text_bounds) noexcept;

      /** Returns the scroll group the last application left, or nil. */
      const NodeId& get_group() const;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      void set_container(const NodeId& container) override;
      std::optional<std::vector<NodeId>> get_selection() const override;
      std::vector<NodeId> get_unedited_mains() const override;

    private:
      std::vector<NodeId> m_nodes;
      ScrollDirection m_direction;
      TextMeasurer m_measurer;
      std::optional<NodeId> m_container;
      NodeId m_group;
      std::optional<std::vector<NodeId>> m_selection;
      std::vector<NodeId> m_unedited_mains;
  };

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

  /**
   * Adds object.scroll_group.horizontal, object.scroll_group.vertical and
   * object.scroll_group.panning, making ScrollGroupCommands of targets that
   * include no artboard.
   * @param registry The registry to add to.
   * @param measurer The function measuring text.
   */
  void add_scroll_group_commands(CommandRegistry& registry,
    TextMeasurer measurer = estimate_text_bounds);
}

#endif

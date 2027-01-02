#ifndef RELLU_COMMANDS_STACK_COMMANDS_HPP
#define RELLU_COMMANDS_STACK_COMMANDS_HPP
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/Command.hpp"
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Model/Layout.hpp"

namespace Rellu {

  /** Lists the sides of a group's padding. */
  enum class PaddingSide : unsigned char {

    /** Every side at once. */
    ALL,

    /** The top side. */
    TOP,

    /** The right side. */
    RIGHT,

    /** The bottom side. */
    BOTTOM,

    /** The left side. */
    LEFT
  };

  /**
   * Turns the stack layout of groups on, off or to another direction,
   * labelled Stack. Turning it on groups the children that overlap along the
   * direction, orders them by position, the first on top, and keeps the gaps
   * between them as their spacing, so that nothing moves; the bottom children
   * lying behind all others become the background.
   */
  class SetStackCommand : public Command {
    public:

      /**
       * Constructs a SetStackCommand.
       * @param nodes The groups, other nodes being left unchanged.
       * @param orientation The direction of the stack, or
       *        <code>std::nullopt</code> to turn the stack off.
       * @param measurer The function measuring text.
       */
      SetStackCommand(std::vector<NodeId> nodes,
        std::optional<Orientation> orientation,
        TextMeasurer measurer) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

    private:
      std::vector<NodeId> m_nodes;
      std::optional<Orientation> m_orientation;
      TextMeasurer m_measurer;
  };

  /**
   * Sets the spacing between stack items, labelled Spacing: every item of
   * the stacks, or the one item followed by the spacing.
   */
  class SetStackSpacingCommand : public Command {
    public:

      /**
       * Constructs a SetStackSpacingCommand setting the space after every
       * shown item but the last.
       * @param nodes The stacks, other nodes being left unchanged.
       * @param spacing The space between items.
       * @param measurer The function measuring text.
       */
      SetStackSpacingCommand(std::vector<NodeId> nodes, double spacing,
        TextMeasurer measurer) noexcept;

      /**
       * Constructs a SetStackSpacingCommand setting the space after one
       * item.
       * @param stack The stack.
       * @param item The item followed by the space.
       * @param spacing The space after the item.
       * @param measurer The function measuring text.
       */
      SetStackSpacingCommand(const NodeId& stack, const NodeId& item,
        double spacing, TextMeasurer measurer);

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

      /**
       * Takes the spacing of a SetStackSpacingCommand of the same stacks
       * and item.
       */
      bool merge(const Command& command) override;

    private:
      std::vector<NodeId> m_nodes;
      NodeId m_item;
      double m_spacing;
      TextMeasurer m_measurer;
  };

  /**
   * Turns the padding of groups on or off, labelled Padding. Turning it on
   * makes the bottom-most child the background and keeps its distances to
   * the rest of the content, but no less than zero, as the padding.
   */
  class SetPaddingCommand : public Command {
    public:

      /**
       * Constructs a SetPaddingCommand.
       * @param nodes The groups, other nodes being left unchanged.
       * @param is_enabled Whether the padding is on.
       * @param measurer The function measuring text.
       */
      SetPaddingCommand(std::vector<NodeId> nodes, bool is_enabled,
        TextMeasurer measurer) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

    private:
      std::vector<NodeId> m_nodes;
      bool m_is_enabled;
      TextMeasurer m_measurer;
  };

  /**
   * Sets the padding of groups whose padding is on, labelled Padding, and
   * fits their backgrounds to it, the padding limited as limit_padding
   * does, every side alike for ALL.
   */
  class SetPaddingValueCommand : public Command {
    public:

      /**
       * Constructs a SetPaddingValueCommand.
       * @param nodes The groups, other nodes being left unchanged.
       * @param side The side set.
       * @param value The padding.
       * @param measurer The function measuring text.
       */
      SetPaddingValueCommand(std::vector<NodeId> nodes, PaddingSide side,
        double value, TextMeasurer measurer) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

      /**
       * Takes the value of a SetPaddingValueCommand of the same groups and
       * side.
       */
      bool merge(const Command& command) override;

    private:
      std::vector<NodeId> m_nodes;
      PaddingSide m_side;
      double m_value;
      TextMeasurer m_measurer;
  };

  /**
   * Moves items of a stack one place toward its start or end, labelled
   * Reorder, as Adobe XD's arrow keys do along a stack's direction.
   */
  class MoveStackItemsCommand : public Command {
    public:

      /**
       * Constructs a MoveStackItemsCommand.
       * @param nodes The items, all of the same stack.
       * @param is_forward Whether the items move toward the stack's end.
       */
      MoveStackItemsCommand(
        std::vector<NodeId> nodes, bool is_forward) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

    private:
      std::vector<NodeId> m_nodes;
      bool m_is_forward;
  };

  /**
   * Makes an item of a stack its background, labelled Make Background, or
   * Replace Background when the stack's background is deleted to make way
   * for it, as Adobe XD's context menu does. The item becomes the stack's
   * bottom-most child, the background and the last item lose their
   * spacing, and the background is fitted around the items with the
   * stack's padding.
   */
  class StackBackgroundCommand : public Command {
    public:

      /**
       * Constructs a StackBackgroundCommand.
       * @param item The item to make the background.
       * @param is_replacing Whether the stack's background is replaced.
       * @param measurer The function measuring text.
       */
      StackBackgroundCommand(const NodeId& item, bool is_replacing,
        TextMeasurer measurer = estimate_text_bounds) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      std::optional<std::vector<NodeId>> get_selection() const override;

    private:
      NodeId m_item;
      bool m_is_replacing;
      TextMeasurer m_measurer;
  };

  /**
   * Makes the StackBackgroundCommand Adobe XD enables for its targets: a
   * single item of a stack with another item, being a rectangle, ellipse,
   * polygon, path, compound shape, mask group or plain group without a 3D
   * transform, the stack having no background to make one, or a
   * background other than the item to replace it.
   * @param document The document holding the targets.
   * @param targets The targets.
   * @param is_replacing Whether the stack's background is replaced.
   * @param measurer The function measuring text.
   * @return The command, or <code>nullptr</code> if it is not enabled.
   */
  std::unique_ptr<Command> make_stack_background_command(
    const Document& document, const std::vector<NodeId>& targets,
    bool is_replacing, const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Makes the command an arrow key performs on nodes that are items of one
   * stack when the key points along the stack's direction.
   * @param document The document holding the nodes.
   * @param nodes The nodes.
   * @param delta The direction of the arrow key.
   * @return A MoveStackItemsCommand, or <code>nullptr</code> if the nodes
   *         are not items of one stack or the key points across it.
   */
  std::unique_ptr<Command> make_stack_nudge(const Document& document,
    const std::vector<NodeId>& nodes, Point delta);

  /**
   * Returns the padding of a group whose padding is on.
   * @param document The document holding the group.
   * @param id The group's id.
   * @return The padding, or <code>std::nullopt</code> if the group has no
   *         padding on.
   */
  std::optional<Margins> get_padding(
    const Document& document, const NodeId& id);

  /**
   * Limits a padding requested for a group whose padding is on as Adobe XD
   * does: each side may shrink, below zero, only while the background still
   * overlaps every visible item of the content by a unit, unless it is
   * already lower. Mirrored sides changing together, or every side alike,
   * may shrink no further than the background keeping a unit's width or
   * height.
   * @param document The document holding the group.
   * @param id The group's id.
   * @param padding The padding requested.
   * @param is_mirrored Whether opposite sides change together.
   * @param is_uniform Whether every side has the same padding.
   * @param measurer The function measuring text.
   * @return The padding allowed.
   */
  Margins limit_padding(const Document& document, const NodeId& id,
    Margins padding, bool is_mirrored, bool is_uniform,
    const TextMeasurer& measurer);

  /**
   * Returns the direction a group's visible children are lined up along, the
   * direction a stack made of them takes.
   * @param document The document holding the group.
   * @param id The group's id.
   * @param measurer The function measuring text.
   * @return The direction in which the children can be told apart best.
   */
  Orientation get_natural_orientation(const Document& document,
    const NodeId& id, const TextMeasurer& measurer);
}

#endif

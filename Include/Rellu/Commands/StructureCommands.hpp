#ifndef RELLU_COMMANDS_STRUCTURE_COMMANDS_HPP
#define RELLU_COMMANDS_STRUCTURE_COMMANDS_HPP
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/Command.hpp"
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Model/Layout.hpp"

namespace Rellu {

  /** Lists the ways of changing the stacking order of nodes. */
  enum class Arrangement : unsigned char {

    /** One step up, past the next sibling above. */
    BRING_FORWARD,

    /** One step down, past the next sibling below. */
    SEND_BACKWARD,

    /** To the top of the siblings. */
    BRING_TO_FRONT,

    /** To the bottom of the siblings. */
    SEND_TO_BACK
  };

  /**
   * Changes the stacking order of nodes among their siblings, keeping their
   * relative order, labelled Bring Forward, Send Backward, Bring to Front or
   * Send to Back. Artboards move among the artboards and other nodes among
   * the siblings that are not artboards.
   */
  class ArrangeCommand : public Command {
    public:

      /**
       * Constructs an ArrangeCommand.
       * @param nodes The nodes to restack.
       * @param arrangement The change of order.
       */
      ArrangeCommand(
        std::vector<NodeId> nodes, Arrangement arrangement) noexcept;

      /**
       * Constructs an ArrangeCommand labelled as Adobe XD labels moving the
       * items of a stack: Move First, Move Up or Move Left, Move Down or
       * Move Right, and Move Last.
       * @param nodes The nodes to restack.
       * @param arrangement The change of order.
       * @param stack The direction of the stack holding the nodes, or none
       *        for nodes outside a stack.
       */
      ArrangeCommand(std::vector<NodeId> nodes, Arrangement arrangement,
        std::optional<Orientation> stack) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

    private:
      std::vector<NodeId> m_nodes;
      Arrangement m_arrangement;
      std::optional<Orientation> m_stack;
  };

  /** Lists which of the parents that moved layers leave empty are removed. */
  enum class EmptiedParents {

    /** They are kept. */
    KEPT,

    /** Those other than artboards are removed, as grouping in Adobe XD does. */
    GROUPS,

    /**
     * All of them are removed, as moving layers in Adobe XD's Layers panel
     * does.
     */
    ALL
  };

  /**
   * Moves nodes into a container, keeping where they appear on the canvas,
   * labelled Move. On the canvas, as in Adobe XD, artboards stay beneath
   * the pasteboard's layers.
   */
  class ReparentCommand : public Command {
    public:

      /**
       * Constructs a ReparentCommand.
       * @param nodes The nodes to move, placed in z order.
       * @param parent The container, or nil for the canvas.
       * @param index The position among the container's other children at
       *        which the nodes are placed.
       * @param emptied Which of the parents the nodes leave empty are
       *        removed, as remove_layers removes them.
       */
      ReparentCommand(std::vector<NodeId> nodes, const NodeId& parent,
        std::size_t index,
        EmptiedParents emptied = EmptiedParents::KEPT) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

    private:
      std::vector<NodeId> m_nodes;
      NodeId m_parent;
      std::size_t m_index;
      EmptiedParents m_emptied;

      void place(const Document& document, Transaction& transaction,
        const std::vector<NodeId>& nodes) const;
  };

  /** Where a node wrapping layers is inserted. */
  struct WrapperPlacement {

    /** The container the node goes in, or nil for the canvas. */
    NodeId m_parent;

    /** The position among the container's children. */
    std::size_t m_index;
  };

  /** Lists the layers a node wrapping them can take the place of. */
  enum class WrapperLevel : unsigned char {

    /** The topmost layer. */
    TOPMOST,

    /** The bottom-most layer. */
    BOTTOMMOST
  };

  /**
   * Finds where Adobe XD places a new node wrapping layers: in the container
   * being edited, or when none is entered, in the upper-most and then
   * left-most artboard holding any of the layers or else on the canvas, at
   * the level of the child holding the layer it takes the place of, or on top
   * when no layer is in the container.
   * @param document The document holding the layers.
   * @param nodes The layers, at least one, the bottom-most first.
   * @param container The container being edited or nil, or none for the
   *        parent of the topmost layer.
   * @param level The layer whose place is taken.
   */
  WrapperPlacement find_wrapper_placement(const Document& document,
    const std::vector<NodeId>& nodes, const std::optional<NodeId>& container,
    WrapperLevel level = WrapperLevel::TOPMOST);

  /**
   * Finds the main components that layers leave without being edited when a
   * new node outside of them wraps the layers.
   * @param document The document holding the layers.
   * @param nodes The layers.
   * @param destination The parent of the new node.
   */
  std::vector<NodeId> find_left_mains(const Document& document,
    const std::vector<NodeId>& nodes, const NodeId& destination);

  /**
   * Groups nodes, labelled Group. The group goes where find_wrapper_placement
   * places it, and every node keeps where it appears on the canvas. A parent
   * other than an artboard that the nodes leave empty is removed as
   * remove_layers removes it.
   */
  class GroupCommand : public Command {
    public:

      /**
       * Constructs a GroupCommand naming the group Group N, as Adobe XD
       * does, N being one more than the largest such number in use.
       * @param nodes The nodes to group, none of them an artboard.
       * @param measurer The function measuring text.
       */
      explicit GroupCommand(std::vector<NodeId> nodes,
        TextMeasurer measurer = estimate_text_bounds);

      /**
       * Constructs a GroupCommand.
       * @param nodes The nodes to group, none of them an artboard.
       * @param name The group's name.
       * @param measurer The function measuring text.
       */
      GroupCommand(std::vector<NodeId> nodes, std::string name,
        TextMeasurer measurer = estimate_text_bounds) noexcept;

      /** Returns the group made by the last application, or nil. */
      const NodeId& get_group() const;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      void set_container(const NodeId& container) override;
      std::optional<std::vector<NodeId>> get_selection() const override;
      std::vector<NodeId> get_unedited_mains() const override;

    private:
      std::vector<NodeId> m_nodes;
      std::string m_name;
      TextMeasurer m_measurer;
      std::optional<NodeId> m_container;
      NodeId m_group;
      std::vector<NodeId> m_unedited_mains;
  };

  /**
   * Masks nodes with one of them, labelled Mask with Shape, as Adobe XD
   * does: the nodes are grouped in a new Mask Group N whose mask is the
   * mask node's shape, keeping its id, name and style, and the mask node is
   * removed. A mask node below another of the nodes counts as the topmost
   * child of its parent when the group is placed.
   */
  class MaskCommand : public Command {
    public:

      /**
       * Constructs a MaskCommand.
       * @param nodes The nodes to group, the mask among them.
       * @param mask The shape to mask with.
       * @param measurer The function measuring text.
       */
      MaskCommand(std::vector<NodeId> nodes, const NodeId& mask,
        TextMeasurer measurer = estimate_text_bounds) noexcept;

      /** Returns the mask group made by the last application, or nil. */
      const NodeId& get_group() const;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      void set_container(const NodeId& container) override;
      std::optional<std::vector<NodeId>> get_selection() const override;
      std::vector<NodeId> get_unedited_mains() const override;

    private:
      std::vector<NodeId> m_nodes;
      NodeId m_mask;
      TextMeasurer m_measurer;
      std::optional<NodeId> m_container;
      NodeId m_group;
      std::vector<NodeId> m_unedited_mains;
  };

  /**
   * Makes the command Adobe XD's Mask with Shape applies to nodes: at least
   * two of them, the topmost being a shape other than a line, an image, a
   * video or a boolean group that overlaps another of them on its artboard,
   * or, of a shape under an image, the shape.
   * @param document The document holding the nodes.
   * @param nodes The nodes.
   * @param measurer The function measuring text.
   * @return The command, or <code>nullptr</code> if masking does not apply.
   */
  std::unique_ptr<Command> make_mask_command(const Document& document,
    const std::vector<NodeId>& nodes,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Removes layers as Adobe XD's Delete does: a parent that a removal leaves
   * empty goes too, and so do the parents that its removal leaves empty in
   * turn, except an artboard, a mask, whose shapes remain, and the root of
   * a component's tree; a repeat grid's cell left empty takes the whole
   * repeat grid with it, and a main component left empty takes the state it
   * shows, or in its default state, its instances and the component.
   * @param document The document holding the layers.
   * @param transaction The open transaction on the <i>document</i>.
   * @param nodes The layers to remove, none of them a descendant of
   *        another.
   */
  void remove_layers(const Document& document, Transaction& transaction,
    std::vector<NodeId> nodes);

  /**
   * Tests whether a node is a group, mask or boolean group that ungrouping
   * dissolves, which excludes component instances.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  bool is_ungroupable(const Document& document, const NodeId& id);

  /**
   * Dissolves groups into their parents, labelled Ungroup. The children keep
   * where they appear on the canvas and their own opacity, visibility and
   * lock, those of a boolean group being shown. A mask's shapes become
   * layers again above its children, as Adobe XD restores them. Nodes that
   * are not ungroupable are left unchanged.
   */
  class UngroupCommand : public Command {
    public:

      /**
       * Constructs an UngroupCommand labelled Ungroup.
       * @param nodes The groups to dissolve.
       */
      explicit UngroupCommand(std::vector<NodeId> nodes) noexcept;

      /**
       * Constructs an UngroupCommand.
       * @param nodes The groups to dissolve.
       * @param label The label, such as Ungroup Mask.
       * @param measurer The function measuring text.
       */
      UngroupCommand(std::vector<NodeId> nodes, std::string label,
        TextMeasurer measurer = estimate_text_bounds) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;

      /**
       * Returns the children of the dissolved groups followed by the nodes
       * left unchanged.
       */
      std::optional<std::vector<NodeId>> get_selection() const override;

    private:
      std::vector<NodeId> m_nodes;
      std::string m_label;
      TextMeasurer m_measurer;
      std::vector<NodeId> m_selection;
  };

  /** Removes nodes and their descendants, labelled Delete. */
  class DeleteCommand : public Command {
    public:

      /**
       * Constructs a DeleteCommand.
       * @param nodes The nodes to remove.
       * @param is_emptying Whether the parents left empty are removed as
       *        remove_layers removes them, as Adobe XD's Delete does.
       */
      explicit DeleteCommand(
        std::vector<NodeId> nodes, bool is_emptying = false) noexcept;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      std::optional<std::vector<NodeId>> get_selection() const override;
      std::vector<NodeId> get_edited() const override;

    private:
      std::vector<NodeId> m_nodes;
      bool m_is_emptying;
  };

  /** Lists the ways a DuplicateCommand makes copies. */
  enum class DuplicateMode : unsigned char {

    /** Exact copies, with their names and every interaction they own. */
    CLONE,

    /**
     * Copies named as Adobe XD names duplicates, owning only the
     * interactions within component instances, artboards lacking a grid
     * given the grid of make_initial_grid, as in the design workspace.
     */
    DESIGN,

    /**
     * Copies named as Adobe XD names duplicates, with every interaction
     * they own, as in the prototype workspace.
     */
    PROTOTYPE
  };

  /**
   * Copies nodes with their descendants, the state trees of the component
   * instances among them and the interactions they own, labelled Duplicate.
   * Each copy is placed just above its original, and every id the copied
   * nodes and interactions refer to within the copied set is replaced by the
   * id of its copy.
   */
  class DuplicateCommand : public Command {
    public:

      /**
       * Constructs a DuplicateCommand placing copies over their originals,
       * as Adobe XD duplicates in the design workspace.
       * @param nodes The nodes to copy, on the canvas or in a container.
       */
      explicit DuplicateCommand(std::vector<NodeId> nodes);

      /**
       * Constructs a DuplicateCommand duplicating as Adobe XD does in the
       * design workspace.
       * @param nodes The nodes to copy, on the canvas or in a container.
       * @param offset The displacement of the copies in document space.
       */
      DuplicateCommand(std::vector<NodeId> nodes, Point offset);

      /**
       * Constructs a DuplicateCommand.
       * @param nodes The nodes to copy, on the canvas or in a container.
       * @param offset The displacement of the copies in document space.
       * @param mode How the copies are made.
       */
      DuplicateCommand(
        std::vector<NodeId> nodes, Point offset, DuplicateMode mode);

      /**
       * Constructs a DuplicateCommand placing copies of artboards where
       * Adobe XD's Duplicate places them.
       * @param nodes The nodes to copy, on the canvas or in a container.
       * @param view The region of the document in view.
       * @param mode How the copies are made.
       */
      DuplicateCommand(
        std::vector<NodeId> nodes, const Rect& view, DuplicateMode mode);

      /** Returns the copies made by the last application, in z order. */
      const std::vector<NodeId>& get_copies() const;

      /**
       * Returns the id of every node copied by the last application, mapped
       * to the id of its copy.
       */
      const std::unordered_map<NodeId, NodeId>& get_mapping() const;

      std::string get_label() const override;
      void apply(const Document& document, Transaction& transaction) override;
      std::optional<std::vector<NodeId>> get_selection() const override;
      std::vector<NodeId> get_kept_interiors() const override;

    private:
      std::vector<NodeId> m_nodes;
      Point m_offset;
      DuplicateMode m_mode;
      std::optional<Rect> m_view;
      std::vector<NodeId> m_copies;
      std::unordered_map<NodeId, NodeId> m_mapping;
      std::vector<NodeId> m_kept;
  };
}

#endif

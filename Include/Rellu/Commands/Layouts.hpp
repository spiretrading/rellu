#ifndef RELLU_COMMANDS_LAYOUTS_HPP
#define RELLU_COMMANDS_LAYOUTS_HPP
#include <memory>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Model/ChangeSet.hpp"
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/Group.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/Transaction.hpp"

namespace Rellu {

  /** The settings layouts are recomputed with. */
  struct LayoutOptions {

    /** The function measuring text. */
    TextMeasurer m_measurer = estimate_text_bounds;

    /**
     * The stack items being dragged, which stay where they are while the
     * other items of their stacks make room for them.
     */
    std::vector<NodeId> m_floating;

    /**
     * Whether the floating items are left out of their stacks, the other
     * items keeping their places, as Adobe XD lays out stacks while copies
     * of their items are dragged.
     */
    bool m_is_detached = false;

    /**
     * Whether the floating items are being released, placed in their
     * stacks without regard to the gaps around where they were dragged.
     */
    bool m_is_released = false;

    /**
     * The layers of instances cloned again from a main's layers, whose
     * stacks and paddings, and those of the layers inside them, keep their
     * layouts as Adobe XD keeps those of a clone.
     */
    std::unordered_set<NodeId> m_recloned;

    /**
     * The layers pasted with their contents kept as copied, whose own
     * layers keep the margins they were copied with as Adobe XD keeps them.
     */
    std::unordered_set<NodeId> m_kept;

    /**
     * The layers the edit sets, changed or not, which count as edited as
     * Adobe XD counts every layer an alignment sets.
     */
    std::unordered_set<NodeId> m_edited;

    /**
     * The padded groups laid out by the padding they hold, whatever the
     * padding of the main whose background was edited, and the stacks whose
     * items take another size from a main.
     */
    std::unordered_set<NodeId> m_padded;

    /**
     * The cells of repeat grids whose layers already changed as the edit
     * changes them, which keep their layers.
     */
    std::unordered_set<NodeId> m_restructured;

    /** The components whose mains the edit changes. */
    std::unordered_set<ComponentId> m_components;
  };

  /**
   * Keeps what was measured of a document as it was before its most recent
   * revision, for as long as changes are only added to that revision. Text
   * must be measured alike throughout.
   */
  class FormerState {
    public:

      /** Constructs an empty FormerState. */
      FormerState();

      ~FormerState();

      /** Forgets everything kept, as needed once a new revision is made. */
      void clear();

    private:
      friend class FormerStateMemo;
      struct State;
      std::unique_ptr<State> m_state;

      FormerState(const FormerState&) = delete;
      FormerState& operator =(const FormerState&) = delete;
  };

  /**
   * Lets the functions recomputing layouts on the thread constructing it use
   * a FormerState while it exists.
   */
  class FormerStateMemo {
    public:

      /**
       * Constructs a FormerStateMemo.
       * @param document The document whose layouts are recomputed.
       * @param state The FormerState to use.
       * @param is_keeping_bounds Whether to keep measured bounds, as pays off
       *        once more changes are added to the most recent revision.
       */
      FormerStateMemo(const Document& document, FormerState& state,
        bool is_keeping_bounds = true);

      ~FormerStateMemo();

      /**
       * Finds the state to use on the calling thread.
       * @param document The document whose layouts are recomputed.
       * @return The state, or <code>nullptr</code> if there is none.
       */
      static FormerState::State* find(const Document& document);

    private:
      const Document* m_document;
      FormerState* m_state;
      FormerStateMemo* m_previous;

      FormerStateMemo(const FormerStateMemo&) = delete;
      FormerStateMemo& operator =(const FormerStateMemo&) = delete;
  };

  /** The ways stacks keep Adobe XD from transforming a selection. */
  struct StackLimits {

    /** Whether the width is kept. */
    bool m_is_width_fixed = false;

    /** Whether the height is kept. */
    bool m_is_height_fixed = false;

    /** Whether rotating on the canvas is disabled. */
    bool m_is_rotation_fixed = false;

    bool operator ==(const StackLimits&) const = default;
  };

  /**
   * Returns how stacks limit transforming a selection as Adobe XD does.
   * @param document The document holding the nodes.
   * @param nodes The nodes selected, in the order selected.
   */
  StackLimits get_stack_limits(
    const Document& document, const std::vector<NodeId>& nodes);

  /**
   * Returns the number of cells of a repeat grid along an axis: those
   * starting within the grid's size, and at least one.
   * @param size The grid's size along the axis.
   * @param cell The cell's size along the axis.
   * @param spacing The space between cells along the axis.
   */
  int count_repeat_cells(double size, double cell, double spacing);

  /** The numbers of columns and rows of a repeat grid. */
  struct RepeatCounts {

    /** The number of columns. */
    int m_columns = 1;

    /** The number of rows. */
    int m_rows = 1;

    bool operator ==(const RepeatCounts&) const = default;
  };

  /**
   * Limits the cells a repeat grid is given as Adobe XD does, to 800 columns,
   * 800 rows and 20,000 cells. Past 20,000 cells the columns give way to the
   * rows the grid already has, and the other rows to the columns.
   * @param counts The columns and rows filling the grid's new size.
   * @param rows The number of rows the grid already has.
   */
  RepeatCounts limit_repeat_cells(RepeatCounts counts, int rows);

  /**
   * Returns the extent of a run of cells of a repeat grid.
   * @param count The number of cells.
   * @param cell The cell's size along the run.
   * @param spacing The space between cells along the run.
   */
  double get_repeat_extent(int count, double cell, double spacing);

  /**
   * Puts the children of a node in a given order, moving only those out of
   * place.
   * @param document The document holding the node.
   * @param transaction The open transaction on the <i>document</i>.
   * @param parent The node's id.
   * @param order The children in their new order, every one of them listed.
   * @return <code>true</code> iff a child moved.
   */
  bool reorder_children(const Document& document, Transaction& transaction,
    const NodeId& parent, const std::vector<NodeId>& order);

  /**
   * Copies a node with its descendants, as DuplicateCommand does, as the
   * topmost child of a container.
   * @param document The document holding the node.
   * @param transaction The open transaction on the <i>document</i>.
   * @param source The node copied.
   * @param parent The container receiving the copy.
   * @return The copy, or nil if nothing was copied.
   */
  NodeId copy_into(const Document& document, Transaction& transaction,
    const NodeId& source, const NodeId& parent);

  /**
   * Returns the items of a stack in stack order, the topmost child first,
   * without its background.
   * @param document The document holding the stack.
   * @param id The stack's id.
   */
  std::vector<NodeId> get_stack_items(
    const Document& document, const NodeId& id);

  /**
   * Returns the space a stack keeps after an item: the item's own, or for
   * a reference without one, the space its source has in its own stack.
   * @param document The document holding the stack.
   * @param stack The stack role.
   * @param item The item's id.
   */
  double get_stack_margin(
    const Document& document, const Stack& stack, const NodeId& item);

  /**
   * Returns the space Adobe XD keeps after a node as a stack item: the
   * space its parent stack keeps after it, or for a node outside a stack,
   * the space it keeps on its own, or for a reference without either, its
   * source's.
   * @param document The document holding the node.
   * @param id The node's id.
   * @return The space, or none.
   */
  std::optional<double> get_item_margin(
    const Document& document, const NodeId& id);

  /**
   * Returns the space Adobe XD gives a new group wrapping nodes within a
   * stack: the space after the bottom-most node, unless the nodes include
   * the bottom-most child of the parent.
   * @param document The document holding the nodes.
   * @param parent The parent the group is placed in.
   * @param nodes The nodes wrapped, bottom-most first.
   * @return The space, or none.
   */
  std::optional<double> get_wrapper_margin(const Document& document,
    const NodeId& parent, const std::vector<NodeId>& nodes);

  /**
   * Returns the space Adobe XD gives a node arriving in a stack at its
   * place: none for the last item, the default space or the next item's for
   * the first, and the previous item's for any other.
   * @param document The document holding the node.
   * @param id The node's id.
   * @param has_background Whether the stack's first child is its background
   *        when the stack has one, as it is not just after the background
   *        has been moved out.
   * @return The space, or none.
   */
  std::optional<double> get_arrival_margin(
    const Document& document, const NodeId& id, bool has_background = true);

  /**
   * Arranges the visible items of a stack one after another from the start
   * of the first, each keeping its position across the stack, and fits the
   * stack's background around them.
   * @param document The document holding the stack.
   * @param transaction The open transaction on the <i>document</i>.
   * @param id The stack's id.
   * @param measurer The function measuring text.
   */
  void layout_stack(const Document& document, Transaction& transaction,
    const NodeId& id, const TextMeasurer& measurer);

  /**
   * Fits the background of a group with the padding role around the rest of
   * its content.
   * @param document The document holding the group.
   * @param transaction The open transaction on the <i>document</i>.
   * @param id The group's id.
   * @param measurer The function measuring text.
   */
  void layout_padding(const Document& document, Transaction& transaction,
    const NodeId& id, const TextMeasurer& measurer);

  /**
   * Returns whether a node can be the background of a stack or a padded
   * group.
   * @param node The node to test.
   */
  bool can_be_background(const Node& node);

  /**
   * Places the cells of a repeat grid after its first in rows and columns of
   * its cell size and spacing.
   * @param document The document holding the grid.
   * @param transaction The open transaction on the <i>document</i>.
   * @param id The grid's id.
   */
  void layout_repeat_grid(
    const Document& document, Transaction& transaction, const NodeId& id);

  /**
   * Recomputes the stacks, padding groups and repeat grids whose content the
   * most recent revision changed, as Adobe XD lays them out while editing,
   * as part of that revision so that a single undo reverts the change along
   * with the new layouts. An edit within one cell of a repeat grid is first
   * repeated in every other cell, except for text content and image fills,
   * which each cell keeps. A stack item that was only moved takes the place
   * in the stack order its position calls for, and a stack keeps its start
   * as items are added, removed and resized. The space after each stack
   * item is kept, carried over and cleared as Adobe XD keeps it as nodes
   * are added, moved and reordered. Inner layouts are recomputed
   * before the layouts containing them, and the layouts are left unchanged
   * if they can not be recomputed.
   * @param document The document changed.
   * @param changes The changes the most recent revision made.
   * @param options The settings to lay out with.
   * @return <code>true</code> iff a layout or a stack margin changed.
   */
  bool refresh_layouts(Document& document, const ChangeSet& changes,
    const LayoutOptions& options);

  /**
   * Recomputes the layouts whose content the most recent revision changed.
   * @param document The document changed.
   * @param changes The changes the most recent revision made.
   * @param options The settings to lay out with.
   * @param stacks The stacks laid out because their own content changed are
   *        added to this set.
   * @param grids The repeat grids whose cells were measured are added to this
   *        map, with whether their cell size changed.
   * @return <code>true</code> iff a layout or a stack margin changed.
   */
  bool refresh_layouts(Document& document, const ChangeSet& changes,
    const LayoutOptions& options, std::unordered_set<NodeId>& stacks,
    std::unordered_map<NodeId, bool>& grids);

  /**
   * Gives repeat grids the cell sizes their cells have at the end of an edit,
   * keeping the distances between the cells, as part of the most recent
   * revision. The repeat grids of copies linked to one whose cell size changed
   * are measured too.
   * @param document The document changed.
   * @param grids The repeat grids whose cells the edit changed, with whether
   *        their cell size changed.
   * @param measurer The function measuring text.
   * @return <code>true</code> iff a repeat grid changed.
   */
  bool refresh_cell_sizes(Document& document,
    const std::unordered_map<NodeId, bool>& grids,
    const TextMeasurer& measurer);

  /**
   * Returns whether a change to a layer in a cell of a repeat grid reaches
   * the layer's counterparts in every other cell of the grid.
   * @param before The layer before the change.
   * @param after The layer after the change.
   * @param property The name an instance's overrides give the property.
   * @return <code>true</code> iff the change reaches the other cells.
   */
  bool is_shared_by_cells(
    const Node& before, const Node& after, std::string_view property);

  /**
   * Returns the stacks and padded groups whose content changed.
   * @param document The document changed.
   * @param changes The changes made.
   */
  std::vector<NodeId> get_changed_layouts(
    const Document& document, const ChangeSet& changes);

  /**
   * Gives padded groups a background and takes it from stacks and padded
   * groups as Adobe XD does at the end of an edit, as part of the most
   * recent revision.
   * @param document The document changed.
   * @param layouts The stacks and padded groups the edit changed, others
   *        being ignored.
   * @param measurer The function measuring text.
   * @return <code>true</code> iff anything changed.
   */
  bool refresh_backgrounds(Document& document,
    const std::vector<NodeId>& layouts, const TextMeasurer& measurer);
}

#endif

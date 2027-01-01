#ifndef RELLU_COMMANDS_RESPONSIVE_RESIZE_HPP
#define RELLU_COMMANDS_RESPONSIVE_RESIZE_HPP
#include <cstdint>
#include <memory>
#include <vector>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Geometry/Matrix.hpp"
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/NodeHeader.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/Transaction.hpp"

namespace Rellu {

  /** Lists the ways the contents of containers follow a resize. */
  enum class ResizeRule : unsigned char {

    /** The contents scale along with their containers. */
    PROPORTIONAL,

    /**
     * The constraints of the contents are recorded and the contents are laid
     * out by them, as Adobe XD's responsive resize does.
     */
    RESPONSIVE,

    /**
     * The constraints of the contents are recorded as RESPONSIVE does, but
     * the contents of groups scale and those of artboards stay, as Adobe XD
     * resizes with Shift held.
     */
    SUPPRESSED
  };

  /**
   * Returns the constraints a node is laid out by when its parent is
   * resized: its own if they are custom, otherwise those Adobe XD infers
   * from where it lies within its parent, along with the fixed sizes its
   * kind requires.
   * @param document The document holding the node.
   * @param id The node's id.
   * @param measurer The function measuring text.
   */
  Constraints infer_constraints(const Document& document, const NodeId& id,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Returns the constraints a node is laid out by when resized among other
   * nodes within a frame, as Adobe XD infers them for a selection of
   * several nodes resized together.
   * @param document The document holding the node.
   * @param id The node's id.
   * @param frame The frame in document coordinates.
   * @param measurer The function measuring text.
   */
  Constraints infer_constraints(const Document& document, const NodeId& id,
    const Rect& frame, const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Returns the constraints Adobe XD stores on a scroll group it creates or
   * whose direction it changes.
   * @param document The document holding the scroll group.
   * @param id The scroll group's id.
   * @param measurer The function measuring text.
   */
  Constraints infer_scroll_group_constraints(const Document& document,
    const NodeId& id, const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Returns the constraints Adobe XD stores on a shape drawn in a container:
   * those of an empty shape where drawing starts within a main component,
   * none elsewhere.
   * @param document The document drawn in.
   * @param parent The container, or nil for the canvas.
   * @param start The point drawing starts from, in document coordinates.
   * @param measurer The function measuring text.
   */
  Constraints infer_drawn_constraints(const Document& document,
    const NodeId& parent, Point start,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Records the constraints of a node's descendants as Adobe XD does before
   * resizing the node.
   * @param document The document holding the node.
   * @param transaction The open transaction on the <i>document</i>.
   * @param id The node's id.
   * @param measurer The function measuring text.
   */
  void record_constraints(const Document& document, Transaction& transaction,
    const NodeId& id, const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Records the constraints of the layers of each main component that a
   * transaction added layers to, as Adobe XD does.
   * @param document The document holding the main components.
   * @param transaction The open transaction on the <i>document</i>.
   * @param measurer The function measuring text.
   */
  void record_added_constraints(const Document& document,
    Transaction& transaction,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Remembers the bounds that resizing measures in a document, reusing each
   * while the nodes it covers are unchanged, and the number of layers another
   * cell of each repeat grid creates. Text must be measured alike throughout.
   */
  class ResizeMemo {
    public:

      /** Constructs an empty ResizeMemo. */
      ResizeMemo();

      ~ResizeMemo();

      /** Forgets every measurement remembered. */
      void clear();

    private:
      struct State;
      friend void resize_nodes(const Document& document,
        Transaction& transaction, const std::vector<NodeId>& nodes,
        const Matrix& mapping, ResizeRule rule, bool is_pixel_aligned,
        const TextMeasurer& measurer, ResizeMemo& memo, std::int64_t maximum);
      std::unique_ptr<State> m_state;

      ResizeMemo(const ResizeMemo&) = delete;
      ResizeMemo& operator =(const ResizeMemo&) = delete;
  };

  /**
   * Resizes nodes by a mapping in document space as Adobe XD does. A single
   * node is resized along its own axes; several are resized as the children
   * of a group spanning them. Mirroring mappings mirror the contents of
   * plain and mask groups and the pins of their custom constraints, but
   * only reposition the contents of components.
   * @param document The document holding the nodes.
   * @param transaction The open transaction on the <i>document</i>.
   * @param nodes The nodes to resize, none an ancestor of another.
   * @param mapping The mapping in document space.
   * @param rule The way the contents of containers follow.
   * @param is_pixel_aligned Whether the contents of containers that lay on
   *        whole pixels are kept on whole pixels, as Adobe XD does while
   *        handles are dragged.
   * @param measurer The function measuring text.
   * @param maximum The most layers created by making repeat grids larger.
   */
  void resize_nodes(const Document& document, Transaction& transaction,
    const std::vector<NodeId>& nodes, const Matrix& mapping, ResizeRule rule,
    bool is_pixel_aligned,
    const TextMeasurer& measurer = estimate_text_bounds,
    std::int64_t maximum = MAXIMUM_CREATED_LAYERS);

  /**
   * Resizes nodes as resize_nodes does, reusing the bounds a memo remembers.
   * @param document The document holding the nodes.
   * @param transaction The open transaction on the <i>document</i>.
   * @param nodes The nodes to resize, none an ancestor of another.
   * @param mapping The mapping in document space.
   * @param rule The way the contents of containers follow.
   * @param is_pixel_aligned Whether the contents of containers that lay on
   *        whole pixels are kept on whole pixels.
   * @param measurer The function measuring text.
   * @param memo The memo remembering the bounds measured.
   * @param maximum The most layers created by making repeat grids larger.
   */
  void resize_nodes(const Document& document, Transaction& transaction,
    const std::vector<NodeId>& nodes, const Matrix& mapping, ResizeRule rule,
    bool is_pixel_aligned, const TextMeasurer& measurer, ResizeMemo& memo,
    std::int64_t maximum = MAXIMUM_CREATED_LAYERS);
}

#endif

#ifndef RELLU_COMMANDS_BOUNDS_HPP
#define RELLU_COMMANDS_BOUNDS_HPP
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "Rellu/Geometry/Matrix.hpp"
#include "Rellu/Geometry/Path.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/Style.hpp"
#include "Rellu/Model/Text.hpp"

namespace Rellu {

  /** Lists the extents a bounds measurement covers. */
  enum class BoundsType : unsigned char {

    /** The outline of the geometry. */
    GEOMETRY,

    /**
     * The outline of the geometry that stacks and paddings arrange, which
     * includes the hidden backgrounds of padded groups.
     */
    LAYOUT,

    /** The outline together with the area its stroke paints. */
    VISUAL,

    /**
     * The area painted, including strokes, shadows and blurs, as Adobe XD
     * measures a node's draw bounds.
     */
    DRAW
  };

  /** Measures the content of a text payload in its node's local space. */
  using TextMeasurer = std::function<Rect (const Text& text)>;

  /**
   * Estimates the bounds of a text payload's content from its frame, font
   * sizes and line count, without laying it out.
   * @param text The text payload.
   * @return The estimated bounds in the node's local space.
   */
  Rect estimate_text_bounds(const Text& text);

  /**
   * Returns the frame of a scroll group in its local space, as Adobe XD
   * measures it.
   * @param scroll The scroll group role.
   * @param content The bounds of the group's content in its local space.
   * @return The viewport along the axes the group scrolls in and the
   *         <i>content</i> along the others.
   */
  Rect get_scroll_frame(const ScrollGroup& scroll, const Rect& content);

  /**
   * Returns the viewport of a scroll group.
   * @param scroll The scroll group role.
   * @return The viewport in the group's local space.
   */
  Rect get_scroll_viewport(const ScrollGroup& scroll);

  /**
   * Returns whether the first child of a group is the background that its
   * padding surrounds the other children with.
   * @param group The group.
   */
  bool has_padded_background(const Group& group);

  /**
   * Returns the transform rendered from a node's local space to its
   * parent's: a reference's resolved transform, an artboard's translation to
   * its frame, otherwise the header's transform. Throws std::out_of_range if
   * there is no such node.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  Matrix get_transform(const Document& document, const NodeId& id);

  /**
   * Returns the transform from a node's local space to document space.
   * @param document The document holding the node.
   * @param id The node's id, or nil for the canvas.
   */
  Matrix get_world_transform(const Document& document, const NodeId& id);

  /**
   * Returns the transform from the local space of a node's parent to
   * document space, the identity for a node without a parent.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  Matrix get_parent_transform(const Document& document, const NodeId& id);

  /**
   * Measures a node's content, including its visible descendants, a scroll
   * group's geometry and visual bounds spanning its viewport along the axes
   * it scrolls in and a repeat grid's its whole width and height.
   * @param document The document holding the node.
   * @param id The node's id.
   * @param matrix The transform from the node's local space to the space
   *        measured in.
   * @param type The extents measured.
   * @param measurer The function measuring text.
   * @return The bounds in the measured space, or <code>std::nullopt</code>
   *         if the node draws nothing.
   */
  std::optional<Rect> get_bounds(const Document& document, const NodeId& id,
    const Matrix& matrix, BoundsType type = BoundsType::GEOMETRY,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Measures what a shape's outline and style paint.
   * @param path The outline in the shape's local space.
   * @param style The shape's style.
   * @param is_open Whether the outline is open.
   * @param matrix The transform from the shape's local space to the space
   *        measured in.
   * @param type The extents measured.
   * @return The bounds in the measured space.
   */
  Rect get_styled_bounds(const Path& path, const Style& style, bool is_open,
    const Matrix& matrix, BoundsType type);

  /**
   * Returns the bounds of each part of a layer, in the order that they're
   * united in to make the bounds of its parent.
   * @param document The document.
   * @param id The layer.
   * @param parent The matrix mapping the parent's coordinates.
   * @param type The type of the bounds.
   * @param measurer Measures texts.
   * @return The bounds, none for a hidden layer.
   */
  std::vector<Rect> get_part_bounds(const Document& document, const NodeId& id,
    const Matrix& parent, BoundsType type, const TextMeasurer& measurer);

  /**
   * Measures the content of a container, its visible children, in its local
   * space.
   * @param document The document holding the container.
   * @param id The container's id.
   * @param type The extents measured.
   * @param measurer The function measuring text.
   * @return The bounds, or <code>std::nullopt</code> if the children draw
   *         nothing.
   */
  std::optional<Rect> get_content_bounds(const Document& document,
    const NodeId& id, BoundsType type = BoundsType::GEOMETRY,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Measures a node's content in its local space.
   * @param document The document holding the node.
   * @param id The node's id.
   * @param type The extents measured.
   * @param measurer The function measuring text.
   * @return The bounds, or <code>std::nullopt</code> if the node draws
   *         nothing.
   */
  std::optional<Rect> get_local_bounds(const Document& document,
    const NodeId& id, BoundsType type = BoundsType::GEOMETRY,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Returns <code>true</code> iff measuring a node's content in its local
   * space finds any bounds.
   * @param document The document holding the node.
   * @param id The node's id.
   * @param type The extents measured.
   * @param measurer The function measuring text.
   */
  bool has_local_bounds(const Document& document, const NodeId& id,
    BoundsType type = BoundsType::GEOMETRY,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Measures a node's content in document space.
   * @param document The document holding the node.
   * @param id The node's id.
   * @param type The extents measured.
   * @param measurer The function measuring text.
   * @return The bounds, or <code>std::nullopt</code> if the node draws
   *         nothing.
   */
  std::optional<Rect> get_world_bounds(const Document& document,
    const NodeId& id, BoundsType type = BoundsType::GEOMETRY,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Measures the union of several nodes' content in document space.
   * @param document The document holding the nodes.
   * @param nodes The nodes' ids.
   * @param type The extents measured.
   * @param measurer The function measuring text.
   * @return The bounds, or <code>std::nullopt</code> if none of the nodes
   *         draws anything.
   */
  std::optional<Rect> get_world_bounds(const Document& document,
    const std::vector<NodeId>& nodes, BoundsType type = BoundsType::GEOMETRY,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Keeps the bounds that BoundsMemos using it measure in a document, each
   * until a node it covers is modified. Text must be measured alike
   * throughout.
   */
  class BoundsCache {
    public:

      /** Constructs an empty BoundsCache. */
      BoundsCache();

      /** Forgets every measurement kept. */
      void clear();

    private:
      using MatrixBits = std::array<std::uint64_t, 6>;
      struct Result {
        MatrixBits m_matrix;
        BoundsType m_type;
        bool m_has_reference;
        std::optional<Rect> m_bounds;
      };
      struct Contribution {
        MatrixBits m_matrix;
        BoundsType m_type;
        int m_height;
        bool m_has_reference;
        std::vector<Rect> m_rects;
      };
      struct Entries {
        std::vector<Result> m_results;
        std::vector<Contribution> m_contributions;
      };
      friend class BoundsMemo;
      friend class SharedBounds;
      friend struct BoundsMeasurement;
      friend std::optional<Rect> get_bounds(const Document&, const NodeId&,
        const Matrix&, BoundsType, const TextMeasurer&);
      const Document* m_document;
      const BoundsCache* m_base;
      std::uint64_t m_position;
      std::unordered_map<NodeId, Entries> m_entries;
      std::unordered_set<NodeId> m_dirty;
      std::unordered_set<NodeId> m_referencing;
      std::unordered_set<NodeId> m_watched;
      std::map<std::vector<std::uint64_t>, Path> m_outlines;
      std::size_t m_size;
      std::size_t m_outline_size;

      bool is_dirty(const NodeId& id) const;
      const Result* find_result(const NodeId& id, BoundsType type,
        const MatrixBits& matrix) const;
      const Contribution* find_contribution(const NodeId& id,
        BoundsType type, const MatrixBits& matrix, int depth) const;
      void synchronize(const Document& document);
      void store(const NodeId& id, Result result);
      void store(const NodeId& id, Contribution contribution);
      void erase(const NodeId& id);
      void erase_references();
      void clear_measurements();
  };

  /**
   * The bounds remembered on the thread constructing it, for BoundsMemos of
   * other threads to use for as long as that thread measures nothing and the
   * document isn't modified.
   */
  class SharedBounds {
    public:

      /**
       * Constructs a SharedBounds.
       * @param document The document whose bounds are shared.
       */
      explicit SharedBounds(const Document& document);

    private:
      friend class BoundsMemo;
      const BoundsCache* m_cache;
  };

  /**
   * Remembers the bounds measured in a document while it exists, so that
   * measuring a node again in the same space and of the same type returns
   * the first measurement until a node it covers is modified. Text must be
   * measured alike while it exists.
   */
  class BoundsMemo {
    public:

      /**
       * Constructs a BoundsMemo forgetting its measurements once destroyed.
       * @param document The document whose bounds are remembered.
       */
      explicit BoundsMemo(const Document& document);

      /**
       * Constructs a BoundsMemo keeping its measurements in a cache.
       * @param document The document whose bounds are remembered.
       * @param cache The cache keeping the measurements.
       */
      BoundsMemo(const Document& document, BoundsCache& cache);

      /**
       * Constructs a BoundsMemo keeping in a cache only the measurements
       * that measure text with a given function.
       * @param document The document whose bounds are remembered.
       * @param cache The cache keeping the measurements.
       * @param measurer The function measuring text.
       */
      BoundsMemo(const Document& document, BoundsCache& cache,
        const TextMeasurer& measurer);

      /**
       * Constructs a BoundsMemo that also uses the bounds of another thread,
       * forgetting its own measurements once destroyed.
       * @param document The document whose bounds are remembered.
       * @param shared The bounds of the other thread.
       */
      BoundsMemo(const Document& document, const SharedBounds& shared);

      ~BoundsMemo();

    private:
      friend class SharedBounds;
      friend struct BoundsMeasurement;
      friend std::optional<Rect> get_bounds(const Document&, const NodeId&,
        const Matrix&, BoundsType, const TextMeasurer&);
      const Document* m_document;
      BoundsCache m_own_cache;
      BoundsCache* m_cache;
      const TextMeasurer* m_measurer;
      BoundsMemo* m_previous;

      BoundsMemo(const BoundsMemo&) = delete;
      BoundsMemo& operator =(const BoundsMemo&) = delete;
  };

  /**
   * Measures many nodes of a document that isn't modified meanwhile, on
   * several threads but for their text, which the calling thread measures.
   * @param document The document holding the nodes.
   * @param count The number of measurements.
   * @param measurer The function measuring text.
   * @param measure Makes the measurement with a given index, measuring text
   *        with a given function; the last call for an index is the one that
   *        counts.
   */
  void measure_nodes(const Document& document, std::size_t count,
    const TextMeasurer& measurer, const std::function<
      void (std::size_t, const TextMeasurer&)>& measure);

  /**
   * Makes the transform mapping one rect onto another, keeping the scale of
   * an axis along which the source rect has no extent.
   * @param from The rect mapped from.
   * @param to The rect mapped to.
   */
  Matrix make_rect_mapping(const Rect& from, const Rect& to);
}

#endif

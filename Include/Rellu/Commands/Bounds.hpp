#ifndef RELLU_COMMANDS_BOUNDS_HPP
#define RELLU_COMMANDS_BOUNDS_HPP
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_map>
#include <vector>
#include "Rellu/Geometry/Matrix.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/Text.hpp"

namespace Rellu {

  /** Lists the extents a bounds measurement covers. */
  enum class BoundsType : unsigned char {

    /** The outline of the geometry. */
    GEOMETRY,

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
   * it scrolls in.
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
   * Keeps the bounds that BoundsMemos using it measure in a document until
   * the document changes. Text must be measured alike throughout.
   */
  class BoundsCache {
    public:

      /** Constructs an empty BoundsCache. */
      BoundsCache();

      /** Forgets every measurement kept. */
      void clear();

    private:
      struct Key {
        NodeId m_id;
        std::array<std::uint64_t, 6> m_matrix;
        BoundsType m_type;

        bool operator ==(const Key&) const = default;
      };
      struct KeyHash {
        std::size_t operator ()(const Key& key) const;
      };
      friend std::optional<Rect> get_bounds(const Document&, const NodeId&,
        const Matrix&, BoundsType, const TextMeasurer&);
      const Document* m_document;
      std::uint64_t m_version;
      std::unordered_map<Key, std::optional<Rect>, KeyHash> m_bounds;
  };

  /**
   * Remembers the bounds measured in a document while it exists, so that
   * measuring a node again in the same space and of the same type returns
   * the first measurement until the document changes. Nothing is remembered
   * while a transaction is open, and text must be measured alike while it
   * exists.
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

      ~BoundsMemo();

    private:
      friend std::optional<Rect> get_bounds(const Document&, const NodeId&,
        const Matrix&, BoundsType, const TextMeasurer&);
      const Document* m_document;
      BoundsCache m_own_cache;
      BoundsCache* m_cache;
      BoundsMemo* m_previous;

      BoundsMemo(const BoundsMemo&) = delete;
      BoundsMemo& operator =(const BoundsMemo&) = delete;
  };

  /**
   * Makes the transform mapping one rect onto another, keeping the scale of
   * an axis along which the source rect has no extent.
   * @param from The rect mapped from.
   * @param to The rect mapped to.
   */
  Matrix make_rect_mapping(const Rect& from, const Rect& to);
}

#endif

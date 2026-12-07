#ifndef RELLU_IO_XD_PREVIEW_HPP
#define RELLU_IO_XD_PREVIEW_HPP
#include <optional>
#include <unordered_set>
#include <QImage>
#include <QSize>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/Subscription.hpp"

namespace Rellu {

  /** The largest width and height in pixels of a package's preview. */
  inline constexpr auto XD_PREVIEW_SIZE = 2048;

  /** The largest width and height in pixels of a package's thumbnail. */
  inline constexpr auto XD_THUMBNAIL_SIZE = 512;

  /** Stores what the images an Adobe XD package keeps of it depict. */
  struct XdPreviewSource {

    /** The artboard depicted, or nil for the pasteboard's content. */
    NodeId m_artboard;

    /** The region depicted, in document coordinates. */
    Rect m_bounds;

    bool operator ==(const XdPreviewSource&) const = default;
  };

  /** Stores the images an Adobe XD package keeps of its content. */
  struct XdPreviews {

    /** The preview, at most XD_PREVIEW_SIZE pixels wide and high. */
    QImage m_preview;

    /** The thumbnail, at most XD_THUMBNAIL_SIZE pixels wide and high. */
    QImage m_thumbnail;
  };

  /** The width and height in pixels of the images of a blank document. */
  inline constexpr auto XD_BLANK_PREVIEW_SIZE = 512;

  /**
   * Returns what Adobe XD's preview of a document depicts: the topmost of
   * the artboards starting a flow, the leftmost of those at the same
   * height, else the topmost artboard, else the drawn content of the
   * pasteboard.
   * @param document The document.
   * @param measurer The function measuring the region text paints.
   * @return The source, or none if the document draws nothing.
   */
  std::optional<XdPreviewSource> get_xd_preview_source(
    const Document& document,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Returns the size in pixels of an image of a region scaled down to fit a
   * limit, never scaled up.
   * @param bounds The region.
   * @param limit The largest width and height in pixels.
   */
  QSize get_xd_preview_size(const Rect& bounds, int limit);

  /**
   * Renders the preview and thumbnail an Adobe XD package keeps of a
   * document, opaque over white, or opaque white images
   * XD_BLANK_PREVIEW_SIZE pixels square for a document drawing nothing or
   * when rendering fails.
   * @param document The document.
   * @param measurer The function measuring the region text paints.
   * @return The images.
   */
  XdPreviews render_xd_previews(const Document& document,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Keeps the images last saved of a document for as long as Adobe XD keeps
   * them when saving over the file again: while the artboard they depict
   * remains the one depicted and nothing drawn in it changes.
   */
  class XdPreviewCache {
    public:

      /**
       * Constructs an XdPreviewCache holding no images.
       * @param document The document depicted, which must outlive this
       *        XdPreviewCache.
       */
      explicit XdPreviewCache(Document& document);

      /**
       * Returns the images last saved if a save over the file they were
       * saved to keeps them, or none if they must be rendered again.
       */
      std::optional<XdPreviews> find() const;

      /**
       * Records the images a save wrote of the document as it is.
       * @param previews The images.
       */
      void set(XdPreviews previews);

    private:
      Document* m_document;
      std::optional<XdPreviews> m_previews;
      NodeId m_artboard;
      std::unordered_set<NodeId> m_changes;
      bool m_is_resource_changed;
      Subscription m_subscription;

      XdPreviewCache(const XdPreviewCache&) = delete;
      XdPreviewCache& operator =(const XdPreviewCache&) = delete;
      bool is_changed() const;
  };
}

#endif

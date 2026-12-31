#ifndef RELLU_UI_ICONS_HPP
#define RELLU_UI_ICONS_HPP
#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QSize>
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/Node.hpp"

namespace Rellu {

  /** Lists the monochrome glyphs painted for icons. */
  enum class Glyph : unsigned char {
    SELECT,
    RECTANGLE,
    ELLIPSE,
    POLYGON,
    LINE,
    PEN,
    TEXT,
    ARTBOARD,
    ZOOM,
    ASSETS,
    LAYERS,
    PLUGINS,
    HOME,
    INVITE,
    DEVICE,
    PLAY,
    CHEVRON_DOWN,
    CHEVRON_LEFT,
    CHEVRON_RIGHT,
    SEARCH,
    FILTER,
    SORT,
    LIST_VIEW,
    GRID_VIEW,
    SHARE,
    PLUS,
    INFO,
    ALIGN_TOP,
    ALIGN_MIDDLE,
    ALIGN_BOTTOM,
    DISTRIBUTE_HORIZONTALLY,
    ALIGN_LEFT,
    ALIGN_CENTER,
    ALIGN_RIGHT,
    DISTRIBUTE_VERTICALLY,
    REPEAT_GRID,
    BOOLEAN_ADD,
    BOOLEAN_SUBTRACT,
    BOOLEAN_INTERSECT,
    BOOLEAN_EXCLUDE,
    CUBE,
    ROTATION,
    FLIP_HORIZONTAL,
    FLIP_VERTICAL,
    SCROLL_HORIZONTAL,
    SCROLL_VERTICAL,
    SCROLL_PANNING,
    PORTRAIT,
    LANDSCAPE,
    CORNERS_SAME,
    CORNERS_DIFFERENT,
    EYEDROPPER,
    STROKE_INNER,
    STROKE_OUTER,
    STROKE_CENTER,
    CAP_BUTT,
    CAP_ROUND,
    CAP_PROJECTING,
    JOIN_MITER,
    JOIN_ROUND,
    JOIN_BEVEL,
    CHARACTER_SPACING,
    LINE_SPACING,
    PARAGRAPH_SPACING,
    TEXT_LEFT,
    TEXT_CENTER,
    TEXT_RIGHT,
    AUTO_WIDTH,
    AUTO_HEIGHT,
    FIXED_SIZE,
    UPPERCASE,
    LOWERCASE,
    TITLE_CASE,
    SUPERSCRIPT,
    SUBSCRIPT,
    UNDERLINE,
    STRIKETHROUGH,
    HYPERLINK,
    MARGINS_LINKED,
    MARGINS_SEPARATE,
    PADDING_SAME,
    PADDING_SIDES,
    LAYER_ARTBOARD,
    LAYER_RECTANGLE,
    LAYER_ELLIPSE,
    LAYER_POLYGON,
    LAYER_LINE,
    LAYER_PATH,
    LAYER_BOOLEAN,
    LAYER_TEXT,
    LAYER_GROUP,
    LAYER_OPEN_GROUP,
    LAYER_PASTEBOARD,
    LAYER_COMPONENT,
    LAYER_REFERENCE,
    LAYER_IMAGE,
    LAYER_STAR,
    LAYER_TRIANGLE,
    LAYER_SUBTRACT,
    LAYER_INTERSECT,
    LAYER_EXCLUDE,
    LAYER_MASK,
    LAYER_REPEAT_GRID,
    LAYER_HORIZONTAL_SCROLL,
    LAYER_VERTICAL_SCROLL,
    LAYER_PANNING_SCROLL,
    LAYER_MAIN_COMPONENT,
    LAYER_OVERRIDDEN_COMPONENT,
    LAYER_LINKED_COMPONENT,
    LAYER_OPEN_MASK,
    LAYER_OPEN_REPEAT_GRID,
    LAYER_OPEN_HORIZONTAL_SCROLL,
    LAYER_OPEN_VERTICAL_SCROLL,
    LAYER_OPEN_PANNING_SCROLL,
    LAYER_OPEN_BOOLEAN,
    LAYER_OPEN_SUBTRACT,
    LAYER_OPEN_INTERSECT,
    LAYER_OPEN_EXCLUDE,
    LAYER_OPEN_MAIN_COMPONENT,
    LAYER_OPEN_COMPONENT,
    LAYER_OPEN_OVERRIDDEN_COMPONENT,
    EYE,
    EYE_CLOSED,
    LOCK,
    TRIGGER_TAP,
    TRIGGER_DRAG,
    TRIGGER_HOVER,
    TRIGGER_TIME,
    TRIGGER_KEYS,
    EXPORT_MARK,
    CLOSE,
    PENCIL,
    STACK_VERTICAL,
    STACK_HORIZONTAL,
    STACK_SPACING_VERTICAL,
    STACK_SPACING_HORIZONTAL,
    MAIN_STATE,
    INSTANCE_STATE,
    OVERRIDDEN_STATE
  };

  /**
   * Returns the icon painting a glyph: grey, blue when checked and light
   * grey when disabled, crisp at any size and scale.
   * @param glyph The glyph to paint.
   */
  const QIcon& get_icon(Glyph glyph);

  /**
   * Returns the icon painting a glyph in a single color.
   * @param glyph The glyph to paint.
   * @param color The color to paint it in.
   */
  QIcon make_icon(Glyph glyph, const QColor& color);

  /**
   * Draws a glyph in its normal color so that what it paints fills a size
   * in device pixels exactly.
   * @param glyph The glyph to paint.
   * @param size The size in device pixels of what the glyph paints.
   * @param ratio The number of device pixels per logical pixel.
   * @return The pixmap of the <i>size</i> at the <i>ratio</i>.
   */
  QPixmap make_fitted_glyph(Glyph glyph, QSize size, double ratio);

  /**
   * Returns the icon listing a node in the layers panel.
   * @param document The document holding the node.
   * @param node The node displayed.
   * @param is_reference Whether the node listed is a reference.
   */
  const QIcon& get_layer_icon(
    const Document& document, const Node& node, bool is_reference);

  /**
   * Returns the icon listing an expanded container in the layers panel.
   * @param document The document holding the node.
   * @param node The container displayed.
   */
  const QIcon& get_open_layer_icon(const Document& document, const Node& node);

  /** Returns the icon of the Pasteboard row in the layers panel. */
  const QIcon& get_pasteboard_icon();

  /**
   * Returns the icon of a kind of node.
   * @param kind The kind of node displayed.
   * @param is_reference Whether the node is a reference.
   */
  const QIcon& get_kind_icon(NodeKind kind, bool is_reference);

  /**
   * Returns the icon of the layers panel's visibility button: a light
   * crossed eye offering to hide a visible node, or the crossed eye of a
   * hidden one.
   * @param is_visible Whether the node is visible.
   */
  const QIcon& get_visibility_icon(bool is_visible);

  /** Returns the icon showing that a node is locked. */
  const QIcon& get_lock_icon();

  /**
   * Returns the icon of the layers panel's Mark for Export button.
   * @param is_marked Whether the node is marked for export.
   */
  const QIcon& get_export_mark_icon(bool is_marked);
}

#endif

#ifndef RELLU_TOOLS_FILE_DROPS_HPP
#define RELLU_TOOLS_FILE_DROPS_HPP
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Tools/ToolContext.hpp"

namespace Rellu {

  /** Lists what files dropped on the canvas fill. */
  enum class FileDropKind : unsigned char {

    /** Images, filling a shape. */
    IMAGE,

    /** Lines of text, filling a text. */
    TEXT
  };

  /**
   * Finds what files dropped on the canvas fill, as Adobe XD does: for text,
   * the editable text under the point; for images, the editable shape under
   * the point, other than a line, holding no children unless it is a
   * compound shape, the outermost compound shape holding an operand, and
   * not of zero size.
   * @param context The context dropped in.
   * @param kind What the files fill.
   * @param position The point in logical units.
   * @return The text or shape, or nil if there is none.
   */
  NodeId find_file_drop_target(
    const ToolContext& context, FileDropKind kind, Point position);

  /**
   * Returns the topmost visible artboard holding a point, the artboard files
   * dropped there go into.
   * @param context The context dropped in.
   * @param position The point in logical units.
   * @return The artboard, or nil if there is none.
   */
  NodeId find_file_drop_artboard(const ToolContext& context, Point position);
}

#endif

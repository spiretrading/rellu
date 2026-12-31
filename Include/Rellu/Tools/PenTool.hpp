#ifndef RELLU_TOOLS_PEN_TOOL_HPP
#define RELLU_TOOLS_PEN_TOOL_HPP
#include <cstddef>
#include <optional>
#include <string>
#include "Rellu/Geometry/Contour.hpp"
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Tools/PathPoints.hpp"
#include "Rellu/Tools/Tool.hpp"

namespace Rellu {

  /**
   * Draws paths as Adobe XD's pen tool does, in the artboard under the first
   * point or on the pasteboard, named Path followed by the next number free
   * and styled by make_default_path_style. A click adds a corner point and a
   * drag adds a smooth point with symmetric handles, of which only the
   * outgoing one follows the pointer while Alt is held; Shift constrains
   * points from the previous point as constrain_drag does and turns
   * handles about their point, keeping their length, to the nearest
   * multiple of fifteen degrees, or to the direction opposite the point's
   * other handle within six degrees of it. While a path is drawn, pressing
   * one of its other points selects it, showing its handles, and dragging
   * moves it, labelled Move Anchor Point, and dragging a handle shown moves
   * it, mirroring the other handle of a point whose handles mirror each
   * other unless Alt is held,
   * labelled Move Control Point, Alt changing nothing else; the next point
   * placed follows the last one. Clicking the first point closes
   * the path, clicking one of its segments adds a point there, with no
   * segment shown to the pointer while one is hovered, and Enter finishes
   * an open path. Escape finishes it too and
   * hands it to the tool named path_edit, or removes it if it has a single
   * point, labelled Cancel Path Drawing; otherwise Escape leaves the
   * container entered, else clears the selection, else returns to the
   * select tool. A double click on a point toggles it
   * between corner and smooth. Points placed snap through the snap
   * service's snap_line, as the end of a line from the previous point that
   * keeps its angle while Shift is held, and a path started while a group is
   * entered goes in that group, as find_drawing_parent finds. With a single
   * path selected, clicking one of its open ends continues it and clicking
   * a segment adds a point. While no path is drawn, the open ends of the
   * last contour of each visible, unlocked path in the container
   * find_drawing_parent finds under the pointer are shown, filled while
   * hovered, and clicking one selects that path and continues it. The first
   * point of a last contour that is closed is such an end too: clicking it
   * opens the contour, removing the segment closing it and centering the
   * path's stroke, and continues it from its last point. Every
   * point is one undoable step, labelled as Adobe XD labels it: Draw Path,
   * Add Anchor Point, Close Path or Convert Point Type, continuing a path
   * is one labelled Extend Path, and abandoning the tool keeps the points
   * placed.
   */
  class PenTool : public Tool {
    public:

      /** The distance in logical units within which a point is hit. */
      static constexpr auto ANCHOR_REACH = 6.0;

      /** The distance in logical units within which a segment is hit. */
      static constexpr auto SEGMENT_REACH = 4.0;

      /** The distance in logical units a press moves before it drags. */
      static constexpr auto DRAG_THRESHOLD = 3.0;

      /** Constructs a PenTool. */
      PenTool() noexcept;

      /**
       * Returns the path being drawn, or nil if none is.
       * @param context The context worked in.
       */
      NodeId get_path(const ToolContext& context) const;

      void press(ToolContext& context, const PointerEvent& event) override;
      void move(ToolContext& context, const PointerEvent& event) override;
      void release(ToolContext& context, const PointerEvent& event) override;
      void double_click(
        ToolContext& context, const PointerEvent& event) override;
      void leave(ToolContext& context) override;
      bool key_press(ToolContext& context, const KeyEvent& event) override;
      void cancel(ToolContext& context) override;
      bool is_busy() const override;
      ToolCursor get_cursor() const override;
      void draw(
        const ToolContext& context, CanvasOverlay& overlay) const override;

    private:
      bool m_is_drawing;
      NodeId m_node;
      std::size_t m_contour;
      bool m_is_reversed;
      std::optional<Anchor> m_tail;
      bool m_is_dragging;
      bool m_is_dragged;
      bool m_is_closing;
      bool m_is_moving;
      bool m_is_linked;
      std::size_t m_anchor;
      std::optional<std::size_t> m_selected;
      std::optional<HandleSide> m_handle;
      Point m_grab;
      Point m_press;
      std::optional<Point> m_hover;
      Qt::KeyboardModifiers m_modifiers;
      bool m_is_over_end;
      bool m_is_over_anchor;

      std::optional<EditablePath> load_drawing(
        const ToolContext& context) const;
      std::optional<EditablePath> load_selected(
        const ToolContext& context) const;
      bool is_over_end(const ToolContext& context, Point position) const;
      bool remove_point(ToolContext& context);
      void edit_closed(ToolContext& context);
      void apply(ToolContext& context, const EditablePath& path,
        const std::string& label);
      void extend(ToolContext& context, const EditablePath& path,
        const AnchorIndex& index);
      void start(ToolContext& context, Point point);
      void drag(ToolContext& context, const PointerEvent& event);
      void move_anchor(ToolContext& context, EditablePath& path,
        const PointerEvent& event);
      void move_control_point(ToolContext& context, EditablePath& path,
        const PointerEvent& event);
      AnchorIndex get_active(const EditablePath& path) const;
      void finish();
  };
}

#endif

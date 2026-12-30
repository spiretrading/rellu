#ifndef RELLU_TOOLS_SELECT_TOOL_HPP
#define RELLU_TOOLS_SELECT_TOOL_HPP
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>
#include "Rellu/Geometry/Color.hpp"
#include "Rellu/Geometry/Path.hpp"
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Tools/ArtboardGuides.hpp"
#include "Rellu/Tools/ArtboardViewport.hpp"
#include "Rellu/Tools/LayoutHandles.hpp"
#include "Rellu/Tools/SelectionBox.hpp"
#include "Rellu/Tools/SelectionHandles.hpp"
#include "Rellu/Tools/Tool.hpp"

namespace Rellu {

  /**
   * Selects, moves, resizes and rotates nodes as Adobe XD's select tool
   * does. A click selects what lies under the pointer at the level of the
   * edit context, a double click on the handle of text in a fixed size
   * frame fits it as SelectionHandles::fit_text does, a double click
   * elsewhere enters a group, hands the text clicked
   * to the tool named text for editing, hands a shape filled with an image
   * clicked away from its outline to the tool named image_edit or hands any
   * other shape clicked to the tool named path_edit, as Enter does for a
   * single selected shape wherever its outline lies, Ctrl
   * selects the deepest node, Shift adds a node, or removes a selected one
   * when released without a drag, a drag moves a copy of the selection
   * while Alt is held and the selection itself otherwise, and a drag over
   * empty canvas
   * draws a marquee. A press on a node that is selected, or whose part under
   * the pointer is, keeps the selection, so a drag moves all of it. While
   * several nodes including an artboard are selected, a press inside that
   * artboard also keeps the selection, and when only artboards are
   * selected, a release without a drag then selects the node clicked. The
   * selection lists nodes in the order they were
   * clicked or reached by the marquee. The pointer hovering a node
   * outlines it, a shape by its own outline and anything else by its box,
   * in grey when it is locked, and outlines in pale blue the child of a
   * hovered group under the pointer, even when the group is selected. The selection
   * is drawn and edited through SelectionHandles, and hidden while a drag
   * moves it, items of a stack dragged within it showing their place in the
   * stack outlined in pink, or a thick pink line where copies dragged with
   * Alt will go, keeping it on the canvas as keep_on_canvas does. A click on
   * the lock badge SelectionHandles shows unlocks its node, labelled
   * Unlock. Arrow
   * keys nudge the selection by NUDGE, or while Shift is held by
   * get_large_nudge from the active artboard, kept on the canvas by
   * keep_on_canvas, except stack items along their stack's direction;
   * consecutive nudges in one direction are one step, labelled Nudge Left,
   * Nudge Right, Nudge Up or Nudge Down. With Alt held the arrow keys
   * resize the selection instead, labelled Resize Nudge Left, Resize Nudge
   * Right, Resize Nudge Up or Resize Nudge Down: by the same distances,
   * measured for a large nudge from the bottom right corner of the node
   * reaching farthest along the arrow, Right and Down growing and Left and
   * Up shrinking it from its right or bottom edge, along a single node's
   * own axis nearest the arrow, laid out
   * responsively, keeping its aspect ratio when locked and no smaller than
   * half a unit, except a line, and not at all for point text or bounds
   * that would leave the canvas. Locked nodes are selected by a
   * click or a marquee but not moved. The part of a node lying outside its
   * artboard is clicked or hovered only while it, or another node of its
   * artboard, is selected, or while it is a child of the container entered.
   * The container entered is outlined four units wide outside its box in
   * translucent blue, green for a repeat grid or grey when locked, unless
   * it is a component or scroll group or shows nothing; the innermost
   * repeat grid, component and scroll group among it and its containers
   * are outlined alike, in green, green and blue, a scroll group around
   * its content, with the edges of its viewport along which it scrolls
   * dashed.
   * A repeat grid or stack selected
   * alone is also edited through LayoutHandles, and a double click enters
   * both a repeat grid and the cell clicked. Stack items dragged make room
   * for each other until dropped, then return to their stack's line,
   * keeping only their new order. Once what is dragged is dropped, it goes
   * onto or off artboards as the history settles it, and the active
   * artboard becomes the one holding the selection. Artboard guides are
   * created, moved and deleted through ArtboardGuides. Each drag is one
   * undoable step.
   */
  class SelectTool : public Tool {
    public:

      /** The distance in logical units a press moves before it drags. */
      static constexpr auto DRAG_THRESHOLD = 3.0;

      /** The distance in logical units within which an outline is hit. */
      static constexpr auto HIT_TOLERANCE = 3.0;

      /** The distance in document units a nudge moves. */
      static constexpr auto NUDGE = 1.0;

      /**
       * The distance in document units a nudge with Shift moves, unless the
       * active artboard shows its square grid.
       */
      static constexpr auto LARGE_NUDGE = 10.0;

      /**
       * The milliseconds after the last nudge that the moved layers' layout
       * visuals stay shown.
       */
      static constexpr auto NUDGE_DISPLAY_DELAY = 800;

      /** Constructs a SelectTool. */
      SelectTool();

      void press(ToolContext& context, const PointerEvent& event) override;
      void move(ToolContext& context, const PointerEvent& event) override;
      void release(ToolContext& context, const PointerEvent& event) override;
      void double_click(
        ToolContext& context, const PointerEvent& event) override;
      void leave(ToolContext& context) override;
      bool key_press(ToolContext& context, const KeyEvent& event) override;
      bool key_release(ToolContext& context, const KeyEvent& event) override;
      void cancel(ToolContext& context) override;
      bool is_busy() const override;
      ToolCursor get_cursor() const override;
      void draw(
        const ToolContext& context, CanvasOverlay& overlay) const override;

    private:
      enum class Gesture : unsigned char {
        NONE,
        PENDING,
        MARQUEE,
        MOVE,
        HANDLE,
        LAYOUT,
        GUIDE,
        VIEWPORT,
        BADGE
      };
      struct CachedBox {
        NodeId m_id;
        std::optional<std::uint64_t> m_revision;
        std::optional<SelectionBox> m_box;
        std::optional<Path> m_outline;
      };
      Gesture m_gesture;
      Point m_press;
      Point m_press_document;
      NodeId m_clicked;
      NodeId m_removed;
      NodeId m_locked_origin;
      NodeId m_badge;
      Point m_pointer;
      bool m_is_marquee_pending;
      std::vector<NodeId> m_nodes;
      std::vector<NodeId> m_originals;
      SelectionBox m_box;
      Point m_delta;
      std::optional<bool> m_is_horizontal;
      bool m_is_applied;
      std::size_t m_drag_depth;
      bool m_is_copied;
      NodeId m_scope;
      std::vector<NodeId> m_stashed;
      std::vector<NodeId> m_stashed_artboards;
      std::vector<NodeId> m_previous_selection;
      std::vector<NodeId> m_previous_artboards;
      Rect m_marquee;
      ToolCursor m_cursor;
      SelectionHandles m_handles;
      LayoutHandles m_layout_handles;
      ArtboardGuides m_guides;
      ArtboardViewport m_viewport;
      NodeId m_inner_hover;
      NodeId m_locked_hover;
      mutable CachedBox m_hover_box;
      mutable CachedBox m_inner_box;
      mutable std::array<CachedBox, 4> m_context_boxes;
      mutable CachedBox m_content_box;
      std::vector<std::pair<NodeId, Rect>> m_stack_origins;
      bool m_is_nudging;
      int m_nudge_count;
      std::shared_ptr<int> m_token;

      const std::optional<SelectionBox>& get_box(const ToolContext& context,
        const NodeId& id, CachedBox& cache) const;
      NodeId resolve_target(ToolContext& context, const NodeId& hit,
        Qt::KeyboardModifiers modifiers, bool is_entering) const;
      void begin_drag(ToolContext& context, const PointerEvent& event);
      void copy(ToolContext& context);
      void uncopy(ToolContext& context);
      void revert(ToolContext& context);
      void record_stack_origins(ToolContext& context);
      void draw_stack_preview(
        const ToolContext& context, CanvasOverlay& overlay) const;
      void update_move(ToolContext& context, const PointerEvent& event);
      void update_marquee(ToolContext& context, const PointerEvent& event);
      void update_hover(ToolContext& context, const PointerEvent& event);
      void resize_nudge(ToolContext& context, std::vector<NodeId> nodes,
        Point direction, Qt::KeyboardModifiers modifiers);
      void drop(ToolContext& context, const PointerEvent& event);
      void finish(ToolContext& context);
      void draw_hover(const ToolContext& context, const NodeId& hover,
        CachedBox& cache, Color color, CanvasOverlay& overlay) const;
      void draw_context(
        const ToolContext& context, CanvasOverlay& overlay) const;
  };
}

#endif

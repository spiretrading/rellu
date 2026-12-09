#ifndef RELLU_TOOLS_ARTBOARD_VIEWPORT_HPP
#define RELLU_TOOLS_ARTBOARD_VIEWPORT_HPP
#include <optional>
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Rendering/CanvasOverlay.hpp"
#include "Rellu/Tools/Tool.hpp"
#include "Rellu/Tools/ToolContext.hpp"

namespace Rellu {

  /**
   * Shows and drags the viewport height of artboards that scroll vertically
   * as Adobe XD does. The selected artboards, or the artboard worked in when
   * no artboard is selected, whose viewport is shorter than the artboard
   * show a dashed line across the artboard at the viewport's bottom. When a
   * single artboard is shown, a tab outside its left edge on that line
   * drags the viewport height by whole units between one and the
   * artboard's height, labelled Viewport Height, a line down the middle of
   * the artboard labelled with the height showing it while dragging.
   * Nothing is shown while the view zooms.
   */
  class ArtboardViewport {
    public:

      /** The width in logical units of the tab. */
      static constexpr auto HANDLE_WIDTH = 20.0;

      /** The height in logical units of the tab. */
      static constexpr auto HANDLE_HEIGHT = 14.0;

      /** The width in logical units of the tab when zoomed out. */
      static constexpr auto SMALL_HANDLE_WIDTH = 14.0;

      /** The height in logical units of the tab when zoomed out. */
      static constexpr auto SMALL_HANDLE_HEIGHT = 8.0;

      /** The opacity of a faded tab. */
      static constexpr auto FADED_OPACITY = 0.1;

      /** The zoom below which the tab is small. */
      static constexpr auto SMALL_HANDLE_ZOOM = 0.33;

      /** Constructs ArtboardViewport with no drag in progress. */
      ArtboardViewport();

      /**
       * Returns the artboard whose tab is shown, or nil if none.
       * @param context The context worked in.
       */
      NodeId get_artboard(const ToolContext& context) const;

      /**
       * Returns the tab's rectangle in logical units, if it is shown.
       * @param context The context worked in.
       */
      std::optional<Rect> get_handle(const ToolContext& context) const;

      /**
       * Returns the pointer shown over the tab.
       * @param context The context worked in.
       * @param position The pointer's position in logical units.
       * @return The pointer, or <code>std::nullopt</code> if the tab is not
       *         there.
       */
      std::optional<ToolCursor> hover(
        const ToolContext& context, Point position) const;

      /**
       * Starts dragging the tab if a press lands on it.
       * @param context The context worked in.
       * @param event The press.
       * @return <code>true</code> iff the tab is dragged.
       */
      bool press(ToolContext& context, const PointerEvent& event);

      /**
       * Drags the tab.
       * @param context The context worked in.
       * @param event The move.
       */
      void move(ToolContext& context, const PointerEvent& event);

      /**
       * Ends the drag.
       * @param context The context worked in.
       */
      void release(ToolContext& context);

      /**
       * Abandons the drag, reverting what it changed.
       * @param context The context worked in.
       */
      void cancel(ToolContext& context);

      /** Returns <code>true</code> iff the tab is dragged. */
      bool is_busy() const;

      /**
       * Draws the viewport lines, the tab and, while dragging, the height.
       * @param context The context worked in.
       * @param overlay The overlay to draw into.
       * @param faded The artboard whose tab is faded, as while one of its
       *        horizontal guides is dragged, or nil.
       */
      void draw(const ToolContext& context, CanvasOverlay& overlay,
        const NodeId& faded = NodeId()) const;

    private:
      NodeId m_artboard;
      Point m_press;
      double m_initial;
      bool m_is_applied;
  };
}

#endif

#ifndef RELLU_TOOLS_TOOL_CONTEXT_HPP
#define RELLU_TOOLS_TOOL_CONTEXT_HPP
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/RichText.hpp"
#include "Rellu/Commands/StackCommands.hpp"
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Geometry/Matrix.hpp"
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Geometry/Size.hpp"
#include "Rellu/Model/Subscription.hpp"
#include "Rellu/Tools/AnchorIndex.hpp"
#include "Rellu/Tools/ArtboardTitles.hpp"
#include "Rellu/Tools/FlowLabels.hpp"
#include "Rellu/Tools/GridSettings.hpp"
#include "Rellu/Tools/GuideSettings.hpp"
#include "Rellu/Tools/HitTester.hpp"
#include "Rellu/Tools/SnapService.hpp"

namespace Rellu {

  /** Changes the view of the canvas at the request of a tool. */
  struct ViewNavigator {

    /** Zooms by a factor about a point given in logical units. */
    std::function<void (double factor, Point center)> m_zoom;

    /** Zooms and centers the view on a region in document space. */
    std::function<void (const Rect& region)> m_zoom_to;

    /** Moves the view by a translation in logical units. */
    std::function<void (Point delta)> m_pan;
  };

  /**
   * What tools work with: the editing state of a document, the services
   * finding and snapping nodes, and the view of the canvas, whose logical
   * units are the canvas widget's.
   */
  class ToolContext {
    public:

      /**
       * Constructs a ToolContext viewing the document unscaled, snapping
       * with SmartGuides.
       * @param editor The editing state, which must outlive this ToolContext.
       * @param hit_tester The hit tester of the <i>editor</i>'s document,
       *        which must outlive this ToolContext.
       * @param titles The artboard titles, which must outlive this
       *        ToolContext.
       */
      ToolContext(
        Editor& editor, HitTester& hit_tester, ArtboardTitles& titles);

      /** Returns the editing state. */
      Editor& get_editor() const;

      /** Returns the document edited. */
      Document& get_document() const;

      /** Returns the hit tester. */
      HitTester& get_hit_tester() const;

      /** Returns the artboard titles laid out in the current view. */
      ArtboardTitles& get_titles() const;

      /** Returns the labels naming the document's flows. */
      FlowLabels& get_flow_labels() const;

      /** Returns the snap service. */
      SnapService& get_snap_service() const;

      /**
       * Sets the snap service.
       * @param service The service, which must outlive its use.
       */
      void set_snap_service(SnapService& service);

      /** Returns the function measuring text. */
      const TextMeasurer& get_text_measurer() const;

      /**
       * Sets the function measuring text.
       * @param measurer The function measuring text.
       */
      void set_text_measurer(TextMeasurer measurer);

      /**
       * Returns the bounds the tools measured with the function measuring
       * text, to use again until the nodes they cover are modified.
       */
      BoundsCache& get_bounds_cache() const;

      /** Returns the locale written in rich text copied from text. */
      const RichTextLocale& get_rich_text_locale() const;

      /**
       * Sets the locale written in rich text copied from text.
       * @param locale The locale.
       */
      void set_rich_text_locale(RichTextLocale locale);

      /**
       * Returns the function finding the weight and slant of fonts written
       * in rich text copied from text.
       */
      const RichTextFaceFinder& get_rich_text_face_finder() const;

      /**
       * Sets the function finding the weight and slant of fonts written in
       * rich text copied from text.
       * @param finder The function.
       */
      void set_rich_text_face_finder(RichTextFaceFinder finder);

      /**
       * Returns the function encoding characters of rich text copied from
       * text in code pages.
       */
      const RichTextEncoder& get_rich_text_encoder() const;

      /**
       * Sets the function encoding characters of rich text copied from text
       * in code pages.
       * @param encoder The function.
       */
      void set_rich_text_encoder(RichTextEncoder encoder);

      /** Returns the transform from document space to logical units. */
      const Matrix& get_view() const;

      /** Returns the number of pixels per logical unit. */
      double get_scale() const;

      /** Returns the size of the view in logical units. */
      Size get_size() const;

      /**
       * Sets the view, laying out the artboard titles again.
       * @param view The invertible transform from document space to logical
       *        units.
       * @param scale The number of pixels per logical unit.
       * @param size The size of the view in logical units.
       */
      void set_view(const Matrix& view, double scale, Size size);

      /** Returns the number of logical units per document unit. */
      double get_zoom() const;

      /**
       * Maps a point from logical units to document space.
       * @param point The point in logical units.
       */
      Point to_document(Point point) const;

      /**
       * Maps a point from document space to logical units.
       * @param point The point in document space.
       */
      Point to_view(Point point) const;

      /**
       * Sets the navigator changing the view, which otherwise changes only
       * this ToolContext's view.
       * @param navigator The navigator.
       */
      void set_navigator(ViewNavigator navigator);

      /**
       * The type of function running a task later and then redrawing.
       * @param milliseconds The delay in milliseconds.
       * @param task The task.
       */
      using Scheduler =
        std::function<void (int milliseconds, std::function<void ()> task)>;

      /**
       * Sets the function running tasks later, without which they never
       * run.
       * @param scheduler The function.
       */
      void set_scheduler(Scheduler scheduler);

      /**
       * Runs a task later through the scheduler, if any.
       * @param milliseconds The delay in milliseconds.
       * @param task The task.
       */
      void schedule(int milliseconds, std::function<void ()> task) const;

      /** Returns the nodes the canvas draws floating. */
      const std::vector<NodeId>& get_floating() const;

      /**
       * Sets the nodes the canvas draws floating over it, translucent, as
       * Adobe XD draws the stack items dragged.
       * @param ids The nodes.
       */
      void set_floating(std::vector<NodeId> ids);

      /**
       * Zooms the view by a factor about a point.
       * @param factor The factor multiplying the zoom.
       * @param center The point in logical units that stays in place.
       */
      void zoom(double factor, Point center);

      /**
       * Zooms and centers the view so that a region is visible.
       * @param region The region in document space.
       */
      void zoom_to(const Rect& region);

      /**
       * Moves the view.
       * @param delta The translation in logical units.
       */
      void pan(Point delta);

      /**
       * Asks for a tool to become active once the event being handled is
       * done.
       * @param name The name of the tool.
       */
      void request_tool(std::string name);

      /** Returns and clears the name of the tool requested, if any. */
      std::optional<std::string> take_tool_request();

      /**
       * Hands the press or key press being handled to the tool requested.
       */
      void pass_event();

      /**
       * Returns and clears whether the event being handled goes to the tool
       * requested.
       */
      bool take_passed_event();

      /**
       * Hands the anchors to select to the next tool editing a path's
       * points.
       * @param node The path.
       * @param anchors The anchors to select.
       */
      void hand_anchors(const NodeId& node, std::vector<AnchorIndex> anchors);

      /**
       * Returns and clears the anchors handed for a path.
       * @param node The path.
       * @return The anchors handed for the path, or none.
       */
      std::vector<AnchorIndex> take_anchors(const NodeId& node);

      /**
       * Steps out of editing as Adobe XD's Escape does: leaves the container
       * entered, and the repeat grid holding it, selecting what was left,
       * or else clears the selection and the active artboard, or else asks
       * for the select tool.
       * @return <code>true</code> iff the container was left or the
       *         selection cleared.
       */
      bool cancel_editing();

      /** Lays out the artboard titles again, as when the document changes. */
      void update_titles();

      /**
       * Returns the number of changes published by the document and of
       * functions measuring text set since this ToolContext was constructed.
       */
      std::uint64_t get_revision() const;

      /** Returns how artboard guides are shown. */
      const GuideSettings& get_guide_settings() const;

      /**
       * Sets how artboard guides are shown.
       * @param settings The settings.
       */
      void set_guide_settings(GuideSettings settings);

      /** Returns how the design grids of artboards are shown. */
      const GridSettings& get_grid_settings() const;

      /**
       * Sets how the design grids of artboards are shown.
       * @param settings The settings.
       */
      void set_grid_settings(GridSettings settings);

      /**
       * Returns the guide being dragged, drawn by the tool dragging it in
       * place of where the document has it, or none.
       */
      const std::optional<GuideReference>& get_dragged_guide() const;

      /**
       * Sets the guide being dragged.
       * @param guide The guide, or none.
       */
      void set_dragged_guide(std::optional<GuideReference> guide);

      /**
       * Returns the padding side whose field has the keyboard focus, ALL for
       * every side, or none.
       */
      const std::optional<PaddingSide>& get_focused_padding() const;

      /**
       * Sets the padding side whose field has the keyboard focus.
       * @param side The side, or none.
       */
      void set_focused_padding(std::optional<PaddingSide> side);

      /**
       * Returns whether the gaps of a repeat grid are pointed out while it is
       * resized.
       */
      bool is_padding_hint_enabled() const;

      /**
       * Sets whether the gaps of a repeat grid are pointed out while it is
       * resized, off unless set.
       * @param is_enabled Whether the gaps are pointed out.
       */
      void set_padding_hint_enabled(bool is_enabled);

      /**
       * Sets the function called once the gaps no longer need pointing out.
       * @param handler The function.
       */
      void set_padding_hint_handler(std::function<void ()> handler);

      /**
       * Stops pointing out the gaps of a repeat grid for good, as when the
       * user drags one.
       */
      void dismiss_padding_hint();

      /** Returns <code>true</code> iff the view is zooming. */
      bool is_zooming() const;

      /**
       * Sets whether the view is zooming.
       * @param is_zooming Whether the view is zooming.
       */
      void set_zooming(bool is_zooming);

    private:
      Editor* m_editor;
      HitTester* m_hit_tester;
      ArtboardTitles* m_titles;
      std::unique_ptr<FlowLabels> m_flow_labels;
      std::unique_ptr<SnapService> m_default_snap_service;
      SnapService* m_snap_service;
      TextMeasurer m_measurer;
      RichTextLocale m_rich_text_locale;
      RichTextFaceFinder m_rich_text_face_finder;
      RichTextEncoder m_rich_text_encoder;
      Matrix m_view;
      Matrix m_inverse;
      double m_scale;
      Size m_size;
      ViewNavigator m_navigator;
      Scheduler m_scheduler;
      std::vector<NodeId> m_floating;
      std::optional<std::string> m_tool_request;
      bool m_is_event_passed;
      NodeId m_handed_path;
      std::vector<AnchorIndex> m_handed_anchors;
      std::uint64_t m_revision;
      mutable BoundsCache m_bounds_cache;
      GuideSettings m_guide_settings;
      GridSettings m_grid_settings;
      std::optional<GuideReference> m_dragged_guide;
      std::optional<PaddingSide> m_focused_padding;
      bool m_is_padding_hint_enabled;
      std::function<void ()> m_padding_hint_handler;
      bool m_is_zooming;
      Subscription m_subscription;

      ToolContext(const ToolContext&) = delete;
      ToolContext& operator =(const ToolContext&) = delete;
  };
}

#endif

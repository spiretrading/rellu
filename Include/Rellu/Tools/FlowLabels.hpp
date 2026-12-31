#ifndef RELLU_TOOLS_FLOW_LABELS_HPP
#define RELLU_TOOLS_FLOW_LABELS_HPP
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include <QImage>
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Rendering/CanvasOverlay.hpp"

namespace Rellu {
  class ToolContext;

  /**
   * The labels naming the document's flows above the artboards they start
   * on, at a fixed size on screen in every mode, as Adobe XD draws them.
   * Focusing a flow selects the artboards it reaches and shows its label in
   * blue for as long as they stay selected.
   */
  class FlowLabels {
    public:

      /** Constructs FlowLabels with no flow focused. */
      FlowLabels() = default;

      /**
       * Returns the region in logical units of the label naming the flow
       * starting on an artboard, or <code>std::nullopt</code> if none does.
       * @param context The context worked in.
       * @param artboard The artboard.
       */
      std::optional<Rect> get_label(
        const ToolContext& context, const NodeId& artboard) const;

      /**
       * Finds the flow whose label is at a position.
       * @param context The context worked in.
       * @param position The position in logical units.
       * @return The artboard the flow starts on, or nil if there is none.
       */
      NodeId find(const ToolContext& context, Point position) const;

      /**
       * Returns <code>true</code> iff the flow starting on an artboard is
       * focused.
       * @param context The context worked in.
       * @param artboard The artboard.
       */
      bool is_focused(
        const ToolContext& context, const NodeId& artboard) const;

      /**
       * Focuses the flow starting on an artboard, selecting the artboards
       * it reaches.
       * @param context The context worked in.
       * @param artboard The artboard.
       */
      void focus(ToolContext& context, const NodeId& artboard);

      /**
       * Draws the labels in view.
       * @param context The context worked in.
       * @param overlay The overlay to draw into.
       */
      void draw(const ToolContext& context, CanvasOverlay& overlay);

    private:
      NodeId m_focused;
      std::vector<NodeId> m_selection;
      std::unordered_map<std::string, std::shared_ptr<const QImage>> m_images;

      FlowLabels(const FlowLabels&) = delete;
      FlowLabels& operator =(const FlowLabels&) = delete;
      std::shared_ptr<const QImage> get_image(
        const std::string& name, bool is_focused, double scale);
  };
}

#endif

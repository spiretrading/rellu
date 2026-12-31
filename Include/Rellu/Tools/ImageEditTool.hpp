#ifndef RELLU_TOOLS_IMAGE_EDIT_TOOL_HPP
#define RELLU_TOOLS_IMAGE_EDIT_TOOL_HPP
#include <memory>
#include <optional>
#include <string>
#include <QImage>
#include "Rellu/Geometry/Matrix.hpp"
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/Shape.hpp"
#include "Rellu/Rendering/ImageSource.hpp"
#include "Rellu/Tools/SelectionBox.hpp"
#include "Rellu/Tools/Tool.hpp"

namespace Rellu {

  /**
   * Tests whether the image filling a node can be edited in place: the node
   * is a visible, unlocked shape filled with an image and is no operand of a
   * compound shape.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  bool is_image_editable(const Document& document, const NodeId& id);

  /**
   * Places the image filling the selected shape within it, as Adobe XD does
   * after Enter or a double click. The whole image shows translucent behind
   * the shape in a frame with handles. Dragging the image moves it, a handle
   * scales it, keeping its proportions while Shift is held, for an image
   * covering its shape and for a shape whose proportions are locked, about
   * its center while Alt is held, and mirrors it when dragged past the
   * opposite side. The image snaps to the shape through the context's snap
   * service unless Ctrl is held, and the arrow keys nudge it. Escape, a press
   * outside the image and any other change of the shape or of the selection
   * return to the tool named select, which receives the press. Each edit is
   * one undoable step.
   */
  class ImageEditTool : public Tool {
    public:

      /** The distance in logical units a press moves before it drags. */
      static constexpr auto DRAG_THRESHOLD = 3.0;

      /** The distance in document units a nudge moves. */
      static constexpr auto NUDGE = 1.0;

      /** The distance in document units a nudge with Shift moves. */
      static constexpr auto LARGE_NUDGE = 10.0;

      /**
       * The milliseconds after an arrow key during which the guides showing
       * what the image lines up with stay shown.
       */
      static constexpr auto NUDGE_DISPLAY_DELAY = 800;

      /** The smallest scale given to an image. */
      static constexpr auto MINIMUM_SCALE = 0.001;

      /** The opacity of the image shown behind the shape. */
      static constexpr auto GHOST_OPACITY = 0.5;

      /** The largest side in pixels of the image shown behind the shape. */
      static constexpr auto GHOST_SIZE = 2048;

      /** Constructs an ImageEditTool. */
      ImageEditTool();

      /**
       * Returns the box framing the whole image, or none if the selection
       * has no image to edit.
       * @param context The context worked in.
       */
      std::optional<SelectionBox> get_box(const ToolContext& context) const;

      void press(ToolContext& context, const PointerEvent& event) override;
      void move(ToolContext& context, const PointerEvent& event) override;
      void release(ToolContext& context, const PointerEvent& event) override;
      void double_click(
        ToolContext& context, const PointerEvent& event) override;
      void leave(ToolContext& context) override;
      bool key_press(ToolContext& context, const KeyEvent& event) override;
      bool key_release(ToolContext& context, const KeyEvent& event) override;
      void cancel(ToolContext& context) override;
      bool update(ToolContext& context) override;
      bool is_busy() const override;
      ToolCursor get_cursor() const override;
      void draw(
        const ToolContext& context, CanvasOverlay& overlay) const override;

    private:
      enum class Gesture : unsigned char {
        NONE,
        PENDING,
        DRAG
      };
      struct Target {
        NodeId m_node;
        Shape m_shape;
        Matrix m_transform;
        double m_opacity;
      };
      struct Placement {
        Target m_target;
        std::shared_ptr<const ImageSource> m_image;
        Matrix m_transform;
        Rect m_default;
        Rect m_frame;
        bool m_is_proportional;
      };
      std::optional<Target> m_target;
      Gesture m_gesture;
      std::optional<Placement> m_base;
      std::optional<Handle> m_handle;
      std::optional<Handle> m_hover;
      double m_angle;
      Point m_press;
      Point m_press_document;
      bool m_is_applied;
      int m_nudge_count;
      std::shared_ptr<int> m_token;
      mutable std::shared_ptr<const ImageSource> m_ghost_source;
      mutable std::shared_ptr<const QImage> m_ghost;

      std::optional<Target> find_target(const ToolContext& context) const;
      std::optional<Placement> load(const ToolContext& context) const;
      std::shared_ptr<const QImage> get_ghost(
        const std::shared_ptr<const ImageSource>& image) const;
      void drag_image(ToolContext& context, const PointerEvent& event);
      void drag_handle(ToolContext& context, const PointerEvent& event);
      void nudge(ToolContext& context, int key, bool is_large);
      void show_guides(ToolContext& context, const Rect& bounds);
      void apply(ToolContext& context, const Placement& placement,
        const Rect& frame, std::string label);
      void finish(ToolContext& context);
      void exit(ToolContext& context);
  };
}

#endif

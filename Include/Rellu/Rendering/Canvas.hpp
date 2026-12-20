#ifndef RELLU_RENDERING_CANVAS_HPP
#define RELLU_RENDERING_CANVAS_HPP
#include <functional>
#include <optional>
#include <QRhiWidget>
#include <QTimer>
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Rendering/CanvasRenderer.hpp"
#include "Rellu/Rendering/DeviceRecovery.hpp"
#include "Rellu/Rendering/ScreenProfile.hpp"

namespace Rellu {

  /**
   * Renders the design surface using the GPU, again once the GPU has failed.
   */
  class Canvas : public QRhiWidget {
    public:

      /**
       * Constructs a Canvas.
       * @param parent The parent widget.
       */
      explicit Canvas(QWidget* parent = nullptr);

      /**
       * Constructs a Canvas.
       * @param recovery Decides when to draw again after the GPU fails.
       * @param parent The parent widget.
       */
      explicit Canvas(DeviceRecovery recovery, QWidget* parent = nullptr);

      /** Returns the renderer drawing the canvas. */
      CanvasRenderer& get_renderer();

      /**
       * Returns the region Adobe XD treats as the canvas, in logical pixels
       * relative to this widget, by default the widget's own rect.
       */
      Rect get_view_region() const;

      /**
       * Sets the region Adobe XD treats as the canvas, which may extend
       * past the widget by less than a logical pixel.
       * @param region The region in logical pixels relative to this widget,
       *        or none for the widget's own rect.
       */
      virtual void set_view_region(const std::optional<Rect>& region);

      /**
       * Returns <code>true</code> iff the colors drawn are converted from
       * sRGB to the profile of the canvas's screen.
       */
      bool is_color_managed() const;

      /**
       * Sets whether the colors drawn are converted from sRGB to the profile
       * of the canvas's screen, which is read again when the canvas shows,
       * moves to another screen or its window is activated, drawing again
       * when the conversion changes. Nothing is converted for a screen
       * whose profile is sRGB or unknown.
       * @param is_color_managed <code>true</code> iff colors are converted.
       */
      void set_color_managed(bool is_color_managed);

      /**
       * Sets how the profile of the canvas's screen is read, by default with
       * read_screen_profile, reading it again.
       * @param reader The function reading the profile.
       */
      void set_profile_reader(ScreenProfileReader reader);

      /**
       * Sets the function called when the conversion of the colors drawn
       * changes, the renderer then holding the new conversion.
       * @param handler The function.
       */
      void set_conversion_handler(std::function<void ()> handler);

    protected:
      bool event(QEvent* event) override;
      void initialize(QRhiCommandBuffer* buffer) override;
      void render(QRhiCommandBuffer* buffer) override;
      void releaseResources() override;

    private:
      CanvasRenderer m_renderer;
      QRhi* m_rhi;
      bool m_has_failed;
      DeviceRecovery m_recovery;
      QTimer m_retry_timer;
      std::optional<Rect> m_view_region;
      bool m_is_color_managed;
      ScreenProfileReader m_profile_reader;
      std::function<void ()> m_conversion_handler;
      std::optional<DisplayProfile> m_profile;

      void update_conversion();
  };
}

#endif

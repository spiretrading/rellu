#ifndef RELLU_TOOLS_ZOOM_ANIMATION_HPP
#define RELLU_TOOLS_ZOOM_ANIMATION_HPP

namespace Rellu {

  /**
   * Animates the zoom of the canvas as Adobe XD animates zooming with the
   * mouse wheel: each change of the target zooms from the zoom shown to the
   * target over FRAMES frames of the display, in equal steps of the zoom's
   * logarithm.
   */
  class ZoomAnimation {
    public:

      /** The number of frames a change of the target is animated over. */
      static constexpr auto FRAMES = 7;

      /** The factor one notch of the mouse wheel zooms by. */
      static constexpr auto NOTCH_FACTOR = 1.3;

      /**
       * The rotation of one notch of the mouse wheel, in eighths of a
       * degree.
       */
      static constexpr auto NOTCH = 120.0;

      /**
       * Returns the factor a rotation of the mouse wheel zooms by.
       * @param delta The rotation in eighths of a degree, positive to zoom in.
       */
      static double get_wheel_factor(double delta);

      /**
       * Returns the smallest of Adobe XD's preset zooms above a zoom, or the
       * zoom when none is above it.
       * @param zoom The zoom.
       */
      static double get_next_preset(double zoom);

      /**
       * Returns the largest of Adobe XD's preset zooms below a zoom, or the
       * zoom when none is below it.
       * @param zoom The zoom.
       */
      static double get_previous_preset(double zoom);

      /** Constructs an idle ZoomAnimation. */
      ZoomAnimation();

      /** Returns <code>true</code> iff the target is not yet reached. */
      bool is_active() const;

      /** Returns the zoom animated toward. */
      double get_target() const;

      /**
       * Multiplies the target by a factor, starting from the zoom shown when
       * idle, keeping it between MINIMUM_ZOOM and MAXIMUM_ZOOM, and animates
       * from the zoom shown to the new target.
       * @param zoom The zoom shown.
       * @param factor The factor to zoom by.
       * @return <code>true</code> iff the target changed.
       */
      bool zoom(double zoom, double factor);

      /**
       * Sets the target to the next preset above it, starting from the zoom
       * shown when idle, and animates from the zoom shown to the new target.
       * @param zoom The zoom shown.
       * @return <code>true</code> iff the target changed.
       */
      bool zoom_in(double zoom);

      /**
       * Sets the target to the previous preset below it, starting from the
       * zoom shown when idle, and animates from the zoom shown to the new
       * target.
       * @param zoom The zoom shown.
       * @return <code>true</code> iff the target changed.
       */
      bool zoom_out(double zoom);

      /**
       * Returns the zoom shown at a time since the target last changed,
       * stopping the animation once the target is reached.
       * @param frame The time in frames of the display, the first frame shown
       *        being frame 1.
       * @return The zoom to show.
       */
      double step(double frame);

      /** Stops animating. */
      void stop();

    private:
      double m_origin;
      double m_target;
      bool m_is_active;

      double get_start(double zoom) const;
      bool animate(double zoom, double target);
  };
}

#endif

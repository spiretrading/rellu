#ifndef RELLU_UI_COLOR_PICKER_HPP
#define RELLU_UI_COLOR_PICKER_HPP
#include <functional>
#include <memory>
#include <vector>
#include <QComboBox>
#include <QCursor>
#include <QFrame>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPointF>
#include <QRect>
#include <QWidget>
#include "Rellu/Geometry/Color.hpp"
#include "Rellu/Model/Resources.hpp"
#include "Rellu/Model/Style.hpp"
#include "Rellu/Rendering/DisplayProfile.hpp"

namespace Rellu {

  /** Lists the ways the color picker shows a color's value. */
  enum class ColorModel : unsigned char {

    /** A hexadecimal #RRGGBB value. */
    HEX,

    /** Red, green and blue components from 0 to 255. */
    RGB,

    /** Hue in degrees, saturation and brightness in percent. */
    HSB
  };

  /**
   * Adobe XD's color picker popup: a fill type dropdown, a gradient bar for
   * gradient fills, a saturation and brightness square, hue and alpha
   * sliders, the value fields of a color model, the opacity, an eyedropper,
   * a button adding the color to the document's assets and the document's
   * color swatches. It edits a Fill, a solid fill when gradients are not
   * offered, reporting every change as the user makes it. An image fill is
   * shown as a white solid color, which a change replaces.
   */
  class ColorPicker : public QFrame {
    public:

      /**
       * The type of function called as the user changes the fill.
       * @param fill The fill.
       */
      using ChangeHandler = std::function<void (const Fill& fill)>;

      /**
       * The type of function called when the user adds the color edited to
       * the color swatches.
       * @param color The color.
       */
      using AddHandler = std::function<void (const Color& color)>;

      /** The type of function called when the picker closes. */
      using CloseHandler = std::function<void ()>;

      /**
       * The type of function called as the user changes the color model.
       * @param model The color model.
       */
      using ModelHandler = std::function<void (ColorModel model)>;

      /** Lists the events of a press outside the picker. */
      enum class CanvasEvent : unsigned char {

        /** The press. */
        PRESS,

        /** A move while pressed. */
        MOVE,

        /** The release. */
        RELEASE
      };

      /**
       * The type of function handling a press outside the picker, such as
       * on a gradient's handles on the canvas, while the picker is open.
       * @param event The event.
       * @param position The pointer's position in global coordinates.
       * @return <code>true</code> iff a press is handled, the picker then
       *         staying open and the following moves and release going to
       *         the function.
       */
      using CanvasHandler =
        std::function<bool (CanvasEvent event, QPointF position)>;

      /**
       * The type of function handling a key other than Tab pressed while
       * the picker is open and none of its fields has focus, such as on a
       * gradient's handles on the canvas.
       * @param event The key event.
       * @return <code>true</code> iff the key is handled.
       */
      using KeyHandler = std::function<bool (const QKeyEvent& event)>;

      /**
       * The type of function giving the pointer shown outside the picker,
       * such as over a gradient's handles on the canvas.
       * @param position The pointer's position in global coordinates.
       * @return The pointer.
       */
      using PointerHandler = std::function<QCursor (QPointF position)>;

      /**
       * Constructs a ColorPicker editing a black solid fill.
       * @param parent The parent widget.
       */
      explicit ColorPicker(QWidget* parent = nullptr);

      /** Returns the fill edited. */
      const Fill& get_fill() const;

      /**
       * Sets the fill edited without reporting a change.
       * @param fill The fill.
       */
      void set_fill(const Fill& fill);

      /** Returns the color being edited: the solid color or selected stop. */
      Color get_color() const;

      /**
       * Changes the color being edited as the user would, reporting the
       * change.
       * @param color The color.
       */
      void apply_color(const Color& color);

      /**
       * Changes the type of fill as the user would with the dropdown,
       * reporting the change.
       * @param index The index among Solid Color, Linear Gradient, Radial
       *        Gradient and Angular Gradient.
       */
      void apply_type(int index);

      /**
       * Changes the fill edited, reporting the change.
       * @param fill The fill.
       */
      void apply_fill(const Fill& fill);

      /**
       * Sets the function handling presses outside the picker.
       * @param handler The function.
       */
      void set_canvas_handler(CanvasHandler handler);

      /**
       * Sets the function handling keys other than Tab pressed while none
       * of the picker's fields has focus, as after a press outside the
       * picker.
       * @param handler The function.
       */
      void set_key_handler(KeyHandler handler);

      /**
       * Sets the function giving the pointer shown outside the picker.
       * @param handler The function.
       */
      void set_pointer_handler(PointerHandler handler);

      /** Returns whether gradient fills are offered. */
      bool is_gradient_enabled() const;

      /**
       * Sets whether gradient fills are offered, the fill type dropdown
       * being shown only when they are.
       * @param is_enabled Whether gradients are offered.
       */
      void set_gradient_enabled(bool is_enabled);

      /** Returns the index of the gradient stop being edited. */
      int get_stop() const;

      /**
       * Selects the gradient stop being edited.
       * @param index The stop's index.
       */
      void set_stop(int index);

      /** Returns the color model of the value fields. */
      ColorModel get_model() const;

      /**
       * Sets the color model of the value fields.
       * @param model The color model.
       */
      void set_model(ColorModel model);

      /**
       * Changes the color model as the user would, reporting the change.
       * @param model The color model.
       */
      void apply_model(ColorModel model);

      /**
       * Sets the function called as the user changes the color model.
       * @param handler The function.
       */
      void set_model_handler(ModelHandler handler);

      /**
       * Sets the color swatches listed after the add button.
       * @param swatches The colors in the order listed.
       */
      void set_swatches(std::vector<Color> swatches);

      /**
       * Returns the conversion of the colors shown to a display's colors, or
       * null.
       */
      const std::shared_ptr<const DisplayConversion>&
        get_display_conversion() const;

      /**
       * Sets the conversion of the colors shown to a display's colors, which
       * converts the square, the sliders, the gradient bar and the swatches
       * but not the values.
       * @param conversion The conversion, or null to show colors as they
       *        are.
       */
      void set_display_conversion(
        std::shared_ptr<const DisplayConversion> conversion);

      /**
       * Sets the function called as the user changes the fill.
       * @param handler The function.
       */
      void set_change_handler(ChangeHandler handler);

      /**
       * Sets the function called when the user adds the color edited to the
       * color swatches, the add button being enabled only while there is
       * one.
       * @param handler The function.
       */
      void set_add_handler(AddHandler handler);

      /**
       * Sets the function called when the picker closes.
       * @param handler The function.
       */
      void set_close_handler(CloseHandler handler);

      /**
       * Shows the picker as a popup to the left of a rectangle, vertically
       * centered on it as far as the screen allows.
       * @param anchor The rectangle in global coordinates.
       */
      void popup(const QRect& anchor);

      /** Starts picking a color from the screen, as the eyedropper does. */
      void pick_from_screen();

    protected:
      void hideEvent(QHideEvent* event) override;
      void mousePressEvent(QMouseEvent* event) override;
      void mouseMoveEvent(QMouseEvent* event) override;
      void mouseReleaseEvent(QMouseEvent* event) override;
      void keyPressEvent(QKeyEvent* event) override;

    private:
      class SaturationSquare;
      class ChannelSlider;
      class GradientBar;
      Fill m_fill;
      int m_stop;
      double m_hue;
      double m_saturation;
      double m_value;
      double m_alpha;
      bool m_is_gradient_enabled;
      bool m_is_picking;
      bool m_is_updating;
      bool m_is_canvas_dragging;
      ColorModel m_model;
      std::vector<Color> m_swatches;
      std::shared_ptr<const DisplayConversion> m_conversion;
      ChangeHandler m_change_handler;
      AddHandler m_add_handler;
      CloseHandler m_close_handler;
      ModelHandler m_model_handler;
      CanvasHandler m_canvas_handler;
      KeyHandler m_key_handler;
      PointerHandler m_pointer_handler;
      QComboBox* m_type;
      GradientBar* m_bar;
      SaturationSquare* m_square;
      ChannelSlider* m_hue_slider;
      ChannelSlider* m_alpha_slider;
      QComboBox* m_model_box;
      QLineEdit* m_hex;
      std::vector<QLineEdit*> m_components;
      QLineEdit* m_opacity;
      QWidget* m_swatch_row;
      QWidget* m_add;

      void load_color();
      void set_hsv(double hue, double saturation, double value, double alpha);
      void store_color();
      void write_color(const Color& color);
      void update_fields();
      void update_type();
      void rebuild_swatches();
      void report();
      void commit_fields();
      bool handle_key(QKeyEvent& event);
  };

  /**
   * Returns the stops Adobe XD gives a solid color turned into a gradient:
   * the color, then the color at half its red, green and blue values.
   * @param color The solid color.
   */
  std::vector<GradientStop> make_default_stops(const Color& color);

  /**
   * Lets the user click anywhere on the screens to sample a pixel's color,
   * Escape cancelling.
   * @param handler The function called with the color sampled, or not at
   *        all if the user cancels.
   * @param cancel The function called if the user cancels.
   */
  void pick_screen_color(std::function<void (const Color& color)> handler,
    std::function<void ()> cancel = {});
}

#endif

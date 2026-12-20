#ifndef RELLU_UI_DISPLAY_COLORS_HPP
#define RELLU_UI_DISPLAY_COLORS_HPP
#include <functional>
#include <QColor>
#include <QPainter>
#include <QRectF>
#include "Rellu/Rendering/DisplayProfile.hpp"

namespace Rellu {

  /**
   * Returns a document's color as a display shows it.
   * @param color The sRGB color, whose alpha is kept.
   * @param conversion The conversion to the display's colors, or null to
   *        show colors as they are.
   */
  QColor to_display(const QColor& color, const DisplayConversion* conversion);

  /**
   * Paints a document's colors as a display shows them, converting what is
   * painted as a whole, so that gradients are blended before they are
   * converted.
   * @param painter The painter of the device painted on.
   * @param bounds The area painted, in the painter's coordinates.
   * @param conversion The conversion to the display's colors, or null to
   *        paint colors as they are.
   * @param paint The function painting the area with a painter in the same
   *        coordinates.
   */
  void paint_for_display(QPainter& painter, const QRectF& bounds,
    const DisplayConversion* conversion,
    const std::function<void (QPainter& painter)>& paint);
}

#endif

#include <cmath>
#include <QImage>
#include <QPaintDevice>
#include "Rellu/Ui/DisplayColors.hpp"

using namespace Rellu;

QColor Rellu::to_display(
    const QColor& color, const DisplayConversion* conversion) {
  if(!conversion || !color.isValid() || color.alpha() == 0) {
    return color;
  }
  auto opaque = color.toRgb();
  auto alpha = opaque.alphaF();
  opaque.setAlphaF(1);
  auto result = conversion->convert(opaque);
  result.setAlphaF(alpha);
  return result;
}

void Rellu::paint_for_display(QPainter& painter, const QRectF& bounds,
    const DisplayConversion* conversion,
    const std::function<void (QPainter& painter)>& paint) {
  if(!conversion) {
    paint(painter);
    return;
  }
  auto device = painter.deviceTransform().mapRect(bounds).toAlignedRect();
  if(device.isEmpty()) {
    return;
  }
  auto image = QImage(device.size(), QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::transparent);
  auto image_painter = QPainter(&image);
  image_painter.setRenderHints(painter.renderHints());
  image_painter.translate(-device.topLeft());
  image_painter.setTransform(painter.deviceTransform(), true);
  paint(image_painter);
  image_painter.end();
  conversion->convert(image);
  auto ratio = painter.device()->devicePixelRatioF();
  image.setDevicePixelRatio(ratio);
  painter.save();
  painter.resetTransform();
  painter.drawImage(QPointF(device.topLeft()) / ratio, image);
  painter.restore();
}

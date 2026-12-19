#include <unordered_set>
#include <doctest/doctest.h>
#include <QFontMetricsF>
#include <QImage>
#include <QPainter>
#include "Rellu/Tools/ArtboardTitles.hpp"
#include "../CommandsTests/Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  int find_ink_end(const QImage& image) {
    for(auto x = image.width() - 1; x >= 0; --x) {
      for(auto y = 0; y != image.height(); ++y) {
        if(qAlpha(image.pixel(x, y)) != 0) {
          return x + 1;
        }
      }
    }
    return 0;
  }
}

TEST_SUITE("ArtboardTitles") {
  TEST_CASE("truncation") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 100, 400, 300);
    transaction.append(
      NodeId(), make_header("A rather long artboard name"), artboard);
    transaction.commit();
    auto titles = ArtboardTitles();
    titles.lay_out(document, Matrix(), Size(1000, 800));
    REQUIRE(titles.get_titles().size() == 1);
    REQUIRE(titles.get_titles().front().m_text ==
      "A rather long artboard name");
    REQUIRE(!titles.get_titles().front().m_is_bold);
    titles.lay_out(document, make_scale(0.2, 0.2), Size(1000, 800));
    auto& cut = titles.get_titles().front();
    REQUIRE(cut.m_text.endsWith("..."));
    REQUIRE(cut.m_text.size() > 3);
    REQUIRE(cut.m_bounds.m_width <= 80);
    auto metrics = QFontMetricsF(titles.get_font());
    auto longer = cut.m_text.left(cut.m_text.size() - 3) +
      QString("A rather long artboard name").mid(cut.m_text.size() - 3, 1) +
      "...";
    REQUIRE(metrics.horizontalAdvance(longer) > 80);
    titles.lay_out(document, make_scale(0.15, 0.15), Size(1000, 800));
    REQUIRE(titles.get_titles().front().m_text == "...");
    REQUIRE(titles.get_titles().front().m_is_bold);
  }

  TEST_CASE("fractional_scale") {
    auto name = QString("Order Imbalance Indicator");
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 100, 600, 300);
    transaction.append(NodeId(), make_header(name.toStdString()), artboard);
    transaction.commit();
    auto titles = ArtboardTitles();
    titles.lay_out(document, Matrix(), Size(1000, 800));
    REQUIRE(titles.get_titles().front().m_text == name);
    for(auto scale : {1.25, 1.5, 1.75}) {
      auto overlay = CanvasOverlay();
      titles.draw(overlay, scale, std::unordered_set<NodeId>());
      REQUIRE(overlay.m_images.size() == 1);
      auto& image = *overlay.m_images.front().m_image;
      auto expected = QImage(
        2000, image.height(), QImage::Format_RGBA8888_Premultiplied);
      expected.setDevicePixelRatio(scale);
      expected.fill(Qt::transparent);
      auto painter = QPainter(&expected);
      painter.setFont(titles.get_font());
      painter.drawText(QRectF(0, 0, 2000 / scale, image.height() / scale),
        Qt::AlignLeft | Qt::AlignBottom | Qt::TextSingleLine, name);
      painter.end();
      auto end = find_ink_end(expected);
      REQUIRE(end < image.width());
      REQUIRE(find_ink_end(image) == end);
    }
  }
}

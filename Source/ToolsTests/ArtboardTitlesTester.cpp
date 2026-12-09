#include <doctest/doctest.h>
#include <QFontMetricsF>
#include "Rellu/Tools/ArtboardTitles.hpp"
#include "../CommandsTests/Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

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
}

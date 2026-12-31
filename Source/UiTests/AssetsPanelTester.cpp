#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <vector>
#include <doctest/doctest.h>
#include <QAction>
#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QEnterEvent>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QFontMetrics>
#include <QFrame>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QMouseEvent>
#include <QPixmap>
#include <QToolButton>
#include "Rellu/Commands/AssetCommands.hpp"
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Ui/AssetsPanel.hpp"
#include "Rellu/Ui/DisplayColors.hpp"
#include "Rellu/Ui/EditActions.hpp"
#include "Rellu/Ui/XdMenus.hpp"
#include "TestDocument.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  const auto EM_DASH = QString(QChar(0x2014));

  std::shared_ptr<const DisplayConversion> make_adobe_rgb() {
    auto profile = DisplayProfile();
    profile.m_primaries = std::array<std::array<double, 3>, 3>({
      std::array<double, 3>({0.6097412, 0.2052765, 0.1492310}),
      std::array<double, 3>({0.3111267, 0.6256714, 0.0632019}),
      std::array<double, 3>({0.0194702, 0.0608673, 0.7445679})});
    auto curve = ToneCurve(563 / 256.0);
    profile.m_curves = std::array<ToneCurve, 3>({curve, curve, curve});
    return std::make_shared<const DisplayConversion>(profile);
  }

  bool is_near(QColor color, QColor expected) {
    return std::abs(color.red() - expected.red()) <= 1 &&
      std::abs(color.green() - expected.green()) <= 1 &&
      std::abs(color.blue() - expected.blue()) <= 1;
  }

  QImage render(QWidget& widget) {
    auto pixmap = QPixmap(widget.size());
    pixmap.fill(Qt::black);
    widget.render(&pixmap);
    return pixmap.toImage();
  }

  QColor sample_thumbnail(AssetsPanel& panel) {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    for(auto label : panel.findChildren<QLabel*>("asset_thumbnail")) {
      if(!label->pixmap().isNull()) {
        auto image = label->pixmap().toImage();
        return image.pixelColor(image.width() / 2, image.height() / 2);
      }
    }
    return QColor();
  }

  QWidget* find_cell(AssetsPanel& panel, const QString& name) {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    for(auto cell : panel.findChildren<QWidget*>("asset_row")) {
      if(cell->property("asset_name").toString() == name) {
        return cell;
      }
    }
    return nullptr;
  }
}

TEST_SUITE("AssetsPanel") {
  TEST_CASE("empty_document") {
    auto document = Document();
    auto panel = AssetsPanel();
    REQUIRE(panel.is_empty_shown());
    panel.set_document(&document);
    REQUIRE(panel.is_empty_shown());
    REQUIRE(panel.get_entries(AssetSection::COLORS).empty());
  }

  TEST_CASE("entries") {
    auto document = Document();
    build_test_document(document);
    auto panel = AssetsPanel();
    panel.set_document(&document);
    REQUIRE(!panel.is_empty_shown());
    REQUIRE(panel.get_entries(AssetSection::COMPONENTS) ==
      std::vector<QString>({"Button"}));
    REQUIRE(panel.get_entries(AssetSection::COLORS).empty());
    {
      auto transaction = Transaction(document);
      auto plain = ColorSwatch();
      plain.m_color = make_color(0xF5, 0xF5, 0xF5);
      transaction.add_swatch(plain);
      auto accent = ColorSwatch();
      accent.m_name = "Accent";
      accent.m_color = make_color(0, 0, 255);
      transaction.add_swatch(accent);
      auto style = CharacterStyle();
      style.m_style.m_font = Font("Roboto", "Regular", "Roboto-Regular", 12);
      transaction.add_character_style(style);
      auto bold = CharacterStyle();
      bold.m_style.m_font = Font("Roboto", "Bold", "Roboto-Bold", 14);
      transaction.add_character_style(bold);
      transaction.commit();
    }
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"Accent", "#F5F5F5"}));
    REQUIRE(panel.get_entries(AssetSection::CHARACTER_STYLES) ==
      std::vector<QString>({QString("Roboto Bold %1 14pt").arg(EM_DASH),
        QString("Roboto %1 12pt").arg(EM_DASH)}));
    panel.set_document(nullptr);
    REQUIRE(panel.get_entries(AssetSection::COMPONENTS).empty());
    REQUIRE(panel.is_empty_shown());
  }

  TEST_CASE("section_hover") {
    auto document = Document();
    auto panel = AssetsPanel();
    panel.set_document(&document);
    panel.resize(240, 600);
    panel.show();
    QCoreApplication::processEvents();
    auto toggle = panel.findChild<QToolButton*>("section_toggle");
    REQUIRE(toggle);
    auto header = toggle->parentWidget();
    auto get_color = [&] (int y) {
      return header->grab().toImage().pixelColor(header->width() - 2, y);
    };
    auto bottom = header->height() - 2;
    auto color = get_color(bottom);
    header->setAttribute(Qt::WA_UnderMouse, true);
    REQUIRE(get_color(bottom) != color);
    REQUIRE(get_color(1) == color);
    header->setAttribute(Qt::WA_UnderMouse, false);
    REQUIRE(get_color(bottom) == color);
  }

  TEST_CASE("component_thumbnails") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto panel = AssetsPanel();
    auto renders = 0;
    panel.set_thumbnailer([&] (const auto&, const auto& component, int size) {
      ++renders;
      REQUIRE(component == ids.m_component);
      auto image = QImage(size, size, QImage::Format_ARGB32_Premultiplied);
      image.fill(Qt::blue);
      return image;
    });
    panel.set_document(&document);
    REQUIRE(panel.get_components() == std::vector{ids.m_component});
    REQUIRE(panel.get_thumbnail(ids.m_component).isNull());
    panel.render_thumbnails();
    REQUIRE(renders == 1);
    REQUIRE(!panel.get_thumbnail(ids.m_component).isNull());
    {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_master_shape).m_header;
      header.m_opacity = 0.5;
      transaction.replace_header(header);
      transaction.commit();
    }
    panel.render_thumbnails();
    REQUIRE(renders == 2);
    {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_ellipse).m_header;
      header.m_opacity = 0.5;
      transaction.replace_header(header);
      transaction.commit();
    }
    panel.render_thumbnails();
    REQUIRE(renders == 2);
  }

  TEST_CASE("component_drag") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto panel = AssetsPanel();
    panel.set_document(&document);
    REQUIRE(get_component_drop_action(NodeId()) == Qt::CopyAction);
    REQUIRE(get_component_drop_action(ids.m_instance) == SWAP_DROP_ACTION);
    REQUIRE(make_drag_cursor(Qt::CopyAction).toImage() ==
      make_arrow_cursor().toImage());
    REQUIRE(make_drag_cursor(SWAP_DROP_ACTION).toImage() ==
      make_swap_cursor().toImage());
    auto arrow = make_arrow_cursor().toImage();
    REQUIRE(arrow.pixelColor(3, 8) == QColor(Qt::white));
    REQUIRE(arrow.pixelColor(0, 4).alpha() == 255);
    REQUIRE(arrow.pixelColor(25, 25).alpha() == 0);
    auto pixmap = panel.make_drag_pixmap(ids.m_component);
    REQUIRE(!pixmap.isNull());
    REQUIRE(pixmap.deviceIndependentSize().height() == 32);
    REQUIRE(pixmap.deviceIndependentSize().width() > 32);
    auto image = pixmap.toImage();
    REQUIRE(image.pixelColor(2, 2) == QColor(0xDE, 0xEB, 0xF4));
    auto has_text = false;
    for(auto x = 60; x != image.width() && !has_text; ++x) {
      for(auto y = 0; y != image.height() && !has_text; ++y) {
        has_text = image.pixelColor(x, y).lightness() < 128;
      }
    }
    REQUIRE(has_text);
  }

  TEST_CASE("component_actions") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    auto edited = std::vector<ComponentId>();
    panel.set_main_component_handler([&] (const auto& component) {
      edited.push_back(component);
    });
    panel.set_editor(&editor);
    REQUIRE(panel.get_document() == &document);
    auto menu = std::unique_ptr<QMenu>(
      panel.make_component_menu(ids.m_component, nullptr));
    auto actions = menu->actions();
    actions.removeIf([] (auto action) {
      return action->isSeparator();
    });
    REQUIRE(actions.size() == 5);
    REQUIRE(actions[0]->text() == "Edit Main Component");
    REQUIRE(actions[1]->text() == "New group from element");
    REQUIRE(actions[2]->text() == "Move to...");
    REQUIRE(actions[3]->text() == "Rename");
    REQUIRE(actions[4]->text() == "Delete");
    for(auto action : actions) {
      REQUIRE(action->isEnabled());
    }
    actions[0]->trigger();
    REQUIRE(edited == std::vector{ids.m_component});
    REQUIRE(panel.rename_component(ids.m_component, "Primary"));
    REQUIRE(document.get_resources().m_components.at(ids.m_component).
      m_name == "Primary");
    REQUIRE(panel.get_entries(AssetSection::COMPONENTS) ==
      std::vector<QString>({"Primary"}));
    REQUIRE(!panel.rename_component(ids.m_component, " "));
    auto group = panel.group_assets({ids.m_master});
    REQUIRE(!group.empty());
    REQUIRE(panel.get_group_names(AssetSection::COMPONENTS) ==
      std::vector<QString>({"New group"}));
    REQUIRE(panel.rename_group(group, "Forms"));
    REQUIRE(panel.get_group_names(AssetSection::COMPONENTS) ==
      std::vector<QString>({"Forms"}));
    REQUIRE(panel.get_components() == std::vector{ids.m_component});
    menu.reset(panel.make_group_menu(group, nullptr));
    REQUIRE(menu->actions().back()->isEnabled());
    auto asked = std::vector<QString>();
    auto answer = AssetConfirmation();
    panel.set_confirmation_handler([&] (const QString& title,
        const QString& message, const QString& ok, const QString& cancel,
        const QString& dismissal) {
      asked = {title, message, ok, cancel, dismissal};
      return answer;
    });
    REQUIRE(!panel.delete_group(group));
    REQUIRE(asked == std::vector<QString>({"Delete group and contents",
      "This will delete the group and any subgroups or elements that it "
      "contains. To remove the group without deleting its elements, use the "
      "Ungroup action.", "Delete", "Cancel", "Do not show this again"}));
    REQUIRE(!document.get_resources().m_asset_groups.empty());
    answer = AssetConfirmation(true, true);
    editor.get_selection().select(ids.m_instance);
    REQUIRE(panel.delete_group(group));
    REQUIRE(!panel.is_group_deletion_confirmed());
    REQUIRE(document.get_resources().m_components.empty());
    REQUIRE(document.get_resources().m_asset_groups.empty());
    REQUIRE(!document.find(ids.m_instance));
    auto selected = editor.get_selection().get_nodes();
    REQUIRE(selected.size() == 1);
    REQUIRE(!get_instance_role(document.get(selected.front())));
    REQUIRE(editor.get_history().get_undo_label() == "Delete Asset Group");
    REQUIRE(editor.get_history().undo());
    REQUIRE(get_instance_role(document.get(ids.m_instance)));
    REQUIRE(panel.get_components() == std::vector{ids.m_component});
    panel.set_removal_limit(0);
    answer = AssetConfirmation();
    REQUIRE(!panel.delete_components({ids.m_component}));
    REQUIRE(asked == std::vector<QString>({"Permanently delete",
      "Are you sure you want to delete 1 items? This cannot be undone.",
      "Delete", "Cancel", QString()}));
    REQUIRE(panel.get_components() == std::vector{ids.m_component});
    asked.clear();
    answer = AssetConfirmation(true, false);
    REQUIRE(panel.delete_group(panel.group_assets({ids.m_master})));
    REQUIRE(asked.front() == "Permanently delete");
    REQUIRE(editor.get_history().undo());
    panel.set_removal_limit(2000);
    REQUIRE(panel.delete_components({ids.m_component}));
    REQUIRE(editor.get_history().get_undo_label() == "Delete Components");
    REQUIRE(panel.get_components().empty());
  }

  TEST_CASE("colors") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    REQUIRE(!panel.add_colors());
    editor.get_selection().select(ids.m_background);
    REQUIRE(panel.add_colors());
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"#FF0000"}));
    REQUIRE(!panel.add_colors());
    auto swatch = panel.get_swatches().front();
    editor.get_selection().select(ids.m_ellipse);
    REQUIRE(panel.apply_swatch(swatch, false));
    REQUIRE(document.get(ids.m_ellipse).get_shape()->m_style.m_fill ==
      disable_fill(SolidFill(make_color(255, 0, 0), swatch)));
    REQUIRE(editor.execute(std::make_unique<SetFillCommand>(
      std::vector{ids.m_ellipse}, SolidFill(make_color(255, 0, 0), swatch))));
    REQUIRE(panel.apply_swatch(swatch, true));
    REQUIRE(document.get(ids.m_ellipse).get_shape()->m_style.m_stroke->
      m_color == make_color(255, 0, 0));
    auto edited = document.get_resources().m_swatches.front();
    edited.m_color = make_color(0, 255, 0);
    REQUIRE(panel.replace_swatch(edited));
    REQUIRE(document.get(ids.m_ellipse).get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(0, 255, 0), swatch)));
    REQUIRE(panel.rename_swatch(swatch, "Primary"));
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"Primary"}));
    auto menu = std::unique_ptr<QMenu>(panel.make_swatch_menu(swatch, nullptr));
    auto texts = QStringList();
    for(auto action : menu->actions()) {
      if(!action->isSeparator()) {
        texts.push_back(action->text());
      }
    }
    REQUIRE(texts == QStringList({"Apply fill color", "Apply border color",
      "Copy #00FF00", "Edit", "Highlight on canvas", "New group from element",
      "Move to...", "Rename", "Delete"}));
    REQUIRE(panel.delete_swatch(swatch));
    REQUIRE(panel.get_swatches().empty());
    REQUIRE(document.get(ids.m_ellipse).get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(0, 255, 0))));
  }

  TEST_CASE("swatch_application") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    auto add = [&] (ColorSwatch swatch) {
      auto command = std::make_unique<AddSwatchCommand>(std::move(swatch));
      auto id = command->get_id();
      REQUIRE(editor.execute(std::move(command)));
      return id;
    };
    auto green = add(ColorSwatch(SwatchId(), "", make_color(0, 255, 0)));
    auto stops = std::vector({GradientStop(0, make_color(0, 0, 0)),
      GradientStop(1, make_color(255, 255, 255))});
    auto gradient = add(
      ColorSwatch(SwatchId(), "", make_color(0, 0, 0), stops));
    auto get_menu = [&] (const SwatchId& swatch) {
      auto menu =
        std::unique_ptr<QMenu>(panel.make_swatch_menu(swatch, nullptr));
      auto texts = QStringList();
      for(auto action : menu->actions()) {
        if(!action->isSeparator()) {
          texts.push_back(action->text());
        }
      }
      return texts;
    };
    REQUIRE(get_menu(gradient).front() == "Edit");
    auto& history = editor.get_history();
    auto style = [&] (const NodeId& id) -> const Style& {
      if(auto text = document.get(id).get_text()) {
        return text->m_style;
      }
      return document.get(id).get_shape()->m_style;
    };
    editor.get_selection().select(ids.m_card);
    REQUIRE(panel.apply_swatch(green, false));
    REQUIRE(history.get_undo_label() == "Apply Color");
    REQUIRE(style(ids.m_background).m_fill ==
      Fill(SolidFill(make_color(0, 255, 0), green)));
    REQUIRE(get_menu(gradient).front() == "Apply gradient");
    REQUIRE(panel.apply_swatch(gradient, true));
    REQUIRE(history.get_undo_label() == "Apply Gradient");
    auto& fill = std::get<GradientFill>(style(ids.m_background).m_fill);
    REQUIRE(fill.m_stops == stops);
    REQUIRE(fill.m_geometry ==
      GradientGeometry(LinearGradient(Point(0.5, 0), Point(0.5, 1))));
    REQUIRE(!std::holds_alternative<GradientFill>(style(ids.m_label).m_fill));
    auto custom = fill;
    custom.m_geometry = LinearGradient(Point(0, 0), Point(1, 1));
    custom.m_stops.front().m_color = make_color(9, 9, 9);
    REQUIRE(editor.execute(std::make_unique<SetFillCommand>(
      std::vector{ids.m_background}, custom)));
    REQUIRE(panel.apply_swatch(gradient, false));
    auto& kept = std::get<GradientFill>(style(ids.m_background).m_fill);
    REQUIRE(kept.m_stops == stops);
    REQUIRE(kept.m_geometry == custom.m_geometry);
    REQUIRE(!panel.apply_swatch(green, true));
    editor.get_selection().select(ids.m_artboard);
    REQUIRE(get_menu(green).front() == "Apply fill color");
    REQUIRE(get_menu(green)[1] == "Copy #00FF00");
    REQUIRE(!panel.apply_swatch(green, true));
    editor.get_selection().select(ids.m_label);
    REQUIRE(get_menu(gradient).front() == "Edit");
    REQUIRE(!panel.apply_swatch(gradient, false));
    editor.get_selection().select(ids.m_background);
    REQUIRE(editor.execute(std::make_unique<SetFillCommand>(
      std::vector{ids.m_background},
      disable_fill(SolidFill(make_color(9, 9, 9))))));
    REQUIRE(panel.apply_swatch(green, false));
    REQUIRE(style(ids.m_background).m_fill ==
      disable_fill(SolidFill(make_color(0, 255, 0), green)));
  }

  TEST_CASE("click_application") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    for(auto color : {make_color(0, 255, 0), make_color(0, 0, 255)}) {
      REQUIRE(editor.execute(std::make_unique<AddSwatchCommand>(
        ColorSwatch(SwatchId(), "", color))));
    }
    editor.get_selection().select(ids.m_background);
    auto press = [&] (const QString& hex, Qt::KeyboardModifiers modifiers) {
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
      auto found = static_cast<QWidget*>(nullptr);
      for(auto row : panel.findChildren<QWidget*>("asset_row")) {
        if(row->toolTip().section(QChar('\n'), 0, 0) == hex &&
            row->isVisibleTo(&panel)) {
          found = row;
        }
      }
      REQUIRE(found);
      auto event = QMouseEvent(QEvent::MouseButtonPress, QPointF(5, 5),
        QPointF(5, 5), Qt::LeftButton, Qt::LeftButton, modifiers);
      QApplication::sendEvent(found, &event);
    };
    auto& history = editor.get_history();
    auto count = history.get_undo_count();
    press("#00FF00", Qt::ShiftModifier);
    REQUIRE(history.get_undo_count() == count);
    press("#0000FF", Qt::NoModifier);
    REQUIRE(history.get_undo_count() == count + 1);
    REQUIRE(history.get_undo_label() == "Apply Color");
    REQUIRE(editor.undo());
    press("#0000FF", Qt::NoModifier);
    REQUIRE(history.get_undo_count() == count);
  }

  TEST_CASE("text_edit_application") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    auto swatch = std::make_unique<AddSwatchCommand>(
      ColorSwatch(SwatchId(), "", make_color(0, 0, 255)));
    auto blue = swatch->get_id();
    REQUIRE(editor.execute(std::move(swatch)));
    auto style = CharacterStyle();
    style.m_name = "Title";
    style.m_style = document.get(ids.m_label).get_text()->m_base_style;
    style.m_style.m_font.m_size = 30;
    auto add = std::make_unique<AddCharacterStyleCommand>(style);
    auto title = add->get_id();
    REQUIRE(editor.execute(std::move(add)));
    editor.get_selection().select(ids.m_label);
    auto& selection = editor.get_text_selection();
    selection.set(ids.m_label, 0, 5);
    REQUIRE(!panel.apply_swatch(blue, true));
    REQUIRE(panel.apply_swatch(blue, false));
    REQUIRE(editor.get_history().get_undo_label() == "Apply Color");
    auto runs = [&] {
      return document.get(ids.m_label).get_text()->m_runs;
    };
    REQUIRE(runs().front().m_length == 5);
    REQUIRE(runs().front().m_style.m_color == make_color(0, 0, 255));
    REQUIRE(runs().back().m_style.m_color != make_color(0, 0, 255));
    REQUIRE(panel.apply_character_style(title));
    REQUIRE(runs().front().m_style.m_font.m_size == 30);
    REQUIRE(runs().front().m_character_style == title);
    REQUIRE(runs().back().m_style.m_font.m_size != 30);
    REQUIRE(runs().back().m_character_style.is_nil());
  }

  TEST_CASE("component_rename_on_double_click") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    auto row = static_cast<QWidget*>(nullptr);
    for(auto candidate : panel.findChildren<QWidget*>("asset_row")) {
      if(candidate->toolTip().section(QChar('\n'), 0, 0) ==
          "Button") {
        row = candidate;
      }
    }
    REQUIRE(row);
    auto event = QMouseEvent(QEvent::MouseButtonDblClick, QPointF(5, 5),
      QPointF(5, 5), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(row, &event);
    auto field = row->findChild<QLineEdit*>("asset_rename");
    REQUIRE(field);
    field->setText("Primary");
    Q_EMIT field->editingFinished();
    REQUIRE(document.get_resources().m_components.at(ids.m_component).
      m_name == "Primary");
  }

  TEST_CASE("component_selection") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    auto press = [&] (Qt::KeyboardModifiers modifiers) {
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
      auto row = static_cast<QWidget*>(nullptr);
      for(auto candidate : panel.findChildren<QWidget*>("asset_row")) {
        if(candidate->toolTip().section(QChar('\n'), 0, 0) ==
            "Button") {
          row = candidate;
        }
      }
      REQUIRE(row);
      auto event = QMouseEvent(QEvent::MouseButtonPress, QPointF(5, 5),
        QPointF(5, 5), Qt::LeftButton, Qt::LeftButton, modifiers);
      QApplication::sendEvent(row, &event);
      auto release = QMouseEvent(QEvent::MouseButtonRelease, QPointF(5, 5),
        QPointF(5, 5), Qt::LeftButton, Qt::NoButton, modifiers);
      QApplication::sendEvent(row, &release);
      return row->property("highlighted").toBool();
    };
    auto count = editor.get_history().get_undo_count();
    REQUIRE(press(Qt::NoModifier));
    REQUIRE(editor.get_history().get_undo_count() == count);
    REQUIRE(!press(Qt::ControlModifier));
    REQUIRE(press(Qt::ControlModifier));
  }

  TEST_CASE("tooltips") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    auto add = [&] (ColorSwatch swatch) {
      auto command = std::make_unique<AddSwatchCommand>(std::move(swatch));
      auto id = command->get_id();
      REQUIRE(editor.execute(std::move(command)));
      return id;
    };
    auto red = add(ColorSwatch(SwatchId(), "", make_color(255, 0, 0, 0.5)));
    REQUIRE(panel.get_tooltip(red) ==
      QStringList({"#FF0000", "R255 G0 B0", "Opacity: 50%"}));
    auto brand = add(ColorSwatch(SwatchId(), "Brand", make_color(0, 0, 255)));
    REQUIRE(panel.get_tooltip(brand) ==
      QStringList({"Brand", "#0000FF", "R0 G0 B255", "Opacity: 100%"}));
    auto stops = std::vector({GradientStop(0, make_color(0, 0, 0)),
      GradientStop(1, make_color(255, 255, 255))});
    auto gradient = ColorSwatch(SwatchId(), "Fade", make_color(0, 0, 0), stops);
    gradient.m_gradient_kind = SwatchGradient::RADIAL;
    auto fade = add(gradient);
    REQUIRE(panel.get_tooltip(fade) == QStringList({"Fade", "Radial"}));
    auto group = panel.group_assets({brand});
    REQUIRE(panel.rename_group(group, "Palette"));
    REQUIRE(panel.get_tooltip(brand)[2] == "Palette");
    REQUIRE(panel.get_tooltip(ids.m_master) ==
      QStringList({"Button", "1 instance"}));
  }

  TEST_CASE("sort") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    auto changes = std::vector<std::pair<AssetSort, bool>>();
    panel.set_sort_handler([&] (AssetSort sort, bool is_reversed) {
      changes.emplace_back(sort, is_reversed);
    });
    for(auto name : {"B", "A", "C"}) {
      REQUIRE(editor.execute(std::make_unique<AddSwatchCommand>(
        ColorSwatch(SwatchId(), name, make_color(1, 2, 3)))));
    }
    REQUIRE(panel.get_sort() == AssetSort::CUSTOM);
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"C", "A", "B"}));
    auto options = [&] {
      auto popup = panel.findChild<QFrame*>("assets_sort_popup");
      REQUIRE(popup);
      auto texts = QStringList();
      for(auto option : popup->findChildren<QPushButton*>("filter_option")) {
        if(!option->isHidden()) {
          texts.push_back(option->text() + (option->isChecked() ? "*" : ""));
        }
      }
      return std::pair(popup, texts);
    };
    panel.get_sort_button().click();
    REQUIRE(options().second ==
      QStringList({"Name", "Custom order*", "Date modified"}));
    for(auto option :
        options().first->findChildren<QPushButton*>("filter_option")) {
      if(option->text() == "Name") {
        option->click();
      }
    }
    REQUIRE(panel.get_sort() == AssetSort::NAME);
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"A", "B", "C"}));
    panel.get_sort_button().click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    REQUIRE(options().second ==
      QStringList({"Name*", "Custom order", "Date modified", "Reverse order"}));
    panel.set_sort_reversed(true);
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"A", "B", "C"}));
    REQUIRE(changes == std::vector({std::pair(AssetSort::NAME, false),
      std::pair(AssetSort::NAME, true)}));
    options().first->hide();
  }

  TEST_CASE("keyboard") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    auto swatches = std::vector<SwatchId>();
    for(auto name : {"B", "A", "C"}) {
      auto command = std::make_unique<AddSwatchCommand>(
        ColorSwatch(SwatchId(), name, make_color(1, 2, 3)));
      swatches.push_back(command->get_id());
      REQUIRE(editor.execute(std::move(command)));
    }
    auto b = swatches[0];
    auto a = swatches[1];
    auto c = swatches[2];
    auto press = [&] (int key, Qt::KeyboardModifiers modifiers = {}) {
      auto event = QKeyEvent(QEvent::KeyPress, key, modifiers);
      QApplication::sendEvent(&panel, &event);
    };
    press(Qt::Key_Down);
    REQUIRE(panel.get_selected_assets() == std::vector{c});
    press(Qt::Key_Down);
    REQUIRE(panel.get_selected_assets() == std::vector{a});
    press(Qt::Key_Down, Qt::ShiftModifier);
    REQUIRE(panel.get_selected_assets() == std::vector{a, b});
    press(Qt::Key_Up, Qt::ShiftModifier);
    REQUIRE(panel.get_selected_assets() == std::vector{a});
    press(Qt::Key_A, Qt::ControlModifier);
    REQUIRE(panel.get_selected_assets() ==
      std::vector{c, a, b, ids.m_master});
    press(Qt::Key_Escape);
    REQUIRE(panel.get_selected_assets().empty());
    press(Qt::Key_Down);
    press(Qt::Key_Down, Qt::ControlModifier);
    press(Qt::Key_Down, Qt::ControlModifier);
    press(Qt::Key_Space);
    REQUIRE(panel.get_selected_assets() == std::vector{c, b});
    press(Qt::Key_Up);
    REQUIRE(panel.get_selected_assets() == std::vector{c, b});
    press(Qt::Key_Escape);
    press(Qt::Key_Down);
    press(Qt::Key_Down, Qt::AltModifier);
    REQUIRE(editor.get_history().get_undo_label() == "Reorder in group");
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"A", "C", "B"}));
    editor.get_selection().select(ids.m_background);
    press(Qt::Key_Return);
    REQUIRE(editor.get_history().get_undo_label() == "Apply Color");
  }

  TEST_CASE("keyboard_reorder") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    auto swatches = std::vector<SwatchId>();
    for(auto name : {"A", "B", "X", "Y"}) {
      auto command = std::make_unique<AddSwatchCommand>(
        ColorSwatch(SwatchId(), name, make_color(1, 2, 3)));
      swatches.push_back(command->get_id());
      REQUIRE(editor.execute(std::move(command)));
    }
    auto styles = std::vector<CharacterStyleId>();
    for(auto size : {10, 20}) {
      auto style = CharacterStyle();
      style.m_style.m_font = Font("Roboto", "Regular", "Roboto-Regular", size);
      auto command = std::make_unique<AddCharacterStyleCommand>(style);
      styles.push_back(command->get_id());
      REQUIRE(editor.execute(std::move(command)));
    }
    auto press = [&] (int key, Qt::KeyboardModifiers modifiers = {}) {
      auto event = QKeyEvent(QEvent::KeyPress, key, modifiers);
      QApplication::sendEvent(&panel, &event);
    };
    auto entries = panel.get_entries(AssetSection::CHARACTER_STYLES);
    REQUIRE(entries.size() == 2);
    panel.set_selected_assets({styles[0]});
    press(Qt::Key_Up, Qt::AltModifier);
    REQUIRE(panel.get_entries(AssetSection::CHARACTER_STYLES) ==
      std::vector<QString>({entries[1], entries[0]}));
    auto group = panel.group_assets({swatches[2], swatches[3]});
    REQUIRE(!group.empty());
    auto colors = panel.get_entries(AssetSection::COLORS);
    auto x = std::ranges::find(colors, "X") - colors.begin();
    auto y = std::ranges::find(colors, "Y") - colors.begin();
    REQUIRE(std::abs(x - y) == 1);
    auto lower = x > y ? swatches[2] : swatches[3];
    panel.set_selected_assets({lower});
    press(Qt::Key_Up, Qt::AltModifier);
    REQUIRE(find_asset_group(document.get_resources(), lower) == group);
    auto reordered = panel.get_entries(AssetSection::COLORS);
    REQUIRE(reordered[std::min(x, y)] == colors[std::max(x, y)]);
  }

  TEST_CASE("asset_drops") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    auto ids = std::vector<SwatchId>();
    for(auto name : {"B", "A", "C"}) {
      auto command = std::make_unique<AddSwatchCommand>(
        ColorSwatch(SwatchId(), name, make_color(1, 2, 3)));
      ids.push_back(command->get_id());
      REQUIRE(editor.execute(std::move(command)));
    }
    auto b = ids[0];
    auto a = ids[1];
    auto c = ids[2];
    auto group = panel.group_assets({b});
    REQUIRE(panel.rename_group(group, "Palette"));
    panel.resize(300, 600);
    panel.show();
    QCoreApplication::processEvents();
    auto content = panel.findChild<QWidget*>("assets_content");
    REQUIRE(content);
    auto find_row = [&] (const QString& name) {
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
      QCoreApplication::sendPostedEvents();
      content->layout()->activate();
      for(auto row : panel.findChildren<QWidget*>("asset_row")) {
        if(row->toolTip().section(QChar('\n'), 0, 0) == name &&
            row->isVisible()) {
          return row;
        }
      }
      for(auto row : panel.findChildren<QWidget*>("asset_group_row")) {
        if(row->findChild<QLabel*>("asset_label")->text() == name &&
            row->isVisible()) {
          return row;
        }
      }
      FAIL("No row");
      return static_cast<QWidget*>(nullptr);
    };
    auto drop = [&] (const std::vector<SwatchId>& assets, const QString& name,
        bool is_below) {
      auto row = find_row(name);
      auto point = row->mapTo(content,
        QPoint(10, is_below ? row->height() - 2 : 2));
      auto lines = QStringList();
      for(auto& asset : assets) {
        lines.push_back(QString::fromStdString(to_string(asset)));
      }
      auto data = QMimeData();
      data.setData(ASSETS_MIME_TYPE, lines.join(QChar('\n')).toUtf8());
      auto enter = QDragEnterEvent(point, Qt::MoveAction, &data,
        Qt::LeftButton, Qt::NoModifier);
      QApplication::sendEvent(content, &enter);
      auto move = QDragMoveEvent(point, Qt::MoveAction, &data,
        Qt::LeftButton, Qt::NoModifier);
      QApplication::sendEvent(content, &move);
      auto event = QDropEvent(QPointF(point), Qt::MoveAction, &data,
        Qt::LeftButton, Qt::NoModifier);
      QApplication::sendEvent(content, &event);
      return event.isAccepted();
    };
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"C", "A", "B"}));
    REQUIRE(drop({c}, "A", true));
    REQUIRE(editor.get_history().get_undo_label() == "Reorder in group");
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"A", "C", "B"}));
    REQUIRE(!drop({c}, "A", true));
    REQUIRE(drop({a}, "Palette", false));
    REQUIRE(editor.get_history().get_undo_label() == "Set Order in Group");
    REQUIRE(find_asset_group(document.get_resources(), a) == group);
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"C", "B", "A"}));
    REQUIRE(drop({a}, "C", true));
    REQUIRE(find_asset_group(document.get_resources(), a) == COLOR_SECTION);
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"C", "A", "B"}));
  }

  TEST_CASE("grid_view") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    auto changes = std::vector<bool>();
    panel.set_view_handler([&] (bool is_grid) {
      changes.push_back(is_grid);
    });
    auto ids = std::vector<SwatchId>();
    for(auto i = 0; i != 7; ++i) {
      auto command = std::make_unique<AddSwatchCommand>(ColorSwatch(
        SwatchId(), std::to_string(i), make_color(10 * i, 0, 0)));
      ids.push_back(command->get_id());
      REQUIRE(editor.execute(std::move(command)));
    }
    REQUIRE(panel.get_view_button().toolTip() == "Grid view");
    REQUIRE(!panel.is_grid_view());
    panel.get_view_button().click();
    REQUIRE(panel.is_grid_view());
    REQUIRE(changes == std::vector{true});
    REQUIRE(panel.get_view_button().toolTip() == "List view");
    panel.resize(300, 600);
    panel.show();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    auto blocks = panel.findChildren<QWidget*>("asset_grid");
    REQUIRE(blocks.size() == 2);
    auto cells = QList<QWidget*>();
    for(auto cell : blocks.front()->findChildren<QWidget*>("asset_row",
        Qt::FindDirectChildrenOnly)) {
      cells.push_back(cell);
    }
    REQUIRE(cells.size() == 7);
    REQUIRE(blocks.front()->width() == 300);
    REQUIRE(cells[0]->geometry() == QRect(12, 4, 42, 42));
    REQUIRE(cells[6]->geometry() == QRect(12, 50, 42, 42));
    REQUIRE(blocks.front()->height() == 96);
    REQUIRE(cells[0]->property("asset_name").toString() == "6");
    auto press = [&] (int key) {
      auto event = QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier);
      QApplication::sendEvent(&panel, &event);
    };
    press(Qt::Key_Down);
    REQUIRE(panel.get_selected_assets() == std::vector{ids[6]});
    press(Qt::Key_Down);
    REQUIRE(panel.get_selected_assets() == std::vector{ids[0]});
    press(Qt::Key_Up);
    REQUIRE(panel.get_selected_assets() == std::vector{ids[6]});
    press(Qt::Key_Right);
    REQUIRE(panel.get_selected_assets() == std::vector{ids[5]});
    panel.set_grid_view(false);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    REQUIRE(panel.findChildren<QWidget*>("asset_grid").empty());
  }

  TEST_CASE("display_conversion") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    REQUIRE(editor.execute(std::make_unique<AddSwatchCommand>(
      ColorSwatch(SwatchId(), "Red", make_color(255, 0, 0)))));
    auto style = CharacterStyle();
    style.m_name = "Blue";
    style.m_style.m_font = Font("Roboto", "Regular", "Roboto-Regular", 12);
    style.m_style.m_color = make_color(0, 0, 255);
    {
      auto transaction = Transaction(document);
      transaction.add_character_style(style);
      transaction.commit();
    }
    REQUIRE(sample_thumbnail(panel) == QColor(255, 0, 0));
    auto conversion = make_adobe_rgb();
    panel.set_display_conversion(conversion);
    REQUIRE(panel.get_display_conversion() == conversion);
    REQUIRE(panel.get_color_picker().get_display_conversion() == conversion);
    REQUIRE(is_near(sample_thumbnail(panel), QColor(219, 0, 0)));
    panel.set_display_conversion(nullptr);
    panel.set_grid_view(true);
    panel.resize(300, 600);
    panel.show();
    QCoreApplication::processEvents();
    auto swatch = find_cell(panel, "Red");
    auto text = find_cell(panel, "Blue");
    REQUIRE(swatch);
    REQUIRE(text);
    auto center = QPoint(swatch->width() / 2, swatch->height() / 2);
    REQUIRE(render(*swatch).pixelColor(center) == QColor(255, 0, 0));
    auto unconverted_text = render(*text);
    panel.set_display_conversion(conversion);
    QCoreApplication::processEvents();
    swatch = find_cell(panel, "Red");
    text = find_cell(panel, "Blue");
    REQUIRE(is_near(render(*swatch).pixelColor(center), QColor(219, 0, 0)));
    REQUIRE(render(*text) == unconverted_text);
    panel.edit_character_style(document.get_resources().
      m_character_styles.front().m_id);
    auto style_editor = panel.findChild<QFrame*>("character_style_editor");
    REQUIRE(style_editor);
    auto color = style_editor->findChild<QToolButton*>("swatch");
    REQUIRE(color);
    auto icon = color->icon().pixmap(QSize(30, 18), 1.0).toImage();
    REQUIRE(is_near(icon.pixelColor(15, 9), QColor(0, 3, 250)));
    style_editor->close();
  }

  TEST_CASE("asset_groups") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    editor.get_selection().select(ids.m_background);
    REQUIRE(panel.add_colors());
    REQUIRE(editor.execute(std::make_unique<AddSwatchCommand>(
      ColorSwatch(NodeId(), "", make_color(0, 255, 0)))));
    auto swatches = panel.get_swatches();
    REQUIRE(swatches.size() == 2);
    auto group = panel.group_assets({swatches.back()});
    REQUIRE(!group.empty());
    REQUIRE(editor.get_history().get_undo_label() == "Create Asset Group");
    REQUIRE(panel.get_group_names(AssetSection::COLORS) ==
      std::vector<QString>({"New group"}));
    REQUIRE(panel.rename_group(group, "Brand"));
    REQUIRE(panel.get_group_names(AssetSection::COLORS) ==
      std::vector<QString>({"Brand"}));
    auto group_menu =
      std::unique_ptr<QMenu>(panel.make_group_menu(group, nullptr));
    auto group_texts = QStringList();
    for(auto action : group_menu->actions()) {
      if(!action->isSeparator()) {
        group_texts.push_back(action->text());
      }
    }
    REQUIRE(group_texts ==
      QStringList({"Create subgroup", "Rename group", "Ungroup", "Delete"}));
    REQUIRE(panel.move_assets({swatches.front()}, group));
    REQUIRE(find_asset_group(document.get_resources(), swatches.front()) ==
      group);
    panel.set_selected_assets(swatches);
    auto menu = std::unique_ptr<QMenu>(panel.make_selection_menu(nullptr));
    auto texts = QStringList();
    for(auto action : menu->actions()) {
      if(!action->isSeparator()) {
        texts.push_back(action->text());
      }
    }
    REQUIRE(texts == QStringList({"New group from selection",
      "Move selected items to", "Delete"}));
    REQUIRE(panel.delete_assets(swatches));
    REQUIRE(editor.get_history().get_undo_label() == "Delete Colors");
    REQUIRE(panel.get_swatches().empty());
  }

  TEST_CASE("delete_mixed_assets") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    auto command = std::make_unique<AddSwatchCommand>(
      ColorSwatch(SwatchId(), "Red", make_color(255, 0, 0)));
    auto swatch = command->get_id();
    REQUIRE(editor.execute(std::move(command)));
    auto asked = 0;
    panel.set_confirmation_handler([&] (const auto&, const auto&,
        const auto&, const auto&, const auto&) {
      ++asked;
      return AssetConfirmation(true, false);
    });
    panel.set_removal_limit(1);
    auto count = editor.get_history().get_undo_count();
    REQUIRE(panel.delete_assets({swatch, ids.m_master}));
    REQUIRE(asked == 1);
    REQUIRE(editor.get_history().get_undo_count() == count + 1);
    REQUIRE(panel.get_swatches().empty());
    REQUIRE(panel.get_components().empty());
    REQUIRE(editor.get_history().undo());
    REQUIRE(panel.get_swatches() == std::vector{swatch});
    REQUIRE(panel.get_components() == std::vector{ids.m_component});
  }

  TEST_CASE("groups_after_assets") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    for(auto blue : {0, 1, 2}) {
      REQUIRE(editor.execute(std::make_unique<AddSwatchCommand>(
        ColorSwatch(NodeId(), "", make_color(0, 0, blue)))));
    }
    auto swatches = panel.get_swatches();
    REQUIRE(swatches.size() == 3);
    REQUIRE(!panel.group_assets({swatches.front()}).empty());
    REQUIRE(panel.get_swatches() ==
      std::vector({swatches[1], swatches[2], swatches[0]}));
  }

  TEST_CASE("search_disables_add") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    auto is_add_enabled = [&] {
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
      for(auto button : panel.findChildren<QToolButton*>()) {
        if(button->toolTip() == "Add Color") {
          return button->isEnabled();
        }
      }
      return false;
    };
    REQUIRE(is_add_enabled());
    REQUIRE(editor.execute(std::make_unique<AddSwatchCommand>(
      ColorSwatch(NodeId(), "Accent", make_color(0, 0, 255)))));
    panel.set_search_text("accent");
    REQUIRE(!is_add_enabled());
    panel.set_search_text("");
    REQUIRE(is_add_enabled());
  }

  TEST_CASE("add_actions") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto owner = QWidget();
    auto actions = ActionRegistry(owner);
    actions.add(ActionDefinition("object.add_color", "Add Color to Assets",
      QKeySequence("Shift+Ctrl+C")));
    actions.add(ActionDefinition(
      "object.make_component", "Make Component", QKeySequence("Ctrl+K")));
    auto triggered = 0;
    actions.set_handler("object.add_color", [] {});
    actions.set_handler("object.make_component", [&] {
      ++triggered;
    });
    actions.set_enabled("object.add_color", false);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    panel.set_actions(&actions);
    auto find = [&] (const QString& tip) {
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
      for(auto button : panel.findChildren<QToolButton*>()) {
        if(button->toolTip() == tip) {
          return button;
        }
      }
      return static_cast<QToolButton*>(nullptr);
    };
    auto add_color = find("Add color from selection (Shift + Ctrl + C)");
    REQUIRE(add_color);
    REQUIRE(!add_color->isEnabled());
    actions.set_enabled("object.add_color", true);
    REQUIRE(add_color->isEnabled());
    auto make = find("Make Component from selection (Ctrl + K)");
    REQUIRE(make);
    REQUIRE(make->isEnabled());
    make->click();
    REQUIRE(triggered == 1);
  }

  TEST_CASE("add_actions_follow_selection") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto owner = QWidget();
    auto actions = ActionRegistry(owner);
    add_xd_menus(actions);
    auto commands = CommandRegistry();
    add_standard_commands(commands);
    add_asset_commands(commands);
    auto edit_actions = EditActions(actions, commands);
    edit_actions.set_editor(&editor);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    panel.set_actions(&actions);
    panel.show();
    auto is_enabled = [&] (const QString& tip) {
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
      for(auto button : panel.findChildren<QToolButton*>()) {
        if(button->toolTip().startsWith(tip)) {
          return button->isEnabled();
        }
      }
      return false;
    };
    auto wait = [&] (const QString& tip, bool is_expected) {
      auto start = std::chrono::steady_clock::now();
      while(is_enabled(tip) != is_expected &&
          std::chrono::steady_clock::now() - start < std::chrono::seconds(5)) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
      }
      return is_enabled(tip) == is_expected;
    };
    REQUIRE(!is_enabled("Add color from selection"));
    REQUIRE(!is_enabled("Add character style from selection"));
    editor.get_selection().select(ids.m_background);
    REQUIRE(wait("Add color from selection", true));
    REQUIRE(!is_enabled("Add character style from selection"));
    editor.get_selection().select(ids.m_label);
    REQUIRE(wait("Add character style from selection", true));
    editor.get_selection().clear();
    REQUIRE(wait("Add color from selection", false));
    REQUIRE(wait("Add character style from selection", false));
    editor.get_selection().select(ids.m_background);
    REQUIRE(wait("Add color from selection", true));
    REQUIRE(actions.trigger("object.add_color"));
    REQUIRE(wait("Add color from selection", false));
  }

  TEST_CASE("overlay_scroll_bar") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    for(auto blue = 0; blue != 40; ++blue) {
      REQUIRE(editor.execute(std::make_unique<AddSwatchCommand>(
        ColorSwatch(NodeId(), "", make_color(0, 0, blue)))));
    }
    panel.resize(242, 400);
    panel.show();
    QCoreApplication::processEvents();
    auto scroll = panel.findChild<QScrollArea*>("assets_scroll");
    REQUIRE(scroll);
    REQUIRE(scroll->verticalScrollBarPolicy() == Qt::ScrollBarAlwaysOff);
    auto bar = panel.findChild<QScrollBar*>("assets_overlay_bar");
    REQUIRE(bar);
    REQUIRE(!bar->isVisible());
    REQUIRE(bar->width() == 4);
    REQUIRE(bar->geometry().right() == scroll->width() - 1);
    scroll->setAttribute(Qt::WA_UnderMouse, true);
    auto enter = QEnterEvent(QPointF(10, 10), QPointF(10, 10),
      scroll->mapToGlobal(QPointF(10, 10)));
    QCoreApplication::sendEvent(scroll, &enter);
    REQUIRE(bar->isVisible());
    scroll->setAttribute(Qt::WA_UnderMouse, false);
    auto leave = QEvent(QEvent::Leave);
    QCoreApplication::sendEvent(scroll, &leave);
    REQUIRE(!bar->isVisible());
    panel.hide();
  }

  TEST_CASE("overlay_scroll_bar_of_fitting_content") {
    auto panel = AssetsPanel();
    panel.resize(242, 800);
    panel.show();
    QCoreApplication::processEvents();
    auto scroll = panel.findChild<QScrollArea*>("assets_scroll");
    REQUIRE(scroll);
    REQUIRE(scroll->verticalScrollBar()->maximum() == 0);
    auto bar = panel.findChild<QScrollBar*>("assets_overlay_bar");
    REQUIRE(bar);
    scroll->setAttribute(Qt::WA_UnderMouse, true);
    auto enter = QEnterEvent(QPointF(10, 10), QPointF(10, 10),
      scroll->mapToGlobal(QPointF(10, 10)));
    QCoreApplication::sendEvent(scroll, &enter);
    REQUIRE(!bar->isVisible());
    panel.hide();
  }

  TEST_CASE("list_view_icon") {
    auto panel = AssetsPanel();
    panel.set_grid_view(true);
    auto image =
      panel.get_view_button().icon().pixmap(QSize(24, 24), 1).toImage();
    for(auto y : {7, 12, 17}) {
      REQUIRE(qAlpha(image.pixel(6, y)) == 255);
      REQUIRE(qAlpha(image.pixel(9, y)) == 0);
      REQUIRE(qAlpha(image.pixel(15, y)) == 255);
      REQUIRE(qAlpha(image.pixel(6, y + 2)) == 0);
    }
  }

  TEST_CASE("highlight_on_canvas") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    auto highlighted = std::vector<NodeId>();
    auto messages = QStringList();
    panel.set_highlight_handler([&] (const auto& nodes) {
      highlighted = nodes;
    });
    panel.set_message_handler([&] (const auto& message) {
      messages.push_back(message);
    });
    panel.set_editor(&editor);
    editor.get_selection().select(ids.m_background);
    REQUIRE(panel.add_colors());
    auto swatch = panel.get_swatches().front();
    REQUIRE(panel.highlight_instances(swatch));
    REQUIRE(std::find(highlighted.begin(), highlighted.end(),
      ids.m_background) != highlighted.end());
    REQUIRE(editor.get_selection().is_empty());
    auto unused = Transaction(document);
    auto id = unused.add_swatch(
      ColorSwatch(NodeId(), "", make_color(1, 2, 3)));
    unused.commit();
    REQUIRE(!panel.highlight_instances(id));
    REQUIRE(highlighted.empty());
    REQUIRE(messages == QStringList({"0 objects use this color"}));
  }

  TEST_CASE("color_editing") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    editor.get_selection().select(ids.m_background);
    REQUIRE(panel.add_colors());
    auto swatch = panel.get_swatches().front();
    auto count = editor.get_history().get_undo_count();
    panel.edit_swatch(swatch);
    auto& picker = panel.get_color_picker();
    REQUIRE(picker.isVisible());
    picker.apply_color(make_color(0, 0, 255));
    picker.apply_color(make_color(0, 0, 128));
    picker.hide();
    REQUIRE(editor.get_history().get_undo_count() == count + 1);
    REQUIRE(editor.get_history().get_undo_label() == "Edit Color");
    REQUIRE(document.get_resources().m_swatches.front().m_color ==
      make_color(0, 0, 128));
  }

  TEST_CASE("color_editing_past_another_color") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    REQUIRE(editor.execute(std::make_unique<SetFillCommand>(
      std::vector{ids.m_ellipse}, SolidFill(make_color(0, 255, 0)))));
    editor.get_selection().select(ids.m_ellipse);
    REQUIRE(panel.add_colors());
    auto other = panel.get_swatches().front();
    editor.get_selection().select(ids.m_background);
    REQUIRE(panel.add_colors());
    auto swatches = panel.get_swatches();
    auto swatch = *std::find_if(swatches.begin(), swatches.end(),
      [&] (const auto& id) {
        return id != other;
      });
    auto count = editor.get_history().get_undo_count();
    panel.edit_swatch(swatch);
    auto& picker = panel.get_color_picker();
    picker.apply_color(make_color(0, 255, 0));
    picker.apply_color(make_color(0, 0, 255));
    picker.hide();
    REQUIRE(editor.get_history().get_undo_count() == count + 1);
    REQUIRE(panel.get_swatches() == swatches);
    auto get_color = [&] (const NodeId& id) {
      return std::get<SolidFill>(
        document.get(id).get_shape()->m_style.m_fill).m_color;
    };
    REQUIRE(get_color(ids.m_background) == make_color(0, 0, 255));
    REQUIRE(get_color(ids.m_ellipse) == make_color(0, 255, 0));
  }

  TEST_CASE("character_styles") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    editor.get_selection().select(ids.m_label);
    REQUIRE(panel.add_character_styles());
    REQUIRE(panel.get_entries(AssetSection::CHARACTER_STYLES) ==
      std::vector<QString>({QString("Roboto Medium %1 14pt").arg(EM_DASH)}));
    auto style = panel.get_character_styles().front();
    auto edited = document.get_resources().m_character_styles.front();
    edited.m_style.m_font.m_size = 20;
    REQUIRE(panel.replace_character_style(edited));
    REQUIRE(panel.apply_character_style(style));
    auto& text = *document.get(ids.m_label).get_text();
    REQUIRE(text.m_runs.front().m_character_style == style);
    REQUIRE(text.m_runs.front().m_style.m_font.m_size == 20);
    REQUIRE(panel.rename_character_style(style, "Body"));
    REQUIRE(document.get_resources().m_character_styles.front().m_name ==
      "Body");
    auto menu = std::unique_ptr<QMenu>(
      panel.make_character_style_menu(style, nullptr));
    REQUIRE(menu->actions().front()->text() == "Remove font");
    REQUIRE(!menu->actions().front()->isEnabled());
    REQUIRE(panel.delete_character_style(style));
    REQUIRE(panel.get_character_styles().empty());
  }

  TEST_CASE("search") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    REQUIRE(editor.execute(std::make_unique<AddSwatchCommand>(
      ColorSwatch(NodeId(), "Accent", make_color(0, 0, 255)))));
    REQUIRE(editor.execute(std::make_unique<AddSwatchCommand>(
      ColorSwatch(NodeId(), "", make_color(0xF5, 0xF5, 0xF5)))));
    {
      auto transaction = Transaction(document);
      auto style = CharacterStyle();
      style.m_style.m_font = Font("Roboto", "Bold", "Roboto-Bold", 12);
      transaction.add_character_style(style);
      transaction.commit();
    }
    auto accent = panel.get_swatches().back();
    auto group = panel.group_assets({accent});
    REQUIRE(panel.rename_group(group, "Brand"));
    auto field = panel.findChild<QLineEdit*>("assets_search_field");
    REQUIRE(field);
    REQUIRE(field->isEnabled());
    REQUIRE(field->placeholderText() == "Search document assets");
    REQUIRE(field->maxLength() == 248);
    auto find_label = [&] (const QString& text) {
      for(auto label : panel.findChildren<QLabel*>()) {
        if(label->text() == text) {
          return true;
        }
      }
      return false;
    };
    auto clear = static_cast<QAction*>(nullptr);
    for(auto action : field->actions()) {
      if(action->toolTip() == "Exit search") {
        clear = action;
      }
    }
    REQUIRE(clear);
    REQUIRE(!clear->isVisible());
    panel.set_selected_assets({accent});
    panel.set_search_text("  acc");
    REQUIRE(panel.get_search_text() == "acc");
    REQUIRE(field->text() == "acc");
    REQUIRE(clear->isVisible());
    REQUIRE(panel.get_selected_assets().empty());
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"Accent"}));
    REQUIRE(panel.get_entries(AssetSection::CHARACTER_STYLES).empty());
    REQUIRE(panel.get_entries(AssetSection::COMPONENTS).empty());
    REQUIRE(panel.get_group_names(AssetSection::COLORS).empty());
    REQUIRE(find_label("SEARCH"));
    REQUIRE(find_label("1 RESULT FROM DOCUMENT"));
    panel.set_search_text("0000ff");
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"Accent"}));
    panel.set_search_text("#f5");
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"#F5F5F5"}));
    panel.set_search_text("BRAND");
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"Accent"}));
    panel.set_search_text("col");
    REQUIRE(panel.get_entries(AssetSection::COLORS).size() == 2);
    REQUIRE(find_label("2 RESULTS FROM DOCUMENT"));
    panel.set_search_text("butt");
    REQUIRE(panel.get_entries(AssetSection::COMPONENTS) ==
      std::vector<QString>({"Button"}));
    panel.set_search_text("12 roboto");
    REQUIRE(panel.get_entries(AssetSection::CHARACTER_STYLES).size() == 1);
    panel.set_search_text("bold");
    REQUIRE(panel.is_no_result_shown());
    REQUIRE(find_label("0 RESULTS FROM DOCUMENT"));
    REQUIRE(find_label("No results found"));
    REQUIRE(!panel.is_empty_shown());
    panel.set_search_text("\"ccen\"");
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"Accent"}));
    panel.set_search_text("\"ac nt\"");
    REQUIRE(panel.is_no_result_shown());
    panel.set_search_text("acc");
    REQUIRE(panel.rename_swatch(accent, "Primary"));
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"Primary"}));
    panel.set_search_text("acc");
    REQUIRE(panel.is_no_result_shown());
    field->setText("prim");
    auto escape = QKeyEvent(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(field, &escape);
    REQUIRE(panel.get_search_text().isEmpty());
    REQUIRE(panel.get_entries(AssetSection::COLORS).size() == 2);
    REQUIRE(find_label("DOCUMENT ASSETS"));
    REQUIRE(panel.get_group_names(AssetSection::COLORS) ==
      std::vector<QString>({"Brand"}));
    panel.set_search_text("prim");
    REQUIRE(clear->isVisible());
    clear->trigger();
    REQUIRE(panel.get_search_text().isEmpty());
    REQUIRE(!clear->isVisible());
    panel.set_search_text("\"\"");
    REQUIRE(clear->isVisible());
    REQUIRE(find_label("DOCUMENT ASSETS"));
    REQUIRE(panel.get_entries(AssetSection::COLORS).size() == 2);
    panel.set_search_text("prim");
    auto other = Document();
    panel.set_document(&other);
    REQUIRE(panel.get_search_text().isEmpty());
    REQUIRE(field->text().isEmpty());
    REQUIRE(panel.is_empty_shown());
  }

  TEST_CASE("search_details") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    REQUIRE(editor.execute(std::make_unique<AddSwatchCommand>(
      ColorSwatch(NodeId(), "Accent", make_color(0, 0, 255)))));
    {
      auto transaction = Transaction(document);
      auto style = CharacterStyle();
      style.m_name = "Heading";
      style.m_style.m_font = Font("Roboto", "Bold", "Roboto-Bold", 14);
      style.m_style.m_letter_spacing = 20;
      style.m_style.m_is_underlined = true;
      style.m_line_height = 24;
      transaction.add_character_style(style);
      style.m_name = "Body";
      style.m_style = TextStyle();
      style.m_style.m_font = Font("Roboto", "Regular", "Roboto-Regular", 12);
      style.m_line_height = std::nullopt;
      transaction.add_character_style(style);
      transaction.commit();
    }
    auto accent = panel.get_swatches().back();
    auto outer = panel.group_assets({accent});
    REQUIRE(panel.rename_group(outer, "Brand"));
    auto details = [&] {
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
      auto texts = std::vector<QString>();
      for(auto label : panel.findChildren<QLabel*>("asset_detail")) {
        texts.push_back(label->text());
      }
      return texts;
    };
    REQUIRE(details().empty());
    panel.set_search_text("accent");
    REQUIRE(details() == std::vector<QString>({"Brand"}));
    panel.set_search_text("heading");
    REQUIRE(details() == std::vector<QString>({"Roboto Bold " + EM_DASH +
      " 14pt, Underline, Line spacing: 24pt, Character spacing: 20"}));
    panel.set_search_text("body");
    REQUIRE(details() == std::vector<QString>(
      {"Roboto " + EM_DASH + " 12pt, Character spacing: 0"}));
  }

  TEST_CASE("shorten_group_path") {
    auto metrics = QFontMetrics(QApplication::font());
    auto width = [&] (const QString& path) {
      return metrics.horizontalAdvance(path);
    };
    auto groups = QStringList({"Brand", "Primary Colors Group",
      "Secondary Colors Group", "Accents"});
    auto full = QString(
      "Brand / Primary Colors Group / Secondary Colors Group / Accents");
    REQUIRE(shorten_group_path(groups, metrics, width(full) + 1) == full);
    auto second = QString("Brand / ... / Secondary Colors Group / Accents");
    REQUIRE(shorten_group_path(groups, metrics, width(full)) == second);
    auto third = QString("Brand / ... / Accents");
    REQUIRE(shorten_group_path(groups, metrics, width(second)) == third);
    REQUIRE(shorten_group_path(groups, metrics, width(third)) ==
      "... / Accents");
    REQUIRE(shorten_group_path(groups, metrics, 1) == "... / Accents");
    REQUIRE(shorten_group_path({"Brand", "Accents"}, metrics, 1) ==
      "... / Accents");
    REQUIRE(shorten_group_path({"Primary Colors Group"}, metrics, 1) ==
      "Primary Colors Group");
  }

  TEST_CASE("missing_fonts") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_missing_font_delay(std::chrono::milliseconds(0));
    panel.set_font_styles([] (const QString& family) {
      if(family == "Roboto") {
        return QStringList({"Regular", "Bold"});
      }
      return QStringList();
    });
    panel.set_editor(&editor);
    {
      auto transaction = Transaction(document);
      auto style = CharacterStyle();
      style.m_style.m_font = Font("Roboto", "Medium", "Roboto-Medium", 14);
      transaction.add_character_style(style);
      transaction.commit();
    }
    auto expected = MissingFont();
    expected.m_family = "Roboto";
    expected.m_style = "Medium";
    expected.m_instances = 1;
    expected.m_unlinked_instances = 1;
    REQUIRE(panel.get_missing_fonts() == std::vector({expected}));
    REQUIRE(get_missing_font_label(expected) ==
      "Roboto Medium " + EM_DASH + " 1 instance");
    auto rows = [&] {
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
      return panel.findChildren<QWidget*>("missing_font_row").size();
    };
    REQUIRE(panel.is_missing_fonts_collapsed());
    REQUIRE(panel.findChild<QWidget*>("missing_fonts"));
    REQUIRE(rows() == 0);
    panel.set_missing_fonts_collapsed(false);
    REQUIRE(rows() == 1);
    REQUIRE(panel.findChild<QWidget*>("missing_font_row")->height() == 40);
    panel.set_search_text("hello");
    REQUIRE(rows() == 0);
    panel.set_search_text("");
    REQUIRE(rows() == 1);
    auto menu = std::unique_ptr<QMenu>(
      panel.make_missing_font_menu(expected, nullptr));
    auto labels = QStringList();
    for(auto action : menu->actions()) {
      labels.push_back(action->text());
    }
    REQUIRE(labels == QStringList({"Replace font", "Highlight on canvas"}));
    auto highlighted = std::vector<NodeId>();
    panel.set_highlight_handler([&] (const auto& nodes) {
      highlighted = nodes;
    });
    REQUIRE(panel.highlight_missing_font(expected));
    REQUIRE(highlighted == std::vector({ids.m_label}));
    REQUIRE(panel.replace_missing_font(expected, "Roboto", "Bold"));
    REQUIRE(editor.get_history().get_undo_label() == "Replace Font");
    auto& font = document.get(ids.m_label).get_text()->m_runs.front().
      m_style.m_font;
    REQUIRE(font.m_family == "Roboto");
    REQUIRE(font.m_style == "Bold");
    REQUIRE(document.get_resources().m_character_styles.front().m_style.
      m_font.m_style == "Bold");
    REQUIRE(panel.get_missing_fonts() == std::vector({expected}));
    QCoreApplication::processEvents();
    REQUIRE(panel.get_missing_fonts().empty());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    REQUIRE(!panel.findChild<QWidget*>("missing_fonts"));
  }

  TEST_CASE("missing_font_with_instance_selected") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_missing_font_delay(std::chrono::milliseconds(0));
    panel.set_font_styles([] (const QString&) {
      return QStringList({"Regular", "Bold"});
    });
    panel.set_editor(&editor);
    editor.get_selection().select(ids.m_instance);
    auto missing = MissingFont();
    missing.m_family = "Roboto";
    missing.m_style = "Medium";
    REQUIRE(panel.replace_missing_font(missing, "Roboto", "Bold"));
    REQUIRE(document.get(ids.m_reference).get_reference());
    REQUIRE(editor.undo());
    REQUIRE(document.get(ids.m_reference).get_reference());
  }

  TEST_CASE("filters") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    REQUIRE(editor.execute(std::make_unique<AddSwatchCommand>(
      ColorSwatch(NodeId(), "Accent", make_color(0, 0, 255)))));
    auto& button = panel.get_filter_button();
    REQUIRE(button.isEnabled());
    REQUIRE(button.toolTip() == "Filter");
    REQUIRE(!panel.get_filter().is_active());
    button.click();
    auto popup = panel.findChild<QFrame*>("assets_filter_popup");
    REQUIRE(popup);
    REQUIRE(popup->isVisible());
    auto rows = [&] {
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
      auto labels = QStringList();
      for(auto child : popup->findChildren<QWidget*>()) {
        if(auto title = qobject_cast<QLabel*>(child)) {
          labels.push_back(title->text());
        } else if(auto option = qobject_cast<QPushButton*>(child)) {
          labels.push_back(option->text() +
            (option->isChecked() ? "*" : "") +
            (option->isEnabled() ? "" : "-"));
        }
      }
      return labels;
    };
    auto option = [&] (const QString& text) {
      for(auto child : popup->findChildren<QPushButton*>()) {
        if(child->text() == text && !child->isHidden()) {
          return child;
        }
      }
      return static_cast<QPushButton*>(nullptr);
    };
    REQUIRE(rows() == QStringList({"FILTER BY TYPE", "Colors", "Components",
      "FILTER BY SOURCE", "Local assets", "Clear filters-"}));
    option("Colors")->click();
    REQUIRE(popup->isVisible());
    REQUIRE(panel.get_filter().m_sections ==
      std::vector<AssetSection>({AssetSection::COLORS}));
    REQUIRE(rows() == QStringList({"FILTER BY TYPE", "Colors*", "Components",
      "FILTER BY SOURCE", "Local assets", "Clear filters"}));
    REQUIRE(panel.get_entries(AssetSection::COLORS) ==
      std::vector<QString>({"Accent"}));
    REQUIRE(panel.get_entries(AssetSection::COMPONENTS).empty());
    REQUIRE(!panel.is_empty_shown());
    popup->hide();
    panel.set_search_text("butt");
    REQUIRE(panel.is_no_result_shown());
    auto clear = panel.findChild<QToolButton*>("clear_filters_link");
    REQUIRE(clear);
    clear->click();
    REQUIRE(!panel.get_filter().is_active());
    REQUIRE(panel.get_entries(AssetSection::COMPONENTS) ==
      std::vector<QString>({"Button"}));
    panel.set_filter(AssetFilter(
      std::vector<AssetSection>({AssetSection::COMPONENTS}), true));
    panel.set_search_text(QString());
    REQUIRE(panel.get_filter().m_is_local);
    REQUIRE(panel.get_entries(AssetSection::COLORS).empty());
    REQUIRE(panel.get_entries(AssetSection::COMPONENTS) ==
      std::vector<QString>({"Button"}));
    button.click();
    option("Clear filters")->click();
    REQUIRE(!panel.get_filter().is_active());
    popup->hide();
    auto empty = Document();
    panel.set_document(&empty);
    REQUIRE(!button.isEnabled());
  }

  TEST_CASE("recent_searches") {
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    auto panel = AssetsPanel();
    panel.set_editor(&editor);
    panel.resize(300, 600);
    panel.show();
    auto stored = QStringList();
    panel.set_recent_search_handler([&] (const QStringList& searches) {
      stored = searches;
    });
    panel.set_recent_search_delay(std::chrono::milliseconds(0));
    auto field = panel.findChild<QLineEdit*>("assets_search_field");
    auto click = [&] {
      auto point = QPointF(field->rect().center());
      auto press = QMouseEvent(QEvent::MouseButtonPress, point,
        field->mapToGlobal(point), Qt::LeftButton, Qt::LeftButton,
        Qt::NoModifier);
      QApplication::sendEvent(field, &press);
      auto release = QMouseEvent(QEvent::MouseButtonRelease, point,
        field->mapToGlobal(point), Qt::LeftButton, Qt::NoButton,
        Qt::NoModifier);
      QApplication::sendEvent(field, &release);
    };
    click();
    REQUIRE(!panel.is_recent_searches_shown());
    panel.set_search_text("butt");
    QCoreApplication::processEvents();
    panel.set_search_text("  ");
    QCoreApplication::processEvents();
    panel.set_search_text("color");
    QCoreApplication::processEvents();
    panel.set_search_text("butt");
    QCoreApplication::processEvents();
    REQUIRE(panel.get_recent_searches() == QStringList({"butt", "color"}));
    REQUIRE(stored == panel.get_recent_searches());
    panel.set_search_text(QString());
    click();
    REQUIRE(panel.is_recent_searches_shown());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    auto searches = panel.findChildren<QToolButton*>("recent_search");
    REQUIRE(searches.size() == 2);
    searches.back()->click();
    REQUIRE(!panel.is_recent_searches_shown());
    REQUIRE(panel.get_search_text() == "color");
    panel.set_search_text(QString());
    click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    auto removes = panel.findChildren<QToolButton*>("recent_search_remove");
    removes.front()->click();
    REQUIRE(stored == QStringList({"color"}));
    REQUIRE(panel.is_recent_searches_shown());
    panel.findChild<QToolButton*>("recent_searches_clear")->click();
    REQUIRE(stored.isEmpty());
    REQUIRE(!panel.is_recent_searches_shown());
    auto many = QStringList();
    for(auto i = 0; i != 20; ++i) {
      many.push_back(QString::number(i));
    }
    panel.set_recent_searches(many);
    REQUIRE(panel.get_recent_searches().size() == 15);
    click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    REQUIRE(panel.findChildren<QToolButton*>("recent_search").size() == 5);
    panel.hide();
  }

  TEST_CASE("component_mime_data") {
    auto component = generate_node_id();
    auto data = std::unique_ptr<QMimeData>(make_component_mime_data(component));
    REQUIRE(data->hasFormat(COMPONENT_MIME_TYPE));
    REQUIRE(read_component_mime_data(*data) == component);
    auto other = QMimeData();
    other.setText("text");
    REQUIRE(!read_component_mime_data(other));
  }

  TEST_CASE("swap_cursor") {
    auto cursor = make_swap_cursor().toImage();
    REQUIRE(cursor.size() == QSize(32, 32));
    REQUIRE(cursor.pixelColor(2, 6) == QColor(Qt::black));
    REQUIRE(cursor.pixelColor(31, 0).alpha() == 0);
    REQUIRE(cursor.pixelColor(21, 17).alpha() > 0);
  }
}

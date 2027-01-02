#include <algorithm>
#include <cmath>
#include <memory>
#include <unordered_set>
#include <vector>
#include <doctest/doctest.h>
#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QDropEvent>
#include <QFont>
#include <QFontMetrics>
#include <QHeaderView>
#include <QHelpEvent>
#include <QHoverEvent>
#include <QImage>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QMouseEvent>
#include <QPalette>
#include <QRect>
#include <QToolButton>
#include <QTreeView>
#include <QWidget>
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Localization/Localization.hpp"
#include "Rellu/Ui/LayersPanel.hpp"
#include "Rellu/Ui/ToolTips.hpp"
#include "Rellu/Ui/XdMenus.hpp"
#include "TestDocument.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  struct LanguageScope {
    explicit LanguageScope(Language language) {
      set_language(language);
    }

    ~LanguageScope() {
      set_language(Language::ENGLISH);
    }
  };

  void click(QTreeView& view, const QModelIndex& index, bool is_icon,
      Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    auto rect = view.visualRect(index);
    auto point = QPointF(is_icon ? rect.left() + 4 : rect.center().x(),
      rect.center().y());
    auto press = QMouseEvent(QEvent::MouseButtonPress, point,
      view.viewport()->mapToGlobal(point), Qt::LeftButton, Qt::LeftButton,
      modifiers);
    QCoreApplication::sendEvent(view.viewport(), &press);
    auto release = QMouseEvent(QEvent::MouseButtonRelease, point,
      view.viewport()->mapToGlobal(point), Qt::LeftButton, Qt::NoButton,
      modifiers);
    QCoreApplication::sendEvent(view.viewport(), &release);
  }

  struct DropHandler : QTreeView {
    using QTreeView::dropEvent;
  };

  void send_drop(QTreeView& view, QDropEvent& event) {
    auto handler = &DropHandler::dropEvent;
    (view.*handler)(&event);
  }

  void hover(QTreeView& view, const QModelIndex& index) {
    auto point = QPointF(view.visualRect(index).center());
    auto event = QHoverEvent(QEvent::HoverMove, point,
      view.viewport()->mapToGlobal(point), QPointF(-1, -1));
    QCoreApplication::sendEvent(view.viewport(), &event);
  }

  bool is_blank(QTreeView& view, const QRect& area) {
    auto image = view.viewport()->grab().toImage();
    auto color = image.pixel(area.topLeft());
    for(auto y = area.top(); y <= area.bottom(); ++y) {
      for(auto x = area.left(); x <= area.right(); ++x) {
        if(image.pixel(x, y) != color) {
          return false;
        }
      }
    }
    return true;
  }
}

TEST_SUITE("LayersPanel") {
  TEST_CASE("current") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto panel = LayersPanel();
    auto changes = std::vector<NodeId>();
    panel.set_current_handler([&] (const auto& current) {
      changes.push_back(current);
    });
    panel.set_document(&document);
    REQUIRE(panel.get_current().is_nil());
    panel.set_current(ids.m_label);
    REQUIRE(panel.get_current() == ids.m_label);
    REQUIRE(changes == std::vector<NodeId>({ids.m_label}));
    auto& model = panel.get_model();
    REQUIRE(panel.get_view().isExpanded(model.find(ids.m_card)));
    REQUIRE(panel.get_view().isExpanded(model.find(ids.m_artboard)));
    panel.get_view().setCurrentIndex(model.find(ids.m_loose));
    REQUIRE(panel.get_current() == ids.m_loose);
    panel.set_current(ids.m_master_shape);
    REQUIRE(panel.get_current().is_nil());
    REQUIRE(changes ==
      std::vector<NodeId>({ids.m_label, ids.m_loose, NodeId()}));
  }

  TEST_CASE("removed_current") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto panel = LayersPanel();
    panel.set_document(&document);
    panel.set_current(ids.m_background);
    {
      auto transaction = Transaction(document);
      transaction.remove(ids.m_card);
      transaction.commit();
    }
    REQUIRE(panel.get_current().is_nil());
    panel.set_current(ids.m_ellipse);
    REQUIRE(panel.get_current() == ids.m_ellipse);
    panel.set_document(nullptr);
    REQUIRE(panel.get_current().is_nil());
  }

  TEST_CASE("editor_selection") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    REQUIRE(panel.get_editor() == &editor);
    auto& model = panel.get_model();
    auto& view = panel.get_view();
    editor.get_selection().select(
      std::vector<NodeId>({ids.m_ellipse, ids.m_label}));
    REQUIRE(panel.get_current() == ids.m_label);
    REQUIRE(view.selectionModel()->isSelected(model.find(ids.m_ellipse)));
    REQUIRE(view.selectionModel()->isSelected(model.find(ids.m_label)));
    REQUIRE(view.isExpanded(model.find(ids.m_card)));
    REQUIRE(view.currentIndex() == model.find(ids.m_label));
    REQUIRE(view.selectionModel()->selectedRows().size() == 2);
    editor.get_selection().clear();
    REQUIRE(view.selectionModel()->selectedRows().isEmpty());
    REQUIRE(panel.get_current().is_nil());
    panel.set_current(ids.m_card);
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector<NodeId>({ids.m_card}));
    panel.set_editor(nullptr);
    REQUIRE(panel.get_current().is_nil());
    REQUIRE(model.rowCount() == 0);
  }

  TEST_CASE("scope") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    auto& model = panel.get_model();
    auto& view = panel.get_view();
    REQUIRE(panel.get_scope().is_nil());
    REQUIRE(panel.get_heading() == "ARTBOARDS");
    REQUIRE(!view.rootIndex().isValid());
    editor.get_selection().select(ids.m_artboard);
    REQUIRE(panel.get_scope().is_nil());
    editor.get_selection().select(ids.m_label);
    REQUIRE(panel.get_scope() == ids.m_artboard);
    REQUIRE(panel.get_heading() == "HOME");
    REQUIRE(view.rootIndex() == model.find(ids.m_artboard));
    {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_artboard).m_header;
      header.m_name = "Start";
      transaction.replace_header(header);
      transaction.commit();
    }
    REQUIRE(panel.get_heading() == "START");
    editor.get_selection().select(ids.m_loose);
    REQUIRE(panel.get_scope() == LayersModel::PASTEBOARD);
    REQUIRE(panel.get_heading() == "PASTEBOARD");
    REQUIRE(view.rootIndex() == model.find(LayersModel::PASTEBOARD));
    editor.get_selection().clear();
    REQUIRE(panel.get_scope().is_nil());
    REQUIRE(panel.get_heading() == "ARTBOARDS");
    REQUIRE(!view.rootIndex().isValid());
  }

  TEST_CASE("context_rows") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(300, 600);
    auto& model = panel.get_model();
    auto& view = panel.get_view();
    REQUIRE(view.indentation() == 20);
    auto palette = view.palette();
    palette.setColor(QPalette::Base, QColor(0xF5, 0xF5, 0xF5));
    view.setPalette(palette);
    editor.get_selection().select(ids.m_label);
    REQUIRE(editor.get_context().enter(ids.m_card));
    panel.show();
    QCoreApplication::processEvents();
    auto color_of = [&] (const NodeId& id) {
      auto rect = view.visualRect(model.find(id));
      auto image = view.viewport()->grab().toImage();
      return image.pixelColor(1, rect.center().y());
    };
    REQUIRE(color_of(ids.m_card) == QColor(0xFF, 0xFF, 0xFF));
    REQUIRE(color_of(ids.m_background) == QColor(0xFF, 0xFF, 0xFF));
    REQUIRE(color_of(ids.m_ellipse) == QColor(0xF5, 0xF5, 0xF5));
    editor.get_context().exit();
    QCoreApplication::processEvents();
    REQUIRE(color_of(ids.m_card) == QColor(0xF5, 0xF5, 0xF5));
    panel.hide();
  }

  TEST_CASE("elided_name_tool_tip") {
    auto filter = ToolTipFilter();
    QCoreApplication::instance()->installEventFilter(&filter);
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(240, 600);
    editor.get_selection().select(ids.m_ellipse);
    panel.show();
    QCoreApplication::processEvents();
    auto& model = panel.get_model();
    auto& view = panel.get_view();
    auto find_tip = [] {
      for(auto widget : QApplication::topLevelWidgets()) {
        if(widget->objectName() == "rellu_tool_tip" && widget->isVisible()) {
          return widget;
        }
      }
      return static_cast<QWidget*>(nullptr);
    };
    auto hover = [&] (const NodeId& id) {
      auto center = view.visualRect(model.find(id)).center();
      auto help = QHelpEvent(
        QEvent::ToolTip, center, view.viewport()->mapToGlobal(center));
      QCoreApplication::sendEvent(view.viewport(), &help);
    };
    hover(ids.m_card);
    REQUIRE(!find_tip());
    {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_card).m_header;
      header.m_name = "Rectangle with a very long name that the row has to "
        "elide because it is far too wide END";
      transaction.replace_header(header);
      transaction.commit();
    }
    QCoreApplication::processEvents();
    hover(ids.m_card);
    auto tip = find_tip();
    REQUIRE(tip);
    REQUIRE(tip->height() > 2 * QFontMetrics(QApplication::font()).height());
    QCoreApplication::instance()->removeEventFilter(&filter);
  }

  TEST_CASE("pasteboard") {
    auto scope = LanguageScope(Language::GERMAN);
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    auto& model = panel.get_model();
    auto& view = panel.get_view();
    panel.resize(300, 600);
    panel.show();
    auto pasteboard = model.find(LayersModel::PASTEBOARD);
    auto name = model.data(pasteboard, Qt::DisplayRole).toString();
    editor.get_selection().select(ids.m_ellipse);
    view.setCurrentIndex(pasteboard);
    REQUIRE(panel.get_scope().is_nil());
    REQUIRE(view.selectionModel()->isSelected(pasteboard));
    REQUIRE(editor.get_selection().is_empty());
    REQUIRE(panel.get_current().is_nil());
    auto center = view.visualRect(pasteboard).center();
    auto click = QMouseEvent(QEvent::MouseButtonDblClick, QPointF(center),
      view.viewport()->mapToGlobal(QPointF(center)), Qt::LeftButton,
      Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(view.viewport(), &click);
    auto heading = panel.get_heading();
    set_language(Language::ENGLISH);
    REQUIRE(name == QString::fromUtf8("Montagefl\xC3\xA4" "che"));
    REQUIRE(heading == QString::fromUtf8("MONTAGEFL\xC3\x84" "CHE"));
    REQUIRE(panel.get_scope() == LayersModel::PASTEBOARD);
    REQUIRE(view.rootIndex() == pasteboard);
    REQUIRE(!model.data(pasteboard, Qt::DecorationRole).isNull());
    REQUIRE(!model.flags(pasteboard).testFlag(Qt::ItemIsEditable));
    REQUIRE(!model.flags(pasteboard).testFlag(Qt::ItemIsDragEnabled));
    REQUIRE(model.flags(pasteboard).testFlag(Qt::ItemIsDropEnabled));
    auto buttons = panel.findChildren<QToolButton*>();
    auto back = std::find_if(buttons.begin(), buttons.end(),
      [] (const auto& button) {
        return button->objectName() == "panel_button" && !button->menu();
      });
    REQUIRE(back != buttons.end());
    (*back)->click();
    REQUIRE(panel.get_scope().is_nil());
    REQUIRE(!view.rootIndex().isValid());
    editor.get_selection().select(ids.m_loose);
    REQUIRE(panel.get_scope() == LayersModel::PASTEBOARD);
    (*back)->click();
    REQUIRE(panel.get_scope().is_nil());
    REQUIRE(editor.get_selection().is_empty());
    {
      auto transaction = Transaction(document);
      transaction.remove(ids.m_artboard);
      transaction.commit();
    }
    REQUIRE(!model.find(LayersModel::PASTEBOARD).isValid());
    REQUIRE(model.find(ids.m_loose).parent() == QModelIndex());
    panel.hide();
  }

  TEST_CASE("canvas") {
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      transaction.remove(ids.m_artboard);
      transaction.commit();
    }
    auto folder = NodeId();
    {
      auto transaction = Transaction(document);
      folder = transaction.append(NodeId(), make_header("Folder"), Group());
      transaction.append(
        folder, make_header("Inner"), make_rectangle_shape(5, 5));
      transaction.commit();
    }
    auto panel = LayersPanel();
    panel.set_document(&document);
    panel.resize(300, 600);
    panel.show();
    auto& view = panel.get_view();
    auto& model = panel.get_model();
    REQUIRE(panel.get_heading() == "CANVAS");
    REQUIRE(view.itemsExpandable());
    REQUIRE(!view.rootIsDecorated());
    REQUIRE(panel.get_scope().is_nil());
    auto index = model.find(folder);
    REQUIRE(model.data(index, LayersModel::EXPANDED_ICON_ROLE).isValid());
    REQUIRE(!model.data(model.find(ids.m_loose),
      LayersModel::EXPANDED_ICON_ROLE).isValid());
    click(view, index, true);
    REQUIRE(view.isExpanded(index));
    REQUIRE(panel.get_current() == folder);
    click(view, index, true);
    REQUIRE(!view.isExpanded(index));
    REQUIRE(panel.get_current() == folder);
    panel.hide();
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(0, 0, 10, 10);
      transaction.append(NodeId(), make_header("Board"), artboard);
      transaction.commit();
    }
    REQUIRE(panel.get_heading() == "ARTBOARDS");
    REQUIRE(!panel.get_view().itemsExpandable());
  }

  TEST_CASE("rename") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    auto& model = panel.get_model();
    REQUIRE(!model.flags(model.find(ids.m_card)).testFlag(
      Qt::ItemIsEditable));
    REQUIRE(!panel.rename(ids.m_card));
    panel.set_editor(&editor);
    auto index = model.find(ids.m_card);
    REQUIRE(model.flags(index).testFlag(Qt::ItemIsEditable));
    REQUIRE(!model.flags(model.find(ids.m_card, LayersModel::LOCK)).testFlag(
      Qt::ItemIsEditable));
    REQUIRE(model.setData(index, QString("Panel"), Qt::EditRole));
    REQUIRE(document.get(ids.m_card).m_header.m_name == "Panel");
    REQUIRE(editor.get_history().get_undo_label() == "Rename");
    REQUIRE(!model.setData(index, QString(" "), Qt::EditRole));
    REQUIRE(document.get(ids.m_card).m_header.m_name == "Panel");
  }

  TEST_CASE("tree_selection") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    auto activations = std::vector<NodeId>();
    panel.set_activation_handler([&] (const auto& id) {
      activations.push_back(id);
    });
    panel.set_editor(&editor);
    auto& model = panel.get_model();
    auto& view = panel.get_view();
    view.setCurrentIndex(model.find(ids.m_ellipse));
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector<NodeId>({ids.m_ellipse}));
    REQUIRE(activations == std::vector<NodeId>({ids.m_ellipse}));
    view.selectionModel()->setCurrentIndex(model.find(ids.m_loose),
      QItemSelectionModel::Select | QItemSelectionModel::Rows);
    auto& selection = editor.get_selection();
    REQUIRE(selection.get_size() == 2);
    REQUIRE(selection.contains(ids.m_ellipse));
    REQUIRE(selection.contains(ids.m_loose));
    REQUIRE(selection.get_primary() == ids.m_loose);
    REQUIRE(panel.get_current() == ids.m_loose);
    REQUIRE(activations == std::vector<NodeId>({ids.m_ellipse, ids.m_loose}));
    view.selectionModel()->select(model.find(ids.m_ellipse),
      QItemSelectionModel::Deselect | QItemSelectionModel::Rows);
    REQUIRE(selection.get_nodes() == std::vector<NodeId>({ids.m_loose}));
  }

  TEST_CASE("selection_across_containers") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    auto& model = panel.get_model();
    auto& rows = *panel.get_view().selectionModel();
    auto& selection = editor.get_selection();
    auto get_rows = [&] {
      auto nodes = std::vector<NodeId>();
      for(auto& row : rows.selectedRows(LayersModel::NAME)) {
        nodes.push_back(model.get_id(row));
      }
      return nodes;
    };
    auto add = [&] (const NodeId& id) {
      rows.setCurrentIndex(model.find(id), QItemSelectionModel::NoUpdate);
      rows.select(model.find(id),
        QItemSelectionModel::Toggle | QItemSelectionModel::Rows);
    };
    panel.get_view().setCurrentIndex(model.find(ids.m_reference));
    REQUIRE(editor.get_context().get_container() == ids.m_instance);
    add(ids.m_ellipse);
    REQUIRE(selection.get_nodes() ==
      std::vector{ids.m_instance, ids.m_ellipse});
    REQUIRE(get_rows().size() == 2);
    REQUIRE(std::ranges::contains(get_rows(), ids.m_instance));
    REQUIRE(editor.get_context().get_container().is_nil());
    add(ids.m_reference);
    REQUIRE(selection.get_nodes() ==
      std::vector{ids.m_ellipse, ids.m_instance});
    REQUIRE(get_rows().size() == 2);
    panel.get_view().setCurrentIndex(model.find(ids.m_ellipse));
    auto range = QItemSelection();
    for(auto& id :
        {ids.m_ellipse, ids.m_background, ids.m_reference, ids.m_card}) {
      range.select(model.find(id), model.find(id));
    }
    rows.setCurrentIndex(
      model.find(ids.m_card), QItemSelectionModel::NoUpdate);
    rows.select(range,
      QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    REQUIRE(selection.get_nodes() == std::vector{ids.m_ellipse, ids.m_card});
  }

  TEST_CASE("deselected_row") {
    auto document = Document();
    auto layers = std::vector<std::vector<NodeId>>();
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(0, 0, 100, 100);
      auto root =
        transaction.append(NodeId(), make_header("Home"), artboard);
      for(auto i = 0; i != 3; ++i) {
        auto group =
          transaction.append(root, make_header("Group"), Group());
        layers.emplace_back();
        for(auto j = 0; j != 3; ++j) {
          layers.back().push_back(transaction.append(
            group, make_header("Layer"), make_rectangle_shape(10, 10)));
        }
      }
      transaction.commit();
    }
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(300, 900);
    panel.show();
    auto& selection = editor.get_selection();
    auto nodes = std::vector<NodeId>();
    for(auto& group : layers) {
      nodes.insert(nodes.end(), group.begin(), group.end());
    }
    selection.select(nodes);
    auto& view = panel.get_view();
    auto& model = panel.get_model();
    click(view, model.find(layers[1][1]), false, Qt::ControlModifier);
    std::erase(nodes, layers[1][1]);
    REQUIRE(selection.get_nodes() == nodes);
    REQUIRE(view.selectionModel()->selectedIndexes().size() ==
      LayersModel::COLUMN_COUNT * static_cast<int>(nodes.size()));
    for(auto& node : nodes) {
      REQUIRE(view.selectionModel()->isSelected(model.find(node)));
    }
  }

  TEST_CASE("range_end") {
    auto document = Document();
    auto groups = std::vector<NodeId>();
    auto layers = std::vector<std::vector<NodeId>>();
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(0, 0, 100, 100);
      auto root =
        transaction.append(NodeId(), make_header("Home"), artboard);
      for(auto i = 0; i != 3; ++i) {
        groups.push_back(
          transaction.append(root, make_header("Group"), Group()));
        layers.emplace_back();
        for(auto j = 0; j != 3; ++j) {
          layers.back().push_back(transaction.append(
            groups.back(), make_header("Layer"),
            make_rectangle_shape(10, 10)));
        }
      }
      transaction.commit();
    }
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(300, 900);
    panel.show();
    auto& view = panel.get_view();
    auto& model = panel.get_model();
    auto& selection = editor.get_selection();
    view.expandAll();
    auto extend = [&] (Qt::Key key) {
      auto event = QKeyEvent(QEvent::KeyPress, key, Qt::ShiftModifier);
      QCoreApplication::sendEvent(&view, &event);
    };
    auto require_range = [&] (std::vector<NodeId> ids) {
      REQUIRE(selection.get_primary() == ids.back());
      REQUIRE(model.get_id(view.currentIndex()) == ids.back());
      auto nodes = selection.get_nodes();
      std::ranges::sort(nodes);
      std::ranges::sort(ids);
      REQUIRE(nodes == ids);
    };
    click(view, model.find(layers[2][1]), false);
    auto range = std::vector{layers[2][1], layers[2][0], layers[1][2],
      layers[1][1], layers[1][0], layers[0][2], layers[0][1], layers[0][0]};
    extend(Qt::Key_End);
    require_range(range);
    range.pop_back();
    extend(Qt::Key_Up);
    require_range(range);
    range.pop_back();
    extend(Qt::Key_Up);
    require_range(range);
    range.back() = groups[0];
    extend(Qt::Key_Up);
    require_range(range);
    range.pop_back();
    extend(Qt::Key_Up);
    require_range(range);
    range.push_back(groups[0]);
    extend(Qt::Key_Down);
    require_range(range);
    range.back() = layers[0][2];
    extend(Qt::Key_Down);
    require_range(range);
  }

  TEST_CASE("many_selected_rows") {
    auto document = Document();
    auto groups = std::vector<NodeId>();
    auto layers = std::vector<std::vector<NodeId>>();
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(0, 0, 100, 100);
      auto root =
        transaction.append(NodeId(), make_header("Home"), artboard);
      for(auto i = 0; i != 200; ++i) {
        auto header = make_header("Group");
        header.m_is_locked = i % 7 == 0;
        header.m_is_visible = i % 5 != 0;
        groups.push_back(transaction.append(root, header, Group()));
        layers.emplace_back();
        for(auto j = 0; j != 3; ++j) {
          auto header = make_header("Layer");
          header.m_is_locked = j == 1;
          header.m_is_visible = j != 2;
          layers.back().push_back(transaction.append(
            groups.back(), header, make_rectangle_shape(10, 10)));
        }
      }
      transaction.commit();
    }
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(300, 900);
    panel.show();
    auto& selection = editor.get_selection();
    selection.select(layers.back().back());
    auto& model = panel.get_model();
    auto& view = panel.get_view();
    view.expandAll();
    auto is_collapsed = [] (auto i) {
      return i % 10 == 4;
    };
    for(auto i = 0; i != 200; ++i) {
      view.setExpanded(model.find(groups[i]), !is_collapsed(i));
    }
    auto expected = std::unordered_set<NodeId>();
    for(auto i = 0; i != 200; ++i) {
      if(is_collapsed(i)) {
        expected.insert(groups[i]);
      } else {
        expected.insert(layers[i].begin(), layers[i].end());
      }
    }
    auto require_selected = [&] (const std::unordered_set<NodeId>& ids) {
      auto& nodes = selection.get_nodes();
      REQUIRE(nodes.size() == ids.size());
      REQUIRE(std::unordered_set<NodeId>(nodes.begin(), nodes.end()) == ids);
      auto rows = view.selectionModel()->selectedRows(LayersModel::NAME);
      REQUIRE(rows.size() == static_cast<int>(ids.size()));
      for(auto& row : rows) {
        REQUIRE(ids.contains(model.get_id(row)));
      }
    };
    auto require_collapsed = [&] {
      for(auto i = 0; i != 200; ++i) {
        REQUIRE(view.isExpanded(model.find(groups[i])) == !is_collapsed(i));
      }
    };
    auto press = [&] (const NodeId& id, Qt::KeyboardModifiers modifiers) {
      view.scrollTo(model.find(id));
      click(view, model.find(id), false, modifiers);
    };
    auto extend = [&] {
      auto event =
        QKeyEvent(QEvent::KeyPress, Qt::Key_End, Qt::ShiftModifier);
      QCoreApplication::sendEvent(&view, &event);
    };
    press(layers[199][2], Qt::NoModifier);
    extend();
    require_selected(expected);
    require_collapsed();
    press(layers[150][1], Qt::ControlModifier);
    auto remaining = expected;
    remaining.erase(layers[150][1]);
    require_selected(remaining);
    selection.clear();
    require_selected({});
    selection.select(std::vector<NodeId>(expected.begin(), expected.end()));
    require_selected(expected);
    require_collapsed();
    press(layers[150][2], Qt::NoModifier);
    require_selected({layers[150][2]});
    extend();
    for(auto i = 151; i != 200; ++i) {
      expected.erase(groups[i]);
      for(auto& layer : layers[i]) {
        expected.erase(layer);
      }
    }
    require_selected(expected);
    selection.select_all(document.get(groups[0]).m_parent);
    require_selected(std::unordered_set<NodeId>(groups.begin(), groups.end()));
    panel.set_search("layer");
    auto& results = panel.get_results();
    auto last = results.model()->rowCount() - 1;
    REQUIRE(last == 600);
    click(results, results.model()->index(1, LayersModel::NAME), false);
    auto event =
      QKeyEvent(QEvent::KeyPress, Qt::Key_End, Qt::ShiftModifier);
    QCoreApplication::sendEvent(&results, &event);
    REQUIRE(selection.get_size() == 600);
    REQUIRE(results.selectionModel()->selectedRows().size() == 600);
  }

  TEST_CASE("selected_row_click") {
    auto document = Document();
    auto groups = std::vector<NodeId>();
    auto layers = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(0, 0, 100, 100);
      auto root =
        transaction.append(NodeId(), make_header("Home"), artboard);
      for(auto i = 0; i != 2; ++i) {
        groups.push_back(
          transaction.append(root, make_header("Group"), Group()));
        for(auto j = 0; j != 4; ++j) {
          layers.push_back(transaction.append(groups.back(),
            make_header("Layer"), make_rectangle_shape(10, 10)));
        }
      }
      transaction.commit();
    }
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(300, 900);
    panel.show();
    auto& model = panel.get_model();
    auto& view = panel.get_view();
    auto& selection = editor.get_selection();
    selection.select(std::vector{layers[2], layers[1], layers[6]}, layers[6]);
    view.collapse(model.find(groups[1]));
    REQUIRE(selection.get_size() == 3);
    click(view, model.find(layers[2]), false);
    REQUIRE(selection.get_nodes() == std::vector{layers[2]});
    REQUIRE(panel.get_current() == layers[2]);
  }

  TEST_CASE("search_result_click") {
    auto document = Document();
    auto layers = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(0, 0, 100, 100);
      auto root =
        transaction.append(NodeId(), make_header("Home"), artboard);
      for(auto i = 0; i != 100; ++i) {
        layers.push_back(transaction.append(
          root, make_header("Layer"), make_rectangle_shape(10, 10)));
      }
      transaction.commit();
    }
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(300, 400);
    panel.show();
    panel.set_search("layer");
    QCoreApplication::processEvents();
    auto& selection = editor.get_selection();
    selection.select(
      std::vector{layers[97], layers[99], layers[95]}, layers[97]);
    auto& results = panel.get_results();
    auto& model = *results.model();
    auto row = model.index(model.rowCount() - 3, LayersModel::NAME);
    results.scrollTo(row);
    click(results, row, false);
    REQUIRE(selection.get_nodes() == std::vector{layers[2]});
    REQUIRE(panel.get_current() == layers[2]);
  }

  TEST_CASE("search") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto panel = LayersPanel();
    panel.set_document(&document);
    REQUIRE(panel.get_search().isEmpty());
    panel.set_search("back");
    REQUIRE(!panel.is_filtered_out(ids.m_background));
    REQUIRE(panel.is_filtered_out(ids.m_card));
    REQUIRE(panel.is_filtered_out(ids.m_ellipse));
    REQUIRE(panel.is_filtered_out(ids.m_loose));
    auto& results = *panel.get_results().model();
    REQUIRE(results.rowCount() == 2);
    REQUIRE(results.index(0, LayersModel::NAME).data().toString() == "HOME");
    REQUIRE(results.flags(results.index(0, LayersModel::NAME)) ==
      Qt::NoItemFlags);
    REQUIRE(results.index(1, LayersModel::NAME).data().toString() ==
      "Background");
    REQUIRE(!results.hasChildren(results.index(1, LayersModel::NAME)));
    panel.set_search("o");
    auto names = QStringList();
    for(auto row = 0; row != results.rowCount(); ++row) {
      names.push_back(results.index(row, LayersModel::NAME).data().toString());
    }
    REQUIRE(names == QStringList({"HOME", "Home", "Button",
      "Hello world Second line", "Background", "PASTEBOARD", "Loose"}));
    panel.set_search("");
    REQUIRE(!panel.is_filtered_out(ids.m_loose));
    panel.set_filter(LayerFilter::TEXT);
    REQUIRE(panel.get_filter() == LayerFilter::TEXT);
    REQUIRE(!panel.is_filtered_out(ids.m_label));
    REQUIRE(panel.is_filtered_out(ids.m_background));
    REQUIRE(panel.is_filtered_out(ids.m_loose));
    panel.set_filter(LayerFilter::SHAPES);
    REQUIRE(!panel.is_filtered_out(ids.m_background));
    REQUIRE(panel.is_filtered_out(ids.m_label));
    {
      auto transaction = Transaction(document);
      auto shape = *document.get(ids.m_ellipse).get_shape();
      auto image = ImageFill();
      image.m_image = generate_node_id();
      shape.m_style.m_fill = image;
      transaction.replace_payload(ids.m_ellipse, shape);
      transaction.commit();
    }
    panel.set_filter(LayerFilter::IMAGES);
    REQUIRE(!panel.is_filtered_out(ids.m_ellipse));
    REQUIRE(panel.is_filtered_out(ids.m_background));
    panel.set_filter(LayerFilter::VIDEO);
    REQUIRE(panel.is_filtered_out(ids.m_ellipse));
    panel.set_filter(LayerFilter::ALL);
    REQUIRE(!panel.is_filtered_out(ids.m_label));
  }

  TEST_CASE("search_container") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto list = NodeId();
    auto first = NodeId();
    auto last = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_stack = Stack();
      list = transaction.append(ids.m_artboard, make_header("List"), group);
      first = transaction.append(
        list, make_header("Entry"), make_rectangle_shape(40, 20));
      auto header = make_header("Tail");
      header.m_transform = make_translation(0, 20);
      last = transaction.append(list, header, make_rectangle_shape(40, 20));
      transaction.commit();
    }
    auto commands = CommandRegistry();
    add_repeat_grid_commands(commands);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    auto select = [&] (const NodeId& id) {
      auto& view = panel.get_results();
      for(auto row = 0; row != view.model()->rowCount(); ++row) {
        auto index = view.model()->index(row, LayersModel::NAME);
        if(index.data().toString() == "Entry") {
          view.setCurrentIndex(index);
        }
      }
      REQUIRE(editor.get_selection().get_nodes() == std::vector{id});
    };
    panel.set_search("entry");
    select(first);
    REQUIRE(editor.get_context().get_container().is_nil());
    REQUIRE(editor.execute(commands, "object.repeat_grid"));
    auto grid = editor.get_selection().get_primary();
    REQUIRE(document.get(grid).get_group()->m_repeat_grid);
    REQUIRE(document.get(grid).m_parent == ids.m_artboard);
    REQUIRE(document.get_children(ids.m_artboard).back() == grid);
    REQUIRE(document.get_children(list) == std::vector{last});
    REQUIRE(editor.undo());
    panel.set_search("");
    panel.set_current(first);
    REQUIRE(editor.get_context().get_container() == list);
    REQUIRE(editor.execute(commands, "object.repeat_grid"));
    REQUIRE(document.get_children(list) ==
      std::vector{editor.get_selection().get_primary(), last});
  }

  TEST_CASE("search_cleared") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto outer = NodeId();
    auto inner = NodeId();
    auto entry = NodeId();
    {
      auto transaction = Transaction(document);
      outer = transaction.append(
        ids.m_artboard, make_header("Outer"), Group());
      inner = transaction.append(outer, make_header("Inner"), Group());
      entry = transaction.append(
        inner, make_header("Entry"), make_rectangle_shape(40, 20));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.set_current(ids.m_background);
    auto& view = panel.get_view();
    auto is_expanded = [&] (const NodeId& id) {
      return view.isExpanded(panel.get_model().find(id));
    };
    REQUIRE(is_expanded(ids.m_card));
    REQUIRE(!is_expanded(outer));
    panel.set_search("entry");
    auto& results = panel.get_results();
    results.setCurrentIndex(results.model()->index(1, LayersModel::NAME));
    REQUIRE(editor.get_selection().get_nodes() == std::vector{entry});
    auto container = editor.get_context().get_container();
    panel.set_search("");
    REQUIRE(panel.get_scope() == ids.m_artboard);
    REQUIRE(is_expanded(ids.m_card));
    REQUIRE(is_expanded(outer));
    REQUIRE(is_expanded(inner));
    REQUIRE(view.selectionModel()->selectedRows(LayersModel::NAME) ==
      QModelIndexList({panel.get_model().find(entry)}));
    REQUIRE(editor.get_selection().get_nodes() == std::vector{entry});
    REQUIRE(editor.get_context().get_container() == container);
    panel.set_search("entry");
    editor.get_selection().clear();
    panel.set_search("");
    REQUIRE(panel.get_scope().is_nil());
    REQUIRE(!is_expanded(ids.m_artboard));
  }

  TEST_CASE("toggles") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    REQUIRE(panel.toggle_visibility(ids.m_ellipse));
    REQUIRE(!document.get(ids.m_ellipse).m_header.m_is_visible);
    REQUIRE(editor.get_history().get_undo_label() == "Hide");
    REQUIRE(panel.toggle_visibility(ids.m_ellipse));
    REQUIRE(document.get(ids.m_ellipse).m_header.m_is_visible);
    REQUIRE(panel.toggle_lock(ids.m_ellipse));
    REQUIRE(document.get(ids.m_ellipse).m_header.m_is_locked);
    REQUIRE(editor.get_history().get_undo_label() == "Lock");
    REQUIRE(panel.toggle_export_mark(ids.m_ellipse));
    REQUIRE(document.get(ids.m_ellipse).m_header.m_is_marked_for_export);
    REQUIRE(editor.get_history().get_undo_label() == "Mark for Export");
    REQUIRE(panel.toggle_export_mark(ids.m_ellipse));
    REQUIRE(!document.get(ids.m_ellipse).m_header.m_is_marked_for_export);
    REQUIRE(editor.get_history().get_undo_label() == "Unmark for Export");
    REQUIRE(editor.get_selection().is_empty());
    REQUIRE(panel.toggle_visibility(ids.m_reference));
    auto& reference = document.get(ids.m_reference);
    REQUIRE(!reference.get_reference());
    REQUIRE(!reference.m_header.m_is_visible);
    REQUIRE(document.get(ids.m_master_shape).m_header.m_is_visible);
    REQUIRE(panel.toggle_visibility(ids.m_reference));
    REQUIRE(document.get(ids.m_reference).m_header.m_is_visible);
  }

  TEST_CASE("compound_operand_visibility") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto operand = NodeId();
    {
      auto transaction = Transaction(document);
      auto compound = Shape();
      compound.m_geometry = CompoundShape(CompoundOperation::UNION,
        Shared(make_rectangle(Rect(0, 0, 5, 5))));
      auto id = transaction.append(
        ids.m_artboard, make_header("Compound"), compound);
      auto shape = Shape();
      shape.m_geometry = RectangleShape(Rect(0, 0, 5, 5));
      operand = transaction.append(id, make_header("Operand"), shape);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    auto& model = panel.get_model();
    REQUIRE(!model.data(model.find(operand, LayersModel::VISIBILITY),
      Qt::DecorationRole).isValid());
    REQUIRE(model.data(model.find(ids.m_ellipse, LayersModel::VISIBILITY),
      Qt::DecorationRole).isValid());
    REQUIRE(!panel.toggle_visibility(operand));
    REQUIRE(document.get(operand).m_header.m_is_visible);
  }

  TEST_CASE("move") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    REQUIRE(!panel.move(std::vector{ids.m_artboard}, ids.m_card, 0));
    REQUIRE(!panel.move(std::vector{ids.m_card}, ids.m_card, 0));
    REQUIRE(!panel.move(std::vector{ids.m_ellipse}, ids.m_instance, 0));
    REQUIRE(panel.move(std::vector{ids.m_ellipse}, ids.m_card, 2));
    REQUIRE(document.get(ids.m_ellipse).m_parent == ids.m_card);
    REQUIRE(document.get(ids.m_card).m_children.back() == ids.m_ellipse);
    REQUIRE(panel.move(std::vector{ids.m_ellipse}, ids.m_card, 0));
    REQUIRE(document.get(ids.m_card).m_children.front() == ids.m_ellipse);
  }

  TEST_CASE("drop_below_last_row") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(300, 600);
    auto& model = panel.get_model();
    auto& view = panel.get_view();
    editor.get_selection().select(ids.m_label);
    panel.show();
    QCoreApplication::processEvents();
    auto drop_at = [&] (bool is_indented) {
      auto last = model.find(ids.m_background);
      REQUIRE(view.indexBelow(last) == QModelIndex());
      auto rect = view.visualRect(last);
      auto x = is_indented ? rect.center().x() :
        view.columnViewportPosition(LayersModel::NAME) + 2;
      auto point = QPointF(x, rect.bottom() + 4);
      REQUIRE(!view.indexAt(point.toPoint()).isValid());
      auto data = std::unique_ptr<QMimeData>(
        model.mimeData({model.find(ids.m_label)}));
      auto drop = QDropEvent(point, Qt::MoveAction, data.get(),
        Qt::LeftButton, Qt::NoModifier);
      send_drop(view, drop);
      REQUIRE(drop.isAccepted());
    };
    drop_at(true);
    REQUIRE(document.get(ids.m_card).m_children ==
      std::vector({ids.m_label, ids.m_background}));
    editor.undo();
    QCoreApplication::processEvents();
    drop_at(false);
    REQUIRE(document.get(ids.m_card).m_children ==
      std::vector({ids.m_background}));
    REQUIRE(document.get(ids.m_artboard).m_children == std::vector({
      ids.m_label, ids.m_card, ids.m_ellipse, ids.m_instance}));
    panel.hide();
  }

  TEST_CASE("selected_move") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto folder = NodeId();
    auto inner = NodeId();
    {
      auto transaction = Transaction(document);
      folder = transaction.append(
        ids.m_artboard, make_header("Folder"), Group());
      inner = transaction.append(
        folder, make_header("Inner"), make_rectangle_shape(5, 5));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    auto& view = panel.get_view();
    auto nodes = std::vector({ids.m_background, ids.m_label});
    editor.get_selection().select(nodes);
    auto require_selected = [&] {
      REQUIRE(editor.get_selection().get_nodes() == nodes);
      auto& model = panel.get_model();
      REQUIRE(view.selectionModel()->selectedRows().size() == 2);
      for(auto& id : nodes) {
        REQUIRE(view.selectionModel()->isSelected(model.find(id)));
      }
    };
    REQUIRE(panel.move(nodes, folder, 1));
    REQUIRE(document.get(folder).m_children ==
      std::vector({inner, ids.m_background, ids.m_label}));
    REQUIRE(!document.find(ids.m_card));
    require_selected();
    editor.undo();
    REQUIRE(document.get(ids.m_card).m_children ==
      std::vector({ids.m_background, ids.m_label}));
    require_selected();
    editor.redo();
    require_selected();
    {
      auto transaction = Transaction(document);
      transaction.move(ids.m_background, ids.m_artboard, 0);
      transaction.remove(ids.m_label);
      transaction.commit();
    }
    nodes.pop_back();
    REQUIRE(editor.get_selection().get_nodes() == nodes);
    REQUIRE(view.selectionModel()->selectedRows().size() == 1);
    REQUIRE(view.selectionModel()->isSelected(
      panel.get_model().find(ids.m_background)));
  }

  TEST_CASE("context_menu") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto window = QWidget();
    auto actions = ActionRegistry(window);
    add_xd_menus(actions);
    actions.set_handler("edit.copy", [] {});
    actions.set_handler("edit.rename", [] {});
    auto panel = LayersPanel();
    panel.set_actions(&actions);
    panel.set_editor(&editor);
    auto get_texts = [&] {
      auto menu = std::unique_ptr<QMenu>(panel.make_context_menu(nullptr));
      auto texts = QStringList();
      for(auto action : menu->actions()) {
        if(!action->isSeparator()) {
          texts.push_back(action->text());
        }
      }
      return texts;
    };
    REQUIRE(get_texts() == QStringList({"Copy", "Paste", "Export Batch...",
      "Export Selected..."}));
    editor.get_selection().select(ids.m_ellipse);
    REQUIRE(get_texts() == QStringList({"Copy", "Paste", "Rename",
      "Export Batch...", "Export Selected..."}));
  }

  TEST_CASE("keyboard_focus") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto window = QWidget();
    window.resize(400, 600);
    auto canvas = new QLineEdit(&window);
    canvas->setGeometry(300, 0, 100, 30);
    auto panel = new LayersPanel(&window);
    panel->setGeometry(0, 0, 300, 600);
    panel->set_editor(&editor);
    auto releases = 0;
    panel->set_release_handler([&] {
      ++releases;
      canvas->setFocus();
    });
    window.show();
    window.activateWindow();
    QCoreApplication::processEvents();
    editor.get_selection().select(ids.m_ellipse);
    canvas->setFocus();
    REQUIRE(canvas->hasFocus());
    auto& view = panel->get_view();
    auto& model = panel->get_model();
    click(view, model.find(ids.m_card), false);
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector<NodeId>({ids.m_card}));
    REQUIRE(canvas->hasFocus());
    auto press = [] (QWidget& widget, Qt::Key key) {
      auto event = QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier);
      QCoreApplication::sendEvent(&widget, &event);
    };
    auto find_field = [&] {
      for(auto field : view.viewport()->findChildren<QLineEdit*>()) {
        if(field->isVisible()) {
          return field;
        }
      }
      return static_cast<QLineEdit*>(nullptr);
    };
    REQUIRE(panel->rename(ids.m_card));
    auto field = find_field();
    REQUIRE(field);
    REQUIRE(field->hasFocus());
    field->setText("Panel");
    press(*field, Qt::Key_Escape);
    QCoreApplication::processEvents();
    REQUIRE(document.get(ids.m_card).m_header.m_name == "Card");
    REQUIRE(releases == 1);
    REQUIRE(canvas->hasFocus());
    REQUIRE(panel->rename(ids.m_card));
    field = find_field();
    REQUIRE(field);
    field->setText("Panel");
    press(*field, Qt::Key_Return);
    QCoreApplication::processEvents();
    REQUIRE(document.get(ids.m_card).m_header.m_name == "Panel");
    REQUIRE(releases == 2);
    REQUIRE(canvas->hasFocus());
    window.hide();
  }

  TEST_CASE("folder_icon") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(300, 600);
    panel.show();
    auto& view = panel.get_view();
    auto& model = panel.get_model();
    editor.get_selection().select(ids.m_ellipse);
    REQUIRE(panel.get_scope() == ids.m_artboard);
    REQUIRE(!view.rootIsDecorated());
    auto card = model.find(ids.m_card);
    click(view, card, false);
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector<NodeId>({ids.m_card}));
    REQUIRE(!view.isExpanded(card));
    editor.get_selection().select(ids.m_ellipse);
    click(view, card, true);
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector<NodeId>({ids.m_card}));
    REQUIRE(view.isExpanded(card));
    click(view, card, true);
    REQUIRE(!view.isExpanded(card));
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector<NodeId>({ids.m_card}));
    panel.set_search("card");
    REQUIRE(!view.isVisible());
    REQUIRE(panel.get_results().isVisible());
    auto& results = panel.get_results();
    auto row = results.model()->index(1, LayersModel::NAME);
    REQUIRE(row.data().toString() == "Card");
    click(results, row, true);
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector<NodeId>({ids.m_card}));
    REQUIRE(results.model()->rowCount() == 2);
    REQUIRE(results.selectionModel()->isSelected(row));
    editor.get_selection().clear();
    REQUIRE(panel.get_search() == "card");
    REQUIRE(results.isVisible());
    editor.get_selection().select(ids.m_card);
    REQUIRE(panel.get_search() == "card");
    REQUIRE(results.selectionModel()->isSelected(
      results.model()->index(1, LayersModel::NAME)));
    editor.get_selection().clear();
    editor.get_selection().select(
      std::vector<NodeId>({ids.m_card, ids.m_ellipse}), ids.m_ellipse);
    REQUIRE(panel.get_search().isEmpty());
    REQUIRE(view.isVisible());
    REQUIRE(!results.isVisible());
    REQUIRE(panel.get_scope() == ids.m_artboard);
    REQUIRE(panel.get_heading() == "HOME");
    REQUIRE(view.selectionModel()->isSelected(model.find(ids.m_ellipse)));
    REQUIRE(view.selectionModel()->isSelected(model.find(ids.m_card)));
    auto field = panel.findChild<QLineEdit*>("search_field");
    REQUIRE(field->placeholderText() == "All Items");
    panel.hide();
  }

  TEST_CASE("nested_group_indentation") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto group = NodeId();
    auto leaf = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(ids.m_card, make_header("Inner"), Group());
      leaf = transaction.append(
        group, make_header("Leaf"), make_rectangle_shape(10, 10));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(300, 600);
    panel.show();
    editor.get_selection().select(leaf);
    QCoreApplication::processEvents();
    auto& view = panel.get_view();
    auto row = panel.get_model().find(group);
    REQUIRE(view.isExpanded(row));
    auto rect = view.visualRect(row);
    REQUIRE(rect.left() == view.indentation());
    auto indentation = QRect(0, rect.top(), rect.left(), rect.height());
    REQUIRE(is_blank(view, indentation));
    hover(view, row);
    REQUIRE(is_blank(view, indentation));
    editor.get_selection().select(group);
    REQUIRE(is_blank(view, indentation));
    view.collapse(row);
    REQUIRE(is_blank(view, indentation));
    hover(view, panel.get_model().find(ids.m_card));
    REQUIRE(is_blank(view, indentation));
    panel.hide();
  }

  TEST_CASE("indentation_click") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto group = NodeId();
    auto leaf = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(ids.m_card, make_header("Inner"), Group());
      leaf = transaction.append(
        group, make_header("Leaf"), make_rectangle_shape(10, 10));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(300, 600);
    panel.show();
    editor.get_selection().select(leaf);
    QCoreApplication::processEvents();
    auto& view = panel.get_view();
    auto row = panel.get_model().find(group);
    REQUIRE(view.isExpanded(row));
    auto rect = view.visualRect(row);
    auto point = QPointF(rect.left() - 4, rect.center().y());
    auto press = QMouseEvent(QEvent::MouseButtonPress, point,
      view.viewport()->mapToGlobal(point), Qt::LeftButton, Qt::LeftButton,
      Qt::NoModifier);
    QCoreApplication::sendEvent(view.viewport(), &press);
    auto release = QMouseEvent(QEvent::MouseButtonRelease, point,
      view.viewport()->mapToGlobal(point), Qt::LeftButton, Qt::NoButton,
      Qt::NoModifier);
    QCoreApplication::sendEvent(view.viewport(), &release);
    REQUIRE(view.isExpanded(row));
    REQUIRE(editor.get_selection().get_nodes() == std::vector<NodeId>({group}));
    REQUIRE(editor.get_context().get_container() == ids.m_card);
    click(view, panel.get_model().find(leaf), false);
    REQUIRE(editor.get_selection().get_nodes() == std::vector<NodeId>({leaf}));
    REQUIRE(editor.get_context().get_container() == group);
    click(view, panel.get_model().find(ids.m_card), false);
    REQUIRE(editor.get_context().get_container().is_nil());
    panel.hide();
  }

  TEST_CASE("export_mark_position") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(300, 600);
    panel.show();
    QCoreApplication::processEvents();
    REQUIRE(panel.toggle_export_mark(ids.m_ellipse));
    editor.get_selection().select(ids.m_ellipse);
    QCoreApplication::processEvents();
    auto& view = panel.get_view();
    auto cell = view.visualRect(
      panel.get_model().find(ids.m_ellipse, LayersModel::EXPORT));
    auto image = view.viewport()->grab().toImage();
    auto background = image.pixel(cell.left(), cell.center().y());
    auto left = cell.right();
    auto right = cell.left();
    for(auto y = cell.top(); y <= cell.bottom(); ++y) {
      for(auto x = cell.left(); x <= cell.right(); ++x) {
        if(image.pixel(x, y) != background) {
          left = std::min(left, x);
          right = std::max(right, x);
        }
      }
    }
    REQUIRE(left <= right);
    auto center = (left + right + 1) / 2.0 - cell.left();
    REQUIRE(center >= 14);
    REQUIRE(center <= 16);
    panel.hide();
  }

  TEST_CASE("artboard_hover_icons") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(300, 600);
    panel.show();
    QCoreApplication::processEvents();
    auto& view = panel.get_view();
    auto& model = panel.get_model();
    auto artboard = model.find(ids.m_artboard);
    REQUIRE(artboard.isValid());
    hover(view, artboard);
    QCoreApplication::processEvents();
    for(auto column : {LayersModel::LOCK, LayersModel::VISIBILITY}) {
      REQUIRE(is_blank(view, view.visualRect(artboard.siblingAtColumn(column)).
        adjusted(1, 1, -1, -1)));
    }
    REQUIRE(!is_blank(view, view.visualRect(
      artboard.siblingAtColumn(LayersModel::EXPORT)).adjusted(1, 1, -1, -1)));
    editor.get_selection().select(ids.m_ellipse);
    QCoreApplication::processEvents();
    auto ellipse = model.find(ids.m_ellipse);
    hover(view, ellipse);
    QCoreApplication::processEvents();
    for(auto column : {LayersModel::LOCK, LayersModel::VISIBILITY}) {
      REQUIRE(!is_blank(view, view.visualRect(ellipse.siblingAtColumn(column)).
        adjusted(1, 1, -1, -1)));
    }
    panel.hide();
  }

  TEST_CASE("focused_row") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(300, 600);
    panel.show();
    panel.activateWindow();
    QCoreApplication::processEvents();
    auto& view = panel.get_view();
    editor.get_selection().select(ids.m_ellipse);
    view.setFocus();
    REQUIRE(view.hasFocus());
    auto rect = view.visualRect(panel.get_model().find(ids.m_ellipse));
    auto image = view.viewport()->grab().toImage();
    auto color = image.pixel(rect.right() - 2, rect.center().y());
    REQUIRE(image.pixel(rect.left(), rect.center().y()) == color);
    REQUIRE(image.pixel(rect.right() - 2, rect.top()) == color);
    REQUIRE(image.pixel(rect.right() - 2, rect.bottom()) == color);
    panel.hide();
  }

  TEST_CASE("search_field") {
    auto document = Document();
    build_test_document(document);
    auto panel = LayersPanel();
    panel.set_document(&document);
    auto field = panel.findChild<QLineEdit*>("search_field");
    REQUIRE(field);
    panel.set_search("back");
    auto point = QPointF(field->rect().center());
    auto press = QMouseEvent(QEvent::MouseButtonPress, point,
      field->mapToGlobal(point), Qt::LeftButton, Qt::LeftButton,
      Qt::NoModifier);
    QCoreApplication::sendEvent(field, &press);
    REQUIRE(field->selectedText() == "back");
    auto escape = QKeyEvent(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(field, &escape);
    REQUIRE(panel.get_search() == "back");
    REQUIRE(panel.get_results().model()->rowCount() == 2);
  }

  TEST_CASE("narrow_search_row") {
    auto panel = LayersPanel();
    panel.resize(118, 400);
    panel.show();
    QCoreApplication::processEvents();
    auto field = panel.findChild<QLineEdit*>("search_field");
    REQUIRE(field);
    REQUIRE(field->mapTo(&panel, QPoint(0, 0)).x() == 12);
    REQUIRE(field->width() == 118 - 12 - 12);
    REQUIRE(field->height() == 30);
    auto buttons = field->findChildren<QToolButton*>();
    auto filter = std::find_if(buttons.begin(), buttons.end(),
      [] (const auto& button) {
        return button->menu() != nullptr;
      });
    REQUIRE(filter != buttons.end());
    REQUIRE((*filter)->geometry() ==
      QRect(field->width() - 21, 0, 21, field->height()));
    REQUIRE((*filter)->cursor().shape() == Qt::ArrowCursor);
    REQUIRE(field->textMargins().left() == 17);
    REQUIRE(field->textMargins().right() == 16);
    REQUIRE(field->actions().empty());
    auto glyphs = field->findChild<QWidget*>("search_glyphs");
    REQUIRE(glyphs);
    REQUIRE(glyphs->geometry() == field->rect());
    auto image = glyphs->grab().toImage();
    auto bounds = [&] (const QRect& area) {
      auto box = QRect();
      for(auto y = area.top(); y <= area.bottom(); ++y) {
        for(auto x = area.left(); x <= area.right(); ++x) {
          if(qAlpha(image.pixel(x, y)) != 0) {
            box |= QRect(x, y, 1, 1);
          }
        }
      }
      return box;
    };
    auto half = image.width() / 2;
    auto line = image.height() - 1;
    REQUIRE(bounds(QRect(0, 0, half, line)) == QRect(1, 9, 9, 9));
    REQUIRE(bounds(QRect(half, 0, image.width() - half, line)) ==
      QRect(field->width() - 14, 11, 9, 6));
    REQUIRE(bounds(QRect(0, line, image.width(), 1)) ==
      QRect(0, line, image.width(), 1));
    REQUIRE(image.pixelColor(half, line) == QColor(0xCA, 0xCA, 0xCA));
    auto heading = panel.findChild<QLabel*>("layers_heading");
    REQUIRE(heading);
    REQUIRE(heading->mapTo(&panel, QPoint(0, 0)) == QPoint(12, 65));
    REQUIRE(heading->height() == 14);
    REQUIRE(heading->contentsMargins().left() == 7);
    auto heading_font = QFont("Segoe UI");
    heading_font.setPixelSize(10);
    heading->setFont(heading_font);
    REQUIRE(heading->fontMetrics().height() <= heading->height());
    heading->setText("ARTBOARDS");
    auto text = QImage(heading->size(), QImage::Format_ARGB32);
    text.fill(Qt::white);
    heading->render(&text);
    auto ink = QRect();
    for(auto y = 0; y != text.height(); ++y) {
      for(auto x = 0; x != text.width(); ++x) {
        if(text.pixelColor(x, y).value() < 200) {
          ink |= QRect(x, y, 1, 1);
        }
      }
    }
    REQUIRE(!ink.isEmpty());
    REQUIRE(ink.left() >= 7);
    REQUIRE(ink.top() > 0);
    REQUIRE(ink.bottom() < text.height() - 1);
    auto tool_buttons = panel.findChildren<QToolButton*>();
    auto back = std::find_if(tool_buttons.begin(), tool_buttons.end(),
      [] (const auto& button) {
        return button->toolTip() == "Artboards";
      });
    REQUIRE(back != tool_buttons.end());
    REQUIRE((*back)->parentWidget() == heading->parentWidget());
    REQUIRE((*back)->geometry() == QRect(12, 20, 20, 20));
    auto view = panel.findChild<QTreeView*>("layers");
    REQUIRE(view);
    REQUIRE(view->mapTo(&panel, QPoint(0, 0)).y() == 80);
    panel.hide();
  }

  TEST_CASE("indicator_order") {
    auto panel = LayersPanel();
    auto views = panel.findChildren<QTreeView*>();
    REQUIRE(!views.empty());
    for(auto view : views) {
      auto header = view->header();
      REQUIRE(header->visualIndex(LayersModel::NAME) == 0);
      REQUIRE(header->visualIndex(LayersModel::EXPORT) == 1);
      REQUIRE(header->visualIndex(LayersModel::LOCK) == 2);
      REQUIRE(header->visualIndex(LayersModel::VISIBILITY) == 3);
    }
  }

  TEST_CASE("repeat_grid") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto grid = NodeId();
    auto cells = std::vector<NodeId>();
    auto layers = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_repeat_grid =
        RepeatGrid(Size(20, 10), 5, 5, 2, 1, Size(45, 10));
      grid = transaction.append(ids.m_artboard, make_header("Grid"), group);
      for(auto i = 0; i != 2; ++i) {
        auto cell = make_header("Cell");
        cell.m_transform = make_translation(25 * i, 0);
        cells.push_back(transaction.append(grid, cell, Group()));
        for(auto name : {"Lower", "Upper"}) {
          layers.push_back(transaction.append(
            cells.back(), make_header(name), make_rectangle_shape(10, 10)));
        }
      }
      transaction.commit();
    }
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    auto& model = panel.get_model();
    auto& view = panel.get_view();
    auto& selection = editor.get_selection();
    auto& context = editor.get_context();
    auto require_selected = [&] (const NodeId& id) {
      auto index = model.find(id);
      REQUIRE(index.isValid());
      REQUIRE(panel.get_current() == id);
      REQUIRE(view.selectionModel()->selectedRows() ==
        QModelIndexList({index}));
      REQUIRE(view.isExpanded(index.parent()));
    };
    selection.select(layers[2]);
    require_selected(layers[2]);
    REQUIRE(!model.find(layers[0]).isValid());
    selection.select(layers[1]);
    require_selected(layers[1]);
    REQUIRE(!model.find(layers[2]).isValid());
    context.enclose({layers[3]});
    selection.clear();
    REQUIRE(model.find(layers[3]).isValid());
    view.setCurrentIndex(model.find(layers[3]));
    REQUIRE(selection.get_nodes() == std::vector{layers[3]});
    REQUIRE(context.get_container() == cells[1]);
    require_selected(layers[3]);
    REQUIRE(panel.rename(layers[3]));
    REQUIRE(panel.toggle_visibility(layers[3]));
    REQUIRE(!document.get(layers[3]).m_header.m_is_visible);
    REQUIRE(panel.toggle_lock(layers[3]));
    REQUIRE(document.get(layers[3]).m_header.m_is_locked);
    REQUIRE(panel.move({layers[3]}, cells[1], 0));
    REQUIRE(document.get(cells[1]).m_children ==
      std::vector{layers[3], layers[2]});
    require_selected(layers[3]);
    panel.set_search("er");
    REQUIRE(!panel.is_filtered_out(layers[3]));
    auto& results = *panel.get_results().model();
    REQUIRE(results.rowCount() == 3);
    panel.set_search("cell");
    REQUIRE(results.rowCount() == 0);
    panel.set_search("er");
    panel.get_results().setCurrentIndex(results.index(2, LayersModel::NAME));
    REQUIRE(selection.get_nodes() == std::vector{layers[3]});
    selection.select(layers[0]);
    REQUIRE(panel.get_search().isEmpty());
    require_selected(layers[0]);
    context.enclose(std::vector<NodeId>());
    selection.select(ids.m_card);
    REQUIRE(model.find(layers[0]).isValid());
    REQUIRE(!panel.move({ids.m_ellipse}, cells[0], 1));
    selection.select(ids.m_ellipse);
    require_selected(ids.m_ellipse);
  }

  TEST_CASE("repeat_grid_context_rows") {
    auto document = Document();
    auto ids = build_test_document(document);
    auto grid = NodeId();
    auto layers = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_repeat_grid =
        RepeatGrid(Size(10, 10), 5, 5, 2, 1, Size(25, 10));
      grid = transaction.append(ids.m_artboard, make_header("Grid"), group);
      for(auto i = 0; i != 2; ++i) {
        auto cell = transaction.append(grid, make_header(""), Group());
        layers.push_back(transaction.append(
          cell, make_header("Layer"), make_rectangle_shape(10, 10)));
      }
      transaction.commit();
    }
    auto editor = Editor(document);
    auto panel = LayersPanel();
    panel.set_editor(&editor);
    panel.resize(300, 600);
    auto& model = panel.get_model();
    auto& view = panel.get_view();
    auto palette = view.palette();
    palette.setColor(QPalette::Base, QColor(0xF5, 0xF5, 0xF5));
    view.setPalette(palette);
    editor.get_context().enclose({layers[1]});
    editor.get_selection().select(layers[1]);
    panel.show();
    QCoreApplication::processEvents();
    auto color_of = [&] (const NodeId& id) {
      auto rect = view.visualRect(model.find(id));
      auto image = view.viewport()->grab().toImage();
      return image.pixelColor(1, rect.center().y());
    };
    REQUIRE(color_of(grid) == QColor(0xFF, 0xFF, 0xFF));
    REQUIRE(color_of(ids.m_ellipse) == QColor(0xF5, 0xF5, 0xF5));
    panel.hide();
  }
}
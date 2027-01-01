#include <memory>
#include <string>
#include <vector>
#include <doctest/doctest.h>
#include <QJsonObject>
#include <QLineEdit>
#include <QToolButton>
#include "Rellu/Commands/History.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/StackCommands.hpp"
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Io/XdImporters.hpp"
#include "Rellu/Io/XdPackage.hpp"
#include "Rellu/Io/XdWriter.hpp"
#include "Rellu/Model/DocumentComparison.hpp"
#include "Rellu/Model/Transaction.hpp"
#include "Rellu/Ui/LayoutProperties.hpp"
#include "Rellu/Ui/PropertyInspector.hpp"

using namespace Qt::StringLiterals;
using namespace Rellu;

namespace {
  struct Board {
    NodeId m_artboard;
    NodeId m_stack;
    NodeId m_first;
    NodeId m_second;
    NodeId m_cell;
  };

  NodeHeader make_header(std::string name, double x = 0, double y = 0) {
    auto header = NodeHeader();
    header.m_id = generate_node_id();
    header.m_name = std::move(name);
    header.m_has_custom_name = !header.m_name.empty();
    header.m_transform = make_translation(x, y);
    return header;
  }

  Shape make_box(double width, double height) {
    auto shape = Shape();
    shape.m_geometry = RectangleShape(Rect(0, 0, width, height));
    shape.m_style.m_fill = SolidFill(make_color(255, 0, 0));
    return shape;
  }

  Board build_board(Document& document) {
    auto board = Board();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 400, 400);
    artboard.m_background = SolidFill(make_color(255, 255, 255));
    board.m_artboard =
      transaction.append(NodeId(), make_header("Artboard"), artboard);
    board.m_stack = transaction.append(
      board.m_artboard, make_header("List", 20, 20), Group());
    board.m_first = transaction.append(
      board.m_stack, make_header("First"), make_box(100, 20));
    board.m_second = transaction.append(
      board.m_stack, make_header("Second", 0, 30), make_box(100, 20));
    board.m_cell = transaction.append(
      board.m_artboard, make_header("Cell", 200, 20), make_box(40, 40));
    transaction.commit();
    document.clear_history();
    return board;
  }

  PropertyEditors make_editors() {
    auto editors = make_standard_property_editors(estimate_text_bounds);
    add_layout_property_editors(editors, estimate_text_bounds);
    return editors;
  }

  void apply(History& history, const PropertyEditors& editors,
      const char* path, const std::vector<NodeId>& nodes,
      const PropertyValue& value) {
    auto editor = editors.find(path);
    REQUIRE(editor);
    auto command = editor->m_setter(history.get_document(), nodes, value);
    REQUIRE(command);
    history.execute(std::move(command));
  }

  const PropertyDescriptor& get_property(const Document& document,
      const NodeId& id, const char* path) {
    static auto properties = std::vector<PropertyDescriptor>();
    properties = extract_properties(document, id);
    auto property = find_property(properties, path);
    REQUIRE(property);
    return *property;
  }

  QJsonObject find_json(const QJsonValue& value, const std::string& id) {
    if(value.isObject()) {
      auto object = value.toObject();
      if(object.value("id"_L1).toString().toStdString() == id) {
        return object;
      }
      for(auto member : object) {
        if(auto found = find_json(member, id); !found.isEmpty()) {
          return found;
        }
      }
    } else if(value.isArray()) {
      for(auto element : value.toArray()) {
        if(auto found = find_json(element, id); !found.isEmpty()) {
          return found;
        }
      }
    }
    return QJsonObject();
  }

  QJsonObject find_written(const XdPackage& package, const NodeId& id) {
    for(auto& entry : package.get_entries()) {
      if(entry.ends_with(".agc")) {
        if(auto node = find_json(package.read_json(entry), to_string(id));
            !node.isEmpty()) {
          return node;
        }
      }
    }
    return QJsonObject();
  }

  QJsonObject get_ux(const QJsonObject& node) {
    return node.value("meta"_L1).toObject().value("ux"_L1).toObject();
  }
}

TEST_SUITE("LayoutProperties") {
  TEST_CASE("properties") {
    auto document = Document();
    auto board = build_board(document);
    REQUIRE(get_property(document, board.m_stack, "layout.stack").m_value ==
      PropertyValue(false));
    REQUIRE(get_property(document, board.m_stack, "layout.padding").m_value ==
      PropertyValue(false));
    auto properties = extract_properties(document, board.m_cell);
    REQUIRE(!find_property(properties, "layout.stack"));
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{board.m_stack}, Orientation::VERTICAL, estimate_text_bounds));
    REQUIRE(get_property(document, board.m_stack, "layout.stack").m_value ==
      PropertyValue(true));
    REQUIRE(get_property(document, board.m_stack,
      "layout.stack.orientation").m_value == PropertyValue(
        Choice(1, QStringList({"Horizontal", "Vertical"}))));
    auto& spacing =
      get_property(document, board.m_stack, "layout.stack.spacing");
    REQUIRE(spacing.m_value == PropertyValue(10.0));
    REQUIRE(!spacing.m_is_mixed);
    history.execute(std::make_unique<RepeatGridCommand>(
      std::vector{board.m_cell}));
    auto grid = document.get(board.m_cell).m_parent;
    grid = document.get(grid).m_parent;
    REQUIRE(get_property(document, grid,
      "layout.repeat_grid.column_spacing").m_value == PropertyValue(20.0));
    properties = extract_properties(document, grid);
    REQUIRE(!find_property(properties, "layout.stack"));
  }

  TEST_CASE("editors") {
    auto document = Document();
    auto board = build_board(document);
    auto editors = make_editors();
    auto history = History(document);
    apply(history, editors, "layout.stack", {board.m_stack}, true);
    REQUIRE(document.get(board.m_stack).get_group()->m_stack->m_orientation ==
      Orientation::VERTICAL);
    apply(history, editors, "layout.stack.spacing", {board.m_stack}, 4.0);
    REQUIRE(get_transform(document, board.m_second) ==
      make_translation(0, 24));
    REQUIRE(history.get_undo_label() == "All Spacings Value");
    apply(history, editors, "layout.stack.orientation", {board.m_stack},
      Choice(0, QStringList({"Horizontal", "Vertical"})));
    REQUIRE(get_transform(document, board.m_second) ==
      make_translation(104, 24));
    REQUIRE(editors.find("layout.padding.top")->m_minimum == -25000);
    history.execute(std::make_unique<RepeatGridCommand>(
      std::vector{board.m_cell}));
    auto grid = document.get(document.get(board.m_cell).m_parent).m_parent;
    apply(history, editors, "layout.repeat_grid.row_spacing", {grid}, 5.0);
    REQUIRE(document.get(grid).get_group()->m_repeat_grid->m_row_spacing ==
      5);
    apply(history, editors, "transform.height", {grid}, 130.0);
    REQUIRE(document.get(grid).get_group()->m_repeat_grid->m_row_count == 3);
    REQUIRE(document.get(grid).m_children.size() == 3);
  }

  TEST_CASE("inspector") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    editor.execute(std::make_unique<SetStackCommand>(
      std::vector{board.m_stack}, Orientation::VERTICAL, estimate_text_bounds));
    auto inspector = PropertyInspector();
    inspector.set_property_editors(make_editors());
    inspector.set_editor(&editor);
    editor.get_selection().select(board.m_stack);
    REQUIRE(inspector.find_field("layout.stack"));
    REQUIRE(inspector.find_display("layout.padding"));
    auto line =
      qobject_cast<QLineEdit*>(inspector.find_field("layout.stack.spacing"));
    REQUIRE(line);
    REQUIRE(line->text() == "10");
    line->setText("12");
    Q_EMIT line->editingFinished();
    REQUIRE(get_transform(document, board.m_second) ==
      make_translation(0, 32));
    REQUIRE(editor.get_history().get_undo_label() == "All Spacings Value");
  }

  TEST_CASE("item_spacing") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 400, 400);
    auto board =
      transaction.append(NodeId(), make_header("Artboard"), artboard);
    auto group = Group();
    group.m_stack = Stack(Orientation::VERTICAL);
    auto stack =
      transaction.append(board, make_header("Stack", 20, 20), group);
    auto bottom = transaction.append(
      stack, make_header("Bottom", 0, 70), make_box(100, 20));
    auto middle = transaction.append(
      stack, make_header("Middle", 0, 30), make_box(100, 20));
    auto top = transaction.append(stack, make_header("Top"), make_box(100, 20));
    auto payload = *document.get(stack).get_group();
    payload.m_stack->m_spacing.emplace(top, 10);
    payload.m_stack->m_spacing.emplace(middle, 20);
    transaction.replace_payload(stack, payload);
    transaction.commit();
    document.clear_history();
    auto find = [&] (const std::vector<NodeId>& nodes, const char* path) {
      static auto properties = std::vector<PropertyDescriptor>();
      properties =
        extract_common_properties(document, nodes, estimate_text_bounds);
      return find_property(properties, path);
    };
    auto require_spacing = [&] (const std::vector<NodeId>& nodes,
        const char* path, double value, bool is_mixed) {
      auto property = find(nodes, path);
      REQUIRE(property);
      REQUIRE(property->m_value == PropertyValue(value));
      REQUIRE(property->m_is_mixed == is_mixed);
    };
    REQUIRE(find({middle}, "layout.spacing_before")->m_label ==
      "Spacing Before Value");
    REQUIRE(find({middle}, "layout.spacing_after")->m_label ==
      "Spacing After Value");
    REQUIRE(!find({top}, "layout.spacing_before"));
    require_spacing({top}, "layout.spacing_after", 10, false);
    require_spacing({middle}, "layout.spacing_before", 10, false);
    require_spacing({middle}, "layout.spacing_after", 20, false);
    require_spacing({bottom}, "layout.spacing_before", 20, false);
    REQUIRE(!find({bottom}, "layout.spacing_after"));
    require_spacing({top, bottom}, "layout.spacing_before", 20, false);
    require_spacing({top, bottom}, "layout.spacing_after", 10, false);
    require_spacing({top, middle}, "layout.spacing_after", 10, true);
    REQUIRE(!find({stack}, "layout.spacing_before"));
    REQUIRE(!find({stack}, "layout.spacing_after"));
    auto editors = make_editors();
    auto history = History(document);
    apply(history, editors, "layout.spacing_after", {middle}, 15.0);
    REQUIRE(get_transform(document, bottom) == make_translation(0, 65));
    REQUIRE(history.get_undo_label() == "Spacing After Value");
    apply(history, editors, "layout.spacing_before", {middle, bottom}, 5.0);
    REQUIRE(get_transform(document, middle) == make_translation(0, 25));
    REQUIRE(get_transform(document, bottom) == make_translation(0, 50));
    REQUIRE(history.get_undo_label() == "Spacing Before Value");
    REQUIRE(history.get_undo_count() == 2);
    REQUIRE(editors.find("layout.spacing_before")->m_minimum == 0);
    REQUIRE(editors.find("layout.spacing_after")->m_maximum == 10000);
    auto package = XdPackage(write_xd(document));
    REQUIRE(get_ux(find_written(package, top)).value(
      "contentStackMarginAfter"_L1).toDouble() == 5);
    auto reopened = Document();
    import_xd(package, reopened);
    reopened.set_opaque(document.get_opaque());
    REQUIRE(is_equal(document, reopened));
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    inspector.set_property_editors(make_editors());
    inspector.set_editor(&editor);
    editor.get_selection().select(middle);
    auto line = qobject_cast<QLineEdit*>(
      inspector.find_field("layout.spacing_after"));
    REQUIRE(line);
    REQUIRE(line->text() == "5");
    REQUIRE(inspector.find_field("layout.spacing_before"));
    line->setText("8");
    Q_EMIT line->editingFinished();
    REQUIRE(get_transform(document, bottom) == make_translation(0, 53));
    editor.get_selection().select(top);
    REQUIRE(!inspector.find_field("layout.spacing_before"));
    REQUIRE(inspector.find_field("layout.spacing_after"));
  }

  TEST_CASE("saving") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{board.m_stack}, Orientation::VERTICAL, estimate_text_bounds));
    auto made = history.execute(std::make_unique<RepeatGridCommand>(
      std::vector{board.m_cell}));
    auto grid = static_cast<const RepeatGridCommand&>(*made).get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(100, 40)));
    auto package = XdPackage(write_xd(document));
    auto stack = get_ux(find_written(package, board.m_stack));
    REQUIRE(stack.value("isContentAware"_L1).toBool());
    REQUIRE(stack.value("contentStackType"_L1).toString() == "vertical"_L1);
    REQUIRE(get_ux(find_written(package, board.m_first)).value(
      "contentStackMarginAfter"_L1).toDouble() == 10);
    REQUIRE(!get_ux(find_written(package, board.m_second)).contains(
      "contentStackMarginAfter"_L1));
    auto repeat = get_ux(find_written(package, grid)).value(
      "repeatGrid"_L1).toObject();
    REQUIRE(repeat.value("columns"_L1).toInt() == 2);
    REQUIRE(repeat.value("width"_L1).toDouble() == 100);
    REQUIRE(repeat.value("cellWidth"_L1).toDouble() == 40);
    auto reopened = Document();
    import_xd(package, reopened);
    reopened.set_opaque(document.get_opaque());
    REQUIRE(is_equal(document, reopened));
  }

  TEST_CASE("content_aware_padding") {
    auto document = Document();
    auto board = build_board(document);
    {
      auto transaction = Transaction(document);
      auto group = *document.get(board.m_stack).get_group();
      group.m_padding = Padding(Margins(), true, false);
      transaction.replace_payload(board.m_stack, group);
      transaction.commit();
    }
    REQUIRE(get_property(document, board.m_stack, "layout.padding").m_value ==
      PropertyValue(true));
    REQUIRE(get_property(document, board.m_stack,
      "layout.padding.all").m_value == PropertyValue(0.0));
  }

  TEST_CASE("negative_padding") {
    auto document = Document();
    auto board = build_board(document);
    auto group = NodeId();
    auto arrow = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(
        board.m_artboard, make_header("Box", 100, 200), Group());
      arrow = transaction.append(
        group, make_header("Arrow", 9, 5), make_box(6, 6));
      transaction.append(group, make_header("Area"), make_box(25, 16));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    editor.execute(std::make_unique<SetPaddingCommand>(
      std::vector{group}, true, estimate_text_bounds));
    auto require_padding = [&] (const Margins& padding) {
      REQUIRE(get_padding(document, group) == padding);
      for(auto& [path, value] : {
          std::pair("layout.padding.top", padding.m_top),
          std::pair("layout.padding.right", padding.m_right),
          std::pair("layout.padding.bottom", padding.m_bottom),
          std::pair("layout.padding.left", padding.m_left)}) {
        CAPTURE(path);
        auto& property = get_property(document, group, path);
        REQUIRE(property.m_value == PropertyValue(value));
        REQUIRE(!property.m_is_read_only);
      }
    };
    auto get_arrow = [&] {
      return *get_bounds(document, arrow, get_transform(document, arrow));
    };
    require_padding(Margins(-5, -10, -5, -9));
    REQUIRE(get_arrow() == Rect(9, 5, 6, 6));
    apply(editor.get_history(), make_editors(), "layout.padding.left", {group},
      -4.0);
    require_padding(Margins(-5, -10, -5, -4));
    REQUIRE(get_arrow() == Rect(4, 5, 11, 6));
    REQUIRE(editor.undo());
    require_padding(Margins(-5, -10, -5, -9));
    REQUIRE(get_arrow() == Rect(9, 5, 6, 6));
  }

  TEST_CASE("stack_padding") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{board.m_stack}, Orientation::VERTICAL, estimate_text_bounds));
    auto& stack = *document.get(board.m_stack).get_group()->m_stack;
    REQUIRE(!stack.m_has_background);
    auto require_padding = [&] (double top, bool is_editable) {
      auto& padding = get_property(document, board.m_stack, "layout.padding");
      REQUIRE(padding.m_value == PropertyValue(true));
      REQUIRE(padding.m_is_read_only);
      auto& all = get_property(document, board.m_stack, "layout.padding.all");
      REQUIRE(all.m_value == PropertyValue(top));
      REQUIRE(all.m_is_read_only == !is_editable);
    };
    require_padding(0, false);
    {
      auto transaction = Transaction(document);
      auto group = *document.get(board.m_stack).get_group();
      group.m_stack->m_has_background = true;
      group.m_stack->m_padding = Margins(8, 8, 8, 8);
      transaction.replace_payload(board.m_stack, group);
      transaction.commit();
    }
    require_padding(8, true);
  }

  TEST_CASE("stack_with_negative_padding") {
    auto document = Document();
    auto board = build_board(document);
    auto group = NodeId();
    auto arrow = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(
        board.m_artboard, make_header("Box", 100, 200), Group());
      arrow = transaction.append(
        group, make_header("Arrow", 9, 5), make_box(6, 6));
      transaction.append(group, make_header("Area"), make_box(25, 16));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    editor.execute(std::make_unique<SetStackCommand>(
      std::vector{group}, Orientation::VERTICAL, estimate_text_bounds));
    auto require_padding = [&] (const Margins& padding) {
      REQUIRE(get_padding(document, group) == padding);
      for(auto& [path, value] : {
          std::pair("layout.padding.top", padding.m_top),
          std::pair("layout.padding.right", padding.m_right),
          std::pair("layout.padding.bottom", padding.m_bottom),
          std::pair("layout.padding.left", padding.m_left)}) {
        CAPTURE(path);
        auto& property = get_property(document, group, path);
        REQUIRE(property.m_value == PropertyValue(value));
        REQUIRE(!property.m_is_read_only);
      }
    };
    require_padding(Margins(-5, -10, -5, -9));
    auto inspector = PropertyInspector();
    inspector.set_property_editors(make_editors());
    inspector.set_editor(&editor);
    editor.get_selection().select(group);
    REQUIRE(inspector.find_field("layout.padding.left"));
    auto get_arrow = [&] {
      return *get_bounds(document, arrow, get_transform(document, arrow));
    };
    REQUIRE(get_arrow() == Rect(9, 5, 6, 6));
    apply(editor.get_history(), make_editors(), "layout.padding.left", {group},
      -4.0);
    require_padding(Margins(-5, -10, -5, -4));
    REQUIRE(get_arrow() == Rect(4, 5, 11, 6));
    REQUIRE(editor.undo());
    require_padding(Margins(-5, -10, -5, -9));
    REQUIRE(get_arrow() == Rect(9, 5, 6, 6));
  }

  TEST_CASE("stack_size_fields") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    inspector.set_property_editors(make_editors());
    inspector.set_editor(&editor);
    editor.get_selection().select(board.m_stack);
    auto require_enabled = [&] (bool is_width_enabled, bool is_height_enabled) {
      auto width = inspector.find_display("transform.width");
      auto height = inspector.find_display("transform.height");
      REQUIRE(width);
      REQUIRE(height);
      REQUIRE(width->isEnabled() == is_width_enabled);
      REQUIRE(height->isEnabled() == is_height_enabled);
    };
    require_enabled(true, true);
    editor.execute(std::make_unique<SetStackCommand>(
      std::vector{board.m_stack}, Orientation::VERTICAL, estimate_text_bounds));
    require_enabled(true, false);
    editor.execute(std::make_unique<SetStackCommand>(std::vector{board.m_stack},
      Orientation::HORIZONTAL, estimate_text_bounds));
    require_enabled(false, true);
    editor.undo();
    editor.undo();
    require_enabled(true, true);
  }

  TEST_CASE("padding_mode") {
    auto document = Document();
    auto board = build_board(document);
    auto padded = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_padding = Padding();
      group.m_padding->m_padding = Margins(20, 10, 20, 10);
      group.m_padding->m_has_background = true;
      padded = transaction.append(
        board.m_artboard, make_header("Padded", 100, 200), group);
      transaction.append(padded, make_header("Background"), make_box(120, 80));
      transaction.append(
        padded, make_header("Content", 10, 20), make_box(100, 40));
      transaction.commit();
    }
    auto modes = QStringList({"Same", "Different"});
    REQUIRE(get_property(document, padded, "layout.padding.mode").m_value ==
      PropertyValue(Choice(1, modes)));
    auto editors = make_editors();
    auto history = History(document);
    apply(history, editors, "layout.padding.mode", {padded}, Choice(0, modes));
    REQUIRE(get_padding(document, padded) == Margins(20, 20, 20, 20));
    REQUIRE(history.get_undo_label() == "Padding");
    REQUIRE(get_property(document, padded, "layout.padding.mode").m_value ==
      PropertyValue(Choice(0, modes)));
    apply(history, editors, "layout.padding.all", {padded}, 15.0);
    REQUIRE(get_padding(document, padded) == Margins(15, 15, 15, 15));
    REQUIRE(get_padding_side("layout.padding.all") == PaddingSide::ALL);
    REQUIRE(get_padding_side("layout.padding.left") == PaddingSide::LEFT);
    REQUIRE(!get_padding_side("layout.padding.mode"));
    REQUIRE(history.get_undo_label() == "Top Padding Value");
    REQUIRE(!editors.find("layout.padding.mode")->m_setter(
      document, {padded}, Choice(1, modes)));
    auto editor = Editor(document);
    auto inspector = PropertyInspector();
    inspector.set_property_editors(make_editors());
    inspector.set_editor(&editor);
    editor.get_selection().select(padded);
    REQUIRE(inspector.find_field("layout.padding.all"));
    REQUIRE(!inspector.find_field("layout.padding.left"));
    auto split = static_cast<QToolButton*>(nullptr);
    for(auto button : inspector.findChildren<QToolButton*>()) {
      if(button->toolTip() == "All Padding Values") {
        split = button;
      }
    }
    REQUIRE(split);
    split->click();
    REQUIRE(inspector.find_field("layout.padding.left"));
    REQUIRE(!inspector.find_field("layout.padding.all"));
    REQUIRE(get_padding(document, padded) == Margins(15, 15, 15, 15));
  }
}

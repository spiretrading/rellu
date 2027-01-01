#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <string>
#include <doctest/doctest.h>
#include <QClipboard>
#include <QMimeData>
#include <QGuiApplication>
#include "Rellu/Text/TextEditing.hpp"
#include "Rellu/Tools/SmartGuides.hpp"
#include "Rellu/Tools/TextTool.hpp"
#include "Rellu/Tools/ToolManager.hpp"
#include "../CommandsTests/Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  const FontLibrary& get_library() {
    return get_default_font_library();
  }

  struct Board {
    NodeId m_artboard;
    NodeId m_text;
  };

  Text make_label(std::u16string content) {
    auto text = Text();
    text.m_content = Shared(std::move(content));
    text.m_base_style.m_font = Font("Arial", "Regular", "ArialMT", 20);
    return text;
  }

  Board build_board(Document& document, std::u16string content) {
    auto board = Board();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(100, 100, 600, 400);
    artboard.m_background = SolidFill(make_color(255, 255, 255));
    board.m_artboard =
      transaction.append(NodeId(), make_header("Board"), artboard);
    auto header =
      make_header(make_text_name(content), make_translation(50, 350));
    header.m_has_custom_name = false;
    board.m_text =
      transaction.append(board.m_artboard, header, make_label(content));
    transaction.commit();
    document.clear_history();
    return board;
  }

  TextTool& get_text_tool(ToolManager& tools) {
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto name = tools.get_tool_name();
    tools.set_tool("text");
    auto& tool = static_cast<TextTool&>(tools.get_tool());
    tools.set_tool(name);
    return tool;
  }

  PointerEvent make_event(Point position, Qt::MouseButton button,
      Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = {}) {
    return PointerEvent(position, button, buttons, modifiers);
  }

  void click(ToolManager& tools, Point position,
      Qt::KeyboardModifiers modifiers = {}) {
    tools.press(
      make_event(position, Qt::LeftButton, Qt::LeftButton, modifiers));
    tools.release(
      make_event(position, Qt::LeftButton, Qt::NoButton, modifiers));
  }

  void double_click(ToolManager& tools, Point position) {
    click(tools, position);
    tools.double_click(
      make_event(position, Qt::LeftButton, Qt::LeftButton));
    tools.release(make_event(position, Qt::LeftButton, Qt::NoButton));
  }

  void drag(ToolManager& tools, Point from, Point to) {
    tools.press(make_event(from, Qt::LeftButton, Qt::LeftButton));
    for(auto i = 1; i <= 4; ++i) {
      tools.move(make_event(
        interpolate(from, to, i / 4.0), Qt::NoButton, Qt::LeftButton));
    }
    tools.release(make_event(to, Qt::LeftButton, Qt::NoButton));
  }

  bool press_key(ToolManager& tools, int key,
      Qt::KeyboardModifiers modifiers = {}, std::u16string text = u"") {
    return tools.key_press(KeyEvent(key, modifiers, false, std::move(text)));
  }

  void type(ToolManager& tools, std::u16string_view text) {
    for(auto character : text) {
      auto key = static_cast<int>(character);
      if(character >= u'a' && character <= u'z') {
        key = Qt::Key_A + (character - u'a');
      }
      press_key(tools, key, {}, std::u16string(1, character));
    }
  }

  const TextSelection& get_selection(Editor& editor) {
    return editor.get_text_selection();
  }

  const Text& get_text(const Document& document, const NodeId& id) {
    return *document.get(id).get_text();
  }

  const std::u16string& get_content(
      const Document& document, const NodeId& id) {
    return *get_text(document, id).m_content;
  }

  Point get_caret_point(const Document& document, const NodeId& id,
      std::size_t index) {
    auto lines = measure_lines(get_text(document, id), get_library());
    auto rect = get_caret_rect(lines, index);
    return get_world_transform(document, id).map(
      Point(rect.m_x, rect.m_y + rect.m_height / 2));
  }
}

TEST_SUITE("TextTool") {
  TEST_CASE("registry") {
    auto document = Document();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto changes = 0;
    auto subscription = tools.subscribe_tool([&] {
      ++changes;
    });
    REQUIRE(tools.get_tool_name() == "select");
    REQUIRE(tools.has_tool("text"));
    REQUIRE_THROWS_AS(tools.set_tool("missing"), std::out_of_range);
    REQUIRE_THROWS_AS(tools.add_tool("text",
      std::make_unique<TextTool>(get_library())), std::invalid_argument);
    tools.set_tool("text");
    REQUIRE(tools.get_tool_name() == "text");
    REQUIRE(changes == 1);
    REQUIRE(dynamic_cast<TextTool*>(&tools.get_tool()));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::TEXT);
    press_key(tools, Qt::Key_Escape);
    REQUIRE(tools.get_tool_name() == "select");
    REQUIRE(changes == 2);
  }

  TEST_CASE("point_text") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    click(tools, Point(300.4, 300.2));
    REQUIRE(tool.is_editing(tools.get_context()));
    auto id = get_selection(editor).get_node();
    auto& node = document.get(id);
    REQUIRE(node.m_parent == board.m_artboard);
    REQUIRE(editor.get_selection().get_nodes() == std::vector{id});
    auto& text = *node.get_text();
    REQUIRE(std::holds_alternative<PositionedFrame>(text.m_frame));
    REQUIRE(text.m_base_style == get_default_text_style());
    REQUIRE(text.m_style.m_fill ==
      Fill(SolidFill(get_default_text_style().m_color)));
    REQUIRE(node.m_header.m_transform == make_translation(200, 200));
    type(tools, u"Hi there");
    REQUIRE(get_content(document, id) == u"Hi there");
    REQUIRE(document.get(id).m_header.m_name == "Hi there");
    REQUIRE(editor.get_history().get_undo_count() == 1);
    REQUIRE(editor.get_history().get_undo_label() ==
      "Create Auto Width Text");
    auto& typed = get_text(document, id);
    REQUIRE(typed.m_layout);
    auto relaid = typed;
    relaid.m_layout = std::nullopt;
    REQUIRE(**typed.m_layout == store_layout(relaid, get_library()));
    REQUIRE(measure_text(typed, get_library()).m_width > 50);
    REQUIRE(press_key(tools, Qt::Key_Escape));
    REQUIRE(tools.get_tool_name() == "text");
    REQUIRE(!get_selection(editor).is_editing());
    REQUIRE(editor.get_selection().get_nodes() == std::vector{id});
    REQUIRE(press_key(tools, Qt::Key_Return));
    REQUIRE(get_selection(editor).get_node() == id);
    REQUIRE(get_selection(editor).get_range() == TextRange(0, 8));
    tool.commit(tools.get_context());
    REQUIRE(press_key(tools, Qt::Key_Escape));
    REQUIRE(tools.get_tool_name() == "text");
    REQUIRE(editor.get_selection().is_empty());
    REQUIRE(press_key(tools, Qt::Key_Escape));
    REQUIRE(tools.get_tool_name() == "select");
    REQUIRE(editor.undo());
    REQUIRE(!document.find(id));
  }

  TEST_CASE("snapping") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    auto& guides =
      dynamic_cast<SmartGuides&>(tools.get_context().get_snap_service());
    tools.move(make_event(Point(103, 250), Qt::NoButton, Qt::NoButton));
    REQUIRE(guides.get_lines() ==
      std::vector{GuideLine(Point(100, 100), Point(100, 500))});
    tools.move(make_event(Point(160, 460), Qt::NoButton, Qt::NoButton));
    REQUIRE(guides.get_lines().empty());
    auto is_hovered = false;
    for(auto& shape : tools.draw().m_shapes) {
      if(shape.m_fill == make_color(0x26, 0x80, 0xEB)) {
        is_hovered = true;
      }
    }
    REQUIRE(is_hovered);
    click(tools, Point(403.4, 250.2));
    REQUIRE(tool.is_editing(tools.get_context()));
    auto id = get_selection(editor).get_node();
    REQUIRE(document.get(id).m_parent == board.m_artboard);
    REQUIRE(document.get(id).m_header.m_transform ==
      make_translation(300, 150));
    tools.leave();
    REQUIRE(guides.get_lines().empty());
  }

  TEST_CASE("area_text") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    drag(tools, Point(200, 200), Point(260, 300));
    REQUIRE(tool.is_editing(tools.get_context()));
    auto id = get_selection(editor).get_node();
    auto& node = document.get(id);
    REQUIRE(node.m_header.m_transform == make_translation(100, 100));
    REQUIRE(std::get<AutoHeightFrame>(node.get_text()->m_frame).m_width ==
      60);
    REQUIRE(editor.get_history().get_undo_label() == "Draw Text");
    type(tools, u"aaaa bbbb cccc dddd");
    REQUIRE(measure_lines(get_text(document, id), get_library()).size() > 1);
    REQUIRE(document.get(id).m_header.m_name == "aaaa bbbb cccc dddd");
    press_key(tools, Qt::Key_Return);
    type(tools, u"eeee");
    REQUIRE(document.get(id).m_header.m_name == "aaaa bbbb cccc dddd\neeee");
  }

  TEST_CASE("empty_text") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    get_text_tool(tools);
    tools.set_tool("text");
    click(tools, Point(300, 300));
    auto id = get_selection(editor).get_node();
    REQUIRE(document.find(id));
    REQUIRE(press_key(tools, Qt::Key_Escape));
    REQUIRE(!document.find(id));
    REQUIRE(editor.get_history().get_undo_count() == 0);
    REQUIRE(document.get(board.m_artboard).m_children.size() == 1);
    REQUIRE(tools.get_tool_name() == "text");
  }

  TEST_CASE("click_outside") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    click(tools, Point(300, 300));
    auto id = get_selection(editor).get_node();
    type(tools, u"x");
    auto count = document.get(board.m_artboard).m_children.size();
    click(tools, Point(650, 450));
    REQUIRE(!tool.is_editing(tools.get_context()));
    REQUIRE(tools.get_tool_name() == "text");
    REQUIRE(editor.get_selection().get_nodes() == std::vector{id});
    REQUIRE(get_content(document, id) == u"x");
    REQUIRE(document.get(board.m_artboard).m_children.size() == count);
    click(tools, get_caret_point(document, board.m_text, 2));
    REQUIRE(get_selection(editor).get_node() == board.m_text);
    REQUIRE(get_selection(editor).get_caret() == 2);
    click(tools, get_caret_point(document, id, 1));
    REQUIRE(!tool.is_editing(tools.get_context()));
    REQUIRE(editor.get_selection().get_nodes() == std::vector{board.m_text});
    click(tools, get_caret_point(document, board.m_text, 2));
    REQUIRE(tool.is_editing(tools.get_context()));
    click(tools, Point(650, 450));
    REQUIRE(editor.get_selection().get_nodes() == std::vector{board.m_text});
    click(tools, Point(650, 450));
    REQUIRE(tool.is_editing(tools.get_context()));
    REQUIRE(document.get(board.m_artboard).m_children.size() == count + 1);
  }

  TEST_CASE("handed_over_text") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    auto point = get_caret_point(document, board.m_text, 3);
    double_click(tools, point);
    REQUIRE(tool.is_editing(tools.get_context()));
    REQUIRE(press_key(tools, Qt::Key_Escape));
    REQUIRE(tools.get_tool_name() == "select");
    REQUIRE(editor.get_selection().get_nodes() == std::vector{board.m_text});
    double_click(tools, point);
    REQUIRE(tool.is_editing(tools.get_context()));
    click(tools, Point(650, 450));
    REQUIRE(!tool.is_editing(tools.get_context()));
    REQUIRE(tools.get_tool_name() == "select");
    REQUIRE(document.get(board.m_artboard).m_children.size() == 1);
  }

  TEST_CASE("selection_change") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    click(tools, Point(300, 300));
    auto id = get_selection(editor).get_node();
    REQUIRE(tool.is_editing(tools.get_context()));
    editor.get_selection().select(board.m_text);
    REQUIRE(!tool.is_editing(tools.get_context()));
    REQUIRE(!press_key(tools, Qt::Key_A, {}, u"a"));
    REQUIRE(!get_selection(editor).is_editing());
    REQUIRE(!document.find(id));
  }

  TEST_CASE("select_tool_double_click") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    auto point = get_caret_point(document, board.m_text, 3);
    double_click(tools, point);
    REQUIRE(tools.get_tool_name() == "text");
    REQUIRE(tool.is_editing(tools.get_context()));
    REQUIRE(get_selection(editor).get_node() == board.m_text);
    REQUIRE(get_selection(editor).get_anchor() == 0);
    REQUIRE(get_selection(editor).get_caret() == 11);
    REQUIRE(editor.get_selection().get_nodes() == std::vector{board.m_text});
    click(tools, point);
    REQUIRE(get_selection(editor).get_range() == TextRange(3, 3));
  }

  TEST_CASE("select_tool_enter") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    REQUIRE(!press_key(tools, Qt::Key_Return));
    editor.get_selection().select(
      std::vector<NodeId>({board.m_artboard, board.m_text}));
    REQUIRE(press_key(tools, Qt::Key_Return));
    REQUIRE(tools.get_tool_name() == "text");
    REQUIRE(tool.is_editing(tools.get_context()));
    REQUIRE(get_selection(editor).get_node() == board.m_text);
    REQUIRE(get_selection(editor).get_range() == TextRange(0, 11));
    REQUIRE(editor.get_selection().get_nodes() == std::vector{board.m_text});
  }

  TEST_CASE("click_on_text") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    click(tools, get_caret_point(document, board.m_text, 6));
    REQUIRE(tool.is_editing(tools.get_context()));
    REQUIRE(get_selection(editor).get_node() == board.m_text);
    REQUIRE(get_selection(editor).get_caret() == 6);
    REQUIRE(document.get(board.m_artboard).m_children.size() == 1);
  }

  TEST_CASE("deleting") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 11, 11);
    press_key(tools, Qt::Key_Backspace);
    REQUIRE(get_content(document, board.m_text) == u"Hello worl");
    REQUIRE(document.get(board.m_text).m_header.m_name == "Hello worl");
    press_key(tools, Qt::Key_Backspace, Qt::ControlModifier);
    REQUIRE(get_content(document, board.m_text) == u"Hello ");
    press_key(tools, Qt::Key_Home);
    press_key(tools, Qt::Key_Delete);
    REQUIRE(get_content(document, board.m_text) == u"ello ");
    press_key(tools, Qt::Key_Delete, Qt::ControlModifier);
    REQUIRE(get_content(document, board.m_text) == u"");
    REQUIRE(press_key(tools, Qt::Key_Escape));
    REQUIRE(!document.find(board.m_text));
    REQUIRE(editor.undo());
    REQUIRE(get_content(document, board.m_text) == u"Hello ");
  }

  TEST_CASE("navigation") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 11, 11);
    auto& selection = get_selection(editor);
    press_key(tools, Qt::Key_Home);
    REQUIRE(selection.get_caret() == 0);
    press_key(tools, Qt::Key_End);
    REQUIRE(selection.get_caret() == 11);
    press_key(tools, Qt::Key_Left, Qt::ControlModifier);
    REQUIRE(selection.get_caret() == 6);
    press_key(tools, Qt::Key_Left, Qt::ShiftModifier);
    REQUIRE(selection.get_range() == TextRange(5, 6));
    press_key(tools, Qt::Key_Right);
    REQUIRE(selection.get_range() == TextRange(6, 6));
    press_key(tools, Qt::Key_Right);
    REQUIRE(selection.get_caret() == 7);
    press_key(tools, Qt::Key_Home, Qt::ShiftModifier);
    REQUIRE(selection.get_range() == TextRange(0, 7));
    press_key(tools, Qt::Key_Left);
    REQUIRE(selection.get_range() == TextRange(0, 0));
    press_key(tools, Qt::Key_End, Qt::ControlModifier | Qt::ShiftModifier);
    REQUIRE(selection.get_range() == TextRange(0, 11));
    press_key(tools, Qt::Key_A, Qt::ControlModifier);
    REQUIRE(selection.get_range() == TextRange(0, 11));
  }

  TEST_CASE("line_navigation") {
    auto document = Document();
    auto board = build_board(document, u"abc\nde\nfghi");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 3, 3);
    auto& selection = get_selection(editor);
    press_key(tools, Qt::Key_Down);
    REQUIRE(selection.get_caret() == 6);
    press_key(tools, Qt::Key_Down);
    auto lines = measure_lines(get_text(document, board.m_text),
      get_library());
    auto& content = get_content(document, board.m_text);
    REQUIRE(selection.get_caret() ==
      hit_test_line(lines, content, 2, lines[0].m_carets[3]));
    press_key(tools, Qt::Key_Up);
    press_key(tools, Qt::Key_Up);
    REQUIRE(selection.get_caret() == 3);
    press_key(tools, Qt::Key_Up);
    REQUIRE(selection.get_caret() == 0);
  }

  TEST_CASE("paragraphs") {
    auto document = Document();
    auto board = build_board(document, u"ab");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 1, 1);
    press_key(tools, Qt::Key_Return);
    press_key(tools, Qt::Key_Return, Qt::ShiftModifier);
    press_key(tools, Qt::Key_Tab);
    REQUIRE(get_content(document, board.m_text) == u"a\n\v\tb");
    REQUIRE(measure_lines(get_text(document, board.m_text),
      get_library()).size() == 3);
  }

  TEST_CASE("line_break") {
    auto document = Document();
    auto board = build_board(document, u"");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    {
      auto transaction = Transaction(document);
      auto text = get_text(document, board.m_text);
      text.m_paragraph_style.m_line_height = 20;
      text.m_paragraph_style.m_paragraph_spacing = 20;
      transaction.replace_payload(board.m_text, text);
      transaction.commit();
    }
    tool.edit(tools.get_context(), board.m_text, 0, 0);
    type(tools, u"one two");
    press_key(tools, Qt::Key_Return, Qt::ShiftModifier);
    type(tools, u"three");
    press_key(tools, Qt::Key_Return);
    type(tools, u"four");
    auto& text = get_text(document, board.m_text);
    REQUIRE(*text.m_content == u"one two\vthree\nfour");
    REQUIRE(document.get(board.m_text).m_header.m_name ==
      "one two\vthree\nfour");
    auto& paragraphs = (*text.m_layout)->m_paragraphs;
    REQUIRE(paragraphs.size() == 3);
    auto& first = paragraphs[0].m_lines.front().m_runs.front();
    REQUIRE(first.m_from == 0);
    REQUIRE(first.m_to == 7);
    REQUIRE(first.m_position.m_y == 0);
    auto& second = paragraphs[1].m_lines.front().m_runs.front();
    REQUIRE(second.m_from == 8);
    REQUIRE(second.m_to == 13);
    REQUIRE(second.m_position.m_y == 40);
    auto& third = paragraphs[2].m_lines.front().m_runs.front();
    REQUIRE(third.m_from == 14);
    REQUIRE(third.m_to == 18);
    REQUIRE(third.m_position.m_y == 80);
  }

  TEST_CASE("disabled_naming") {
    auto document = Document();
    auto board = build_board(document, u"Hello");
    {
      auto transaction = Transaction(document);
      auto header = document.get(board.m_text).m_header;
      header.m_name = "Fixed";
      header.m_is_naming_disabled = true;
      transaction.replace_header(header);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 5, 5);
    type(tools, u" there");
    REQUIRE(get_content(document, board.m_text) == u"Hello there");
    REQUIRE(document.get(board.m_text).m_header.m_name == "Fixed");
  }

  TEST_CASE("typing_over_selection") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 0, 5);
    type(tools, u"J");
    REQUIRE(get_content(document, board.m_text) == u"J world");
    REQUIRE(get_selection(editor).get_range() == TextRange(1, 1));
  }

  TEST_CASE("undo_merging") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 11, 11);
    auto& history = editor.get_history();
    type(tools, u"!!!");
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(history.get_undo_label() == "Edit Text");
    press_key(tools, Qt::Key_Left);
    type(tools, u"?");
    REQUIRE(history.get_undo_count() == 2);
    press_key(tools, Qt::Key_Backspace);
    press_key(tools, Qt::Key_Backspace);
    REQUIRE(history.get_undo_count() == 3);
    REQUIRE(get_content(document, board.m_text) == u"Hello world!!");
    REQUIRE(editor.undo());
    REQUIRE(get_content(document, board.m_text) == u"Hello world!!?!");
    REQUIRE(editor.undo());
    REQUIRE(get_content(document, board.m_text) == u"Hello world!!!");
    REQUIRE(editor.undo());
    REQUIRE(get_content(document, board.m_text) == u"Hello world");
  }

  TEST_CASE("clipboard") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 6, 11);
    REQUIRE(press_key(tools, Qt::Key_C, Qt::ControlModifier));
    REQUIRE(QGuiApplication::clipboard()->text() == "world");
    auto data = QGuiApplication::clipboard()->mimeData();
    for(auto format : {"Rich Text Format", "Rich Text Format Without Objects",
        "RTF As Text"}) {
      auto rich = data->data(QStringLiteral(
        "application/x-qt-windows-mime;value=\"%1\"").arg(format));
      REQUIRE(rich.startsWith("{\\rtf1\\fbidis\\ansi"));
      REQUIRE(rich.endsWith(QByteArray(" world}\r\n", 10)));
    }
    press_key(tools, Qt::Key_Home);
    REQUIRE(press_key(tools, Qt::Key_V, Qt::ControlModifier));
    REQUIRE(get_content(document, board.m_text) == u"worldHello world");
    REQUIRE(get_selection(editor).get_caret() == 5);
    press_key(tools, Qt::Key_A, Qt::ControlModifier);
    REQUIRE(press_key(tools, Qt::Key_X, Qt::ControlModifier));
    REQUIRE(QGuiApplication::clipboard()->text() == "worldHello world");
    REQUIRE(get_content(document, board.m_text) == u"");
    QGuiApplication::clipboard()->setText("a\r\nb");
    press_key(tools, Qt::Key_V, Qt::ControlModifier);
    REQUIRE(get_content(document, board.m_text) == u"a\nb");
  }

  TEST_CASE("foreign_clipboard_formats") {
    auto document = Document();
    auto board = build_board(document, u"ab\u4e2dcd");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    auto has_formats = [] {
      auto data = QGuiApplication::clipboard()->mimeData();
      auto has = [&] (QString format) {
        return data->hasFormat(
          QStringLiteral("application/x-qt-windows-mime;value=\"%1\"").
            arg(format));
      };
      return has("RTF in UTF8") && has("RTF with NCRs for nonASCII");
    };
    tool.edit(tools.get_context(), board.m_text, 0, 2);
    REQUIRE(press_key(tools, Qt::Key_C, Qt::ControlModifier));
    REQUIRE(!has_formats());
    tool.edit(tools.get_context(), board.m_text, 1, 3);
    REQUIRE(press_key(tools, Qt::Key_C, Qt::ControlModifier));
    REQUIRE(has_formats());
    auto rich = QGuiApplication::clipboard()->mimeData()->data(
      "application/x-qt-windows-mime;value=\"RTF in UTF8\"");
    REQUIRE(rich.startsWith("{\\urtf1"));
    REQUIRE(rich.contains("b\\f1 \xe4\xb8\xad}"));
    tool.edit(tools.get_context(), board.m_text, 3, 5);
    REQUIRE(press_key(tools, Qt::Key_C, Qt::ControlModifier));
    REQUIRE(has_formats());
  }

  TEST_CASE("input_method") {
    auto document = Document();
    auto board = build_board(document, u"Hello");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    auto& context = tools.get_context();
    tool.edit(context, board.m_text, 5, 5);
    tool.input_method(context, InputMethodEvent(u"", u"ka", 2, 0, 0));
    REQUIRE(get_content(document, board.m_text) == u"Helloka");
    REQUIRE(tool.get_preedit() == TextRange(5, 7));
    REQUIRE(get_selection(editor).get_caret() == 7);
    tool.input_method(context, InputMethodEvent(u"", u"kan", 3, 0, 0));
    REQUIRE(get_content(document, board.m_text) == u"Hellokan");
    tool.input_method(context, InputMethodEvent(u"\u304B\u3093", u"", 0, 0, 0));
    REQUIRE(get_content(document, board.m_text) == u"Hello\u304B\u3093");
    REQUIRE(!tool.get_preedit());
    REQUIRE(get_selection(editor).get_caret() == 7);
    REQUIRE(editor.get_history().get_undo_count() == 1);
    tool.input_method(context, InputMethodEvent(u"", u"a", 1, 0, 0));
    REQUIRE(get_content(document, board.m_text) == u"Hello\u304B\u3093a");
    tool.commit(context);
    REQUIRE(get_content(document, board.m_text) == u"Hello\u304B\u3093");
    REQUIRE(editor.get_history().get_undo_count() == 1);
  }

  TEST_CASE("mouse_selection") {
    auto document = Document();
    auto board = build_board(document, u"Hello big world\nnext line");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 0, 0);
    auto& selection = get_selection(editor);
    auto point = get_caret_point(document, board.m_text, 7);
    tools.double_click(make_event(point, Qt::LeftButton, Qt::LeftButton));
    tools.release(make_event(point, Qt::LeftButton, Qt::NoButton));
    REQUIRE(selection.get_range() == TextRange(6, 10));
    click(tools, point);
    REQUIRE(selection.get_range() == TextRange(0, 15));
    click(tools, get_caret_point(document, board.m_text, 2));
    REQUIRE(selection.get_range() == TextRange(2, 2));
    click(tools, get_caret_point(document, board.m_text, 13),
      Qt::ShiftModifier);
    REQUIRE(selection.get_range() == TextRange(2, 13));
    drag(tools, get_caret_point(document, board.m_text, 1),
      get_caret_point(document, board.m_text, 20));
    REQUIRE(selection.get_anchor() == 1);
    REQUIRE(selection.get_caret() == 20);
  }

  TEST_CASE("caret_drawing") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_view(Matrix(), 2, Size(1000, 800));
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 3, 3);
    auto find_caret = [&] {
      auto overlay = tools.draw();
      return std::count_if(overlay.m_shapes.begin(), overlay.m_shapes.end(),
        [] (const auto& shape) {
          return shape.m_size.m_height == 0.5 &&
            shape.m_fill == make_color(0, 0, 0);
        });
    };
    REQUIRE(find_caret() == 1);
    tool.blink();
    REQUIRE(!tool.is_caret_visible());
    REQUIRE(find_caret() == 0);
    press_key(tools, Qt::Key_Right, Qt::ShiftModifier);
    REQUIRE(tool.is_caret_visible());
    REQUIRE(find_caret() == 0);
    auto caret = tool.get_caret_rect(tools.get_context());
    REQUIRE(caret);
    REQUIRE(caret->m_height > 0);
  }

  TEST_CASE("highlight") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 3, 3);
    auto images = tools.draw().m_images.size();
    tool.edit(tools.get_context(), board.m_text, 0, 5);
    auto overlay = tools.draw();
    REQUIRE(overlay.m_images.size() == images + 1);
    auto& highlight = overlay.m_images.back();
    auto lines = measure_lines(get_text(document, board.m_text), get_library());
    auto rect = get_selection_rects(lines, 0, 5).front();
    auto origin = get_world_transform(document, board.m_text).map(
      rect.get_top_left());
    REQUIRE(highlight.m_position ==
      Point(std::floor(origin.m_x), std::floor(origin.m_y)));
    auto& image = *highlight.m_image;
    REQUIRE(image.width() == static_cast<int>(
      std::ceil(origin.m_x + rect.m_width) - std::floor(origin.m_x)));
    auto blue = 0;
    auto white = 0;
    for(auto y = 0; y != image.height(); ++y) {
      for(auto x = 0; x != image.width(); ++x) {
        auto pixel = image.pixelColor(x, y);
        if(pixel == QColor(0x33, 0x99, 0xFF)) {
          ++blue;
        } else if(pixel.red() > 0xC0 && pixel.alpha() == 0xFF) {
          ++white;
        }
      }
    }
    REQUIRE(blue > white);
    REQUIRE(white > 0);
  }

  TEST_CASE("pending_style") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 5, 5);
    auto caret = tool.get_caret_rect(tools.get_context());
    auto style = get_text(document, board.m_text).m_base_style;
    style.m_font.m_size = 40;
    editor.get_text_selection().set_pending_style(style);
    REQUIRE(tool.get_caret_rect(tools.get_context()) == caret);
    type(tools, u"ab");
    auto& text = get_text(document, board.m_text);
    REQUIRE(*text.m_content == u"Helloab world");
    REQUIRE(text.m_runs.size() == 3);
    REQUIRE(text.m_runs[0].m_length == 5);
    REQUIRE(text.m_runs[1].m_length == 2);
    REQUIRE(text.m_runs[1].m_style.m_font.m_size == 40);
    REQUIRE(text.m_runs[2].m_style.m_font.m_size == 20);
    REQUIRE(!editor.get_text_selection().get_pending_style());
    REQUIRE(editor.get_history().get_undo_count() == 1);
  }

  TEST_CASE("pending_hyperlink") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 5, 5);
    auto& selection = editor.get_text_selection();
    selection.set_pending_hyperlink("https://example.com");
    type(tools, u"ab");
    auto& text = get_text(document, board.m_text);
    REQUIRE(text.m_runs.size() == 3);
    REQUIRE(text.m_runs[1].m_length == 2);
    REQUIRE(text.m_runs[1].m_hyperlink == "https://example.com");
    REQUIRE(text.m_runs[0].m_hyperlink.empty());
    REQUIRE(!selection.get_pending_hyperlink());
  }

  TEST_CASE("last_style") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    auto style = get_text(document, board.m_text).m_base_style;
    style.m_font = Font("Segoe UI", "Bold", "SegoeUI-Bold", 15);
    style.m_color = make_color(255, 0, 0);
    style.m_letter_spacing = 50;
    style.m_is_underlined = true;
    style.m_transform = TextTransform::UPPERCASE;
    {
      auto transaction = Transaction(document);
      auto text = get_text(document, board.m_text);
      text.m_base_style = style;
      text.m_style.m_fill = SolidFill(style.m_color);
      text.m_style.m_stroke =
        Stroke(make_color(0, 0, 255), 2, StrokeAlignment::OUTSIDE);
      text.m_paragraph_style.m_paragraph_spacing = 20;
      text.m_paragraph_style.m_alignment = TextAlignment::CENTER;
      transaction.replace_payload(board.m_text, text);
      transaction.commit();
    }
    tool.edit(tools.get_context(), board.m_text, 3, 3);
    tool.commit(tools.get_context());
    click(tools, Point(300, 200));
    auto id = get_selection(editor).get_node();
    auto& text = get_text(document, id);
    auto expected = get_default_text_style();
    expected.m_font = style.m_font;
    expected.m_color = style.m_color;
    expected.m_letter_spacing = style.m_letter_spacing;
    REQUIRE(text.m_base_style == expected);
    REQUIRE(text.m_style.m_fill == Fill(SolidFill(style.m_color)));
    REQUIRE(text.m_style.m_stroke == Stroke(make_color(0, 0, 255), 2));
    REQUIRE(text.m_paragraph_style.m_paragraph_spacing == 20);
    REQUIRE(text.m_paragraph_style.m_alignment == TextAlignment::CENTER);
  }

  TEST_CASE("text_in_boolean_group") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto shape = Shape();
    shape.m_geometry = CompoundShape(
      CompoundOperation::UNION, Shared(make_rectangle(Rect(0, 0, 40, 40))));
    shape.m_style.m_fill = SolidFill(make_color(1, 2, 3));
    shape.m_style.m_stroke = Stroke(make_color(4, 5, 6), 3);
    auto header = make_header("Union", make_translation(50, 50));
    header.m_opacity = 0.5;
    header.m_blend_mode = BlendMode::MULTIPLY;
    auto compound = NodeId();
    {
      auto transaction = Transaction(document);
      compound = transaction.append(board.m_artboard, header, shape);
      transaction.append(
        compound, make_header("Rectangle"), make_rectangle_shape(40, 40));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    REQUIRE(editor.get_context().enter(compound));
    tools.set_tool("text");
    click(tools, Point(300, 300));
    REQUIRE(tool.is_editing(tools.get_context()));
    type(tools, u"Go");
    auto& node = document.get(editor.get_selection().get_primary());
    REQUIRE(node.m_parent == compound);
    REQUIRE(node.m_header.m_opacity == 0.5);
    REQUIRE(node.m_header.m_blend_mode == BlendMode::MULTIPLY);
    REQUIRE(*node.get_text()->m_content == u"Go");
    REQUIRE(node.get_text()->m_style.m_fill == shape.m_style.m_fill);
    REQUIRE(!node.get_text()->m_style.m_stroke->m_is_enabled);
  }

  TEST_CASE("grouped_text") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto group = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(board.m_artboard, make_header("Group"),
        Group());
      transaction.move(board.m_text, group, 0);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    auto point = get_caret_point(document, board.m_text, 2);
    click(tools, point);
    REQUIRE(!tool.is_editing(tools.get_context()));
    REQUIRE(editor.get_selection().get_nodes() == std::vector{board.m_text});
    REQUIRE(editor.get_context().get_container() == group);
    click(tools, point);
    REQUIRE(tool.is_editing(tools.get_context()));
    REQUIRE(get_selection(editor).get_caret() == 2);
  }

  TEST_CASE("punctuation_double_click") {
    auto document = Document();
    auto board = build_board(document, u"Hello, big world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 0, 0);
    auto left = get_caret_point(document, board.m_text, 5);
    auto right = get_caret_point(document, board.m_text, 6);
    auto point = Point((left.m_x + right.m_x) / 2 + 0.5, left.m_y);
    tools.double_click(make_event(point, Qt::LeftButton, Qt::LeftButton));
    tools.release(make_event(point, Qt::LeftButton, Qt::NoButton));
    REQUIRE(get_selection(editor).get_range() == TextRange(5, 7));
  }

  TEST_CASE("text_keys") {
    auto document = Document();
    auto board = build_board(document, u"Hello world");
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    auto& context = tools.get_context();
    auto letter = KeyEvent(Qt::Key_V, {}, false, u"v");
    REQUIRE(!tool.is_text_key(context, letter));
    tools.set_tool("text");
    tool.edit(context, board.m_text, 0, 0);
    REQUIRE(tool.is_text_key(context, letter));
    REQUIRE(tool.is_text_key(context, KeyEvent(Qt::Key_Delete, {})));
    REQUIRE(tool.is_text_key(context,
      KeyEvent(Qt::Key_C, Qt::ControlModifier, false, u"\x03")));
    REQUIRE(!tool.is_text_key(context,
      KeyEvent(Qt::Key_Z, Qt::ControlModifier, false, u"\x1A")));
    REQUIRE(!tool.is_text_key(context,
      KeyEvent(Qt::Key_S, Qt::ControlModifier, false, u"\x13")));
  }

  TEST_CASE("typing_performance") {
    auto document = Document();
    auto board = build_board(document, std::u16string(2000, u'a'));
    {
      auto transaction = Transaction(document);
      for(auto i = 0; i != 20000; ++i) {
        transaction.append(board.m_artboard, make_header("Rectangle",
          make_translation(i % 500, (i / 500) % 300)),
          make_rectangle_shape(10, 10));
      }
      auto text = make_label(std::u16string(2000, u'a'));
      for(auto i = std::size_t(0); i < 2000; i += 9) {
        auto content = std::u16string(*text.m_content);
        content[i] = u' ';
        text.m_content = Shared(std::move(content));
      }
      text.m_frame = AutoHeightFrame(400);
      transaction.replace_payload(board.m_text, text);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto& tool = get_text_tool(tools);
    tools.set_tool("text");
    tool.edit(tools.get_context(), board.m_text, 1000, 1000);
    auto start = std::chrono::steady_clock::now();
    auto count = 20;
    for(auto i = 0; i != count; ++i) {
      type(tools, u"b");
      tools.draw();
    }
    auto elapsed = std::chrono::duration<double, std::milli>(
      std::chrono::steady_clock::now() - start).count() / count;
    MESSAGE("Typed into a 2000 character paragraph among 20000 nodes in " <<
      elapsed << " ms per character");
    REQUIRE(get_content(document, board.m_text).size() == 2020);
    REQUIRE(editor.get_history().get_undo_count() == 1);
  }

  TEST_CASE("repeat_grid_text") {
    auto document = Document();
    auto cells = std::vector<NodeId>();
    auto texts = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_repeat_grid =
        RepeatGrid(Size(200, 40), 20, 20, 1, 2, Size(200, 100));
      auto grid = transaction.append(
        NodeId(), make_header("Grid", make_translation(100, 100)), group);
      for(auto i = 0; i != 2; ++i) {
        cells.push_back(transaction.append(
          grid, make_header("", make_translation(0, 60 * i)), Group()));
        texts.push_back(transaction.append(
          cells.back(), make_header("Text"), make_text(u"Hello")));
      }
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    tools.set_tool("text");
    editor.get_context().enter(cells[0]);
    click(tools, Point(110, 170));
    REQUIRE(editor.get_text_selection().get_node() == texts[1]);
    REQUIRE(editor.get_context().get_container() == cells[1]);
  }
}

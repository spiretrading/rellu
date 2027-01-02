#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <string>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/PathCommands.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/ScrollGroupCommands.hpp"
#include "Rellu/Commands/StackCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Editor/Editor.hpp"
#include "Rellu/Io/XdImporters.hpp"
#include "Rellu/Io/XdPackage.hpp"
#include "Rellu/Io/XdWriter.hpp"
#include "Rellu/Model/DocumentComparison.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "Rellu/Model/Transaction.hpp"
#include "Rellu/Tools/ToolManager.hpp"
#include "Rellu/Ui/Clipboard.hpp"

using namespace Rellu;

namespace {
  NodeHeader make_header(std::string name, const Matrix& transform = Matrix()) {
    auto header = NodeHeader();
    header.m_id = generate_node_id();
    header.m_name = std::move(name);
    header.m_has_custom_name = !header.m_name.empty();
    header.m_transform = transform;
    return header;
  }

  Shape make_rectangle(double width, double height, const Color& color) {
    auto shape = Shape();
    shape.m_geometry =
      RectangleShape(Rect(0, 0, width, height), CornerRadii(0, 0, 0, 0));
    shape.m_style.m_fill = SolidFill(color);
    return shape;
  }

  Text make_label(const std::u16string& content) {
    auto text = Text();
    text.m_content = Shared(content);
    text.m_frame = PositionedFrame();
    text.m_base_style.m_font = Font("Roboto", "Regular", "Roboto-Regular", 14);
    text.m_style.m_fill = SolidFill(text.m_base_style.m_color);
    text.m_runs.push_back(TextRun(content.size(), text.m_base_style));
    return text;
  }

  std::vector<std::string> filter(std::vector<std::string> differences) {
    std::erase(differences, "document opaque data differs");
    return differences;
  }

  std::string join(const std::vector<std::string>& differences) {
    auto text = std::string();
    for(auto& difference : differences) {
      text += difference + '\n';
    }
    return text;
  }

  NodeId find_copy(const Document& document, const NodeId& instance,
      const NodeId& source) {
    for(auto& entry : get_instance_role(document.get(instance))->m_sync_map) {
      if(entry.second == source) {
        return entry.first;
      }
    }
    return NodeId();
  }

  NodeId find_layer(
      const Document& document, const NodeId& root, const std::string& name) {
    auto pending = std::vector{root};
    while(!pending.empty()) {
      auto id = pending.back();
      pending.pop_back();
      if(find_rendered_node(document, id)->m_header.m_name == name) {
        return id;
      }
      auto& children = document.get(id).m_children;
      pending.insert(pending.end(), children.begin(), children.end());
    }
    return NodeId();
  }

  void execute(Editor& editor, const NodeId& id,
      std::unique_ptr<Command> command) {
    editor.get_context().enclose(std::vector{id});
    editor.get_selection().select(id);
    editor.execute(std::move(command));
  }

  const Command* wrap(Editor& editor, const NodeId& id,
      std::unique_ptr<Command> command) {
    editor.get_context().enclose(std::vector{id});
    editor.get_selection().select(id);
    return editor.execute(std::move(command));
  }

  NodeId insert(
      Editor& editor, const ComponentId& component, const NodeId& parent) {
    return static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(
        component, parent, make_translation(0, 0)))).get_instance();
  }

  struct Card {
    NodeId m_button;
    NodeId m_card;
    ComponentId m_component;
    StateId m_state;
  };

  Card build_card(Document& document, Editor& editor) {
    auto card = Card();
    {
      auto transaction = Transaction(document);
      card.m_button = transaction.append(NodeId(),
        make_header("Button", make_translation(0, 200)), Group());
      transaction.append(card.m_button, make_header("Background"),
        make_rectangle(80, 30, make_color(255, 0, 0)));
      transaction.append(card.m_button,
        make_header("Label", make_translation(10, 20)), make_label(u"OK"));
      card.m_card =
        transaction.append(NodeId(), make_header("Card"), Group());
      transaction.append(card.m_card,
        make_header("Edge", make_translation(0, 40)),
        make_rectangle(90, 2, make_color(0, 0, 0)));
      transaction.commit();
    }
    auto make = [&] (NodeId& group) {
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{group})));
      group = made.get_main();
      return made.get_component();
    };
    insert(editor, make(card.m_button), card.m_card);
    card.m_component = make(card.m_card);
    card.m_state = static_cast<const AddStateCommand&>(*editor.execute(
      std::make_unique<AddStateCommand>(
        card.m_component, "On", StateKind::NEW))).get_state();
    return card;
  }

  void require_sync_maps(const Document& document) {
    document.get_nodes().for_each([&] (const auto& node) {
      if(auto role = get_instance_role(node)) {
        for(auto& entry : role->m_sync_map) {
          auto layer = document.find(entry.first);
          REQUIRE(layer);
          REQUIRE(find_instance(document, layer->m_parent) == node.get_id());
        }
      }
    });
  }

  void require_round_trip(const Document& document) {
    auto imported = Document();
    auto report = import_xd(XdPackage(write_xd(document)), imported);
    REQUIRE(report.m_warnings.empty());
    REQUIRE(join(filter(find_differences(document, imported))) == "");
    auto rewritten = Document();
    import_xd(XdPackage(write_xd(imported)), rewritten);
    REQUIRE(join(find_differences(imported, rewritten)) == "");
  }

  void require_same_file(const Document& document, const Document& expected) {
    auto written = Document();
    import_xd(XdPackage(write_xd(document)), written);
    REQUIRE(join(filter(find_differences(expected, written))) == "");
  }

  struct PhotoCard {
    NodeId m_main;
    ComponentId m_component;
    std::vector<NodeId> m_copies;
  };

  NodeId build_boolean_window(Editor& editor, const NodeId& card) {
    auto& document = editor.get_document();
    auto operands = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      operands.push_back(transaction.append(card,
        make_header("Left", make_translation(140, 15)),
        make_rectangle(20, 40, make_color(0, 0, 255))));
      operands.push_back(transaction.append(card,
        make_header("Right", make_translation(170, 15)),
        make_rectangle(30, 40, make_color(0, 0, 255))));
      transaction.commit();
    }
    auto window =
      static_cast<const BooleanCommand&>(*wrap(editor, operands.front(),
        std::make_unique<BooleanCommand>(
          operands, CompoundOperation::UNION))).get_compound();
    auto transaction = Transaction(document);
    auto header = document.get(window).m_header;
    header.m_name = "Window";
    header.m_has_custom_name = true;
    transaction.replace_header(std::move(header));
    transaction.commit();
    return window;
  }

  PhotoCard build_photo_card(Document& document, bool is_boolean = false) {
    auto editor = Editor(document);
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(NodeId(), make_header("Card"), Group());
      transaction.append(card, make_header("Plate"),
        make_rectangle(300, 90, make_color(255, 255, 255)));
      transaction.append(card, make_header("Photo", make_translation(130, 10)),
        make_rectangle(100, 60, make_color(255, 0, 0)));
      if(!is_boolean) {
        transaction.append(card,
          make_header("Window", make_translation(140, 15)),
          make_rectangle(60, 40, make_color(0, 0, 255)));
      }
      transaction.commit();
    }
    if(is_boolean) {
      build_boolean_window(editor, card);
    }
    auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{card})));
    auto photo_card =
      PhotoCard(made.get_main(), made.get_component(), {});
    for(auto i = 0; i != 3; ++i) {
      photo_card.m_copies.push_back(
        insert(editor, photo_card.m_component, NodeId()));
    }
    auto move = [&] (const NodeId& copy, const std::string& name) {
      auto layer = find_layer(document, copy, name);
      execute(editor, layer, std::make_unique<TranslateCommand>(
        std::vector{layer}, Point(12, 7)));
    };
    move(photo_card.m_copies[1], "Photo");
    move(photo_card.m_copies[2], "Window");
    return photo_card;
  }

  std::vector<Point> get_window_places(
      const Document& document, const PhotoCard& card) {
    auto roots = card.m_copies;
    roots.push_back(card.m_main);
    roots.push_back(document.get_resources().m_components.at(
      card.m_component).m_master);
    auto places = std::vector<Point>();
    for(auto& root : roots) {
      auto frame = *invert(get_world_transform(document, root));
      auto place = [&] {
        auto window = find_layer(document, root, "Window");
        if(!window.is_nil()) {
          return get_world_transform(document, window);
        }
        auto group =
          document.get(find_layer(document, root, "Photo")).m_parent;
        auto& mask = find_rendered_node(document, group)->get_group()->m_mask;
        REQUIRE(mask);
        return get_world_transform(document, group) *
          mask->m_shapes.front().m_transform;
      }();
      places.push_back((frame * place).map(Point(0, 0)));
    }
    return places;
  }
}

TEST_SUITE("ComponentRoundTrip") {
  TEST_CASE("edits") {
    auto document = Document();
    auto artboard = NodeId();
    auto group = NodeId();
    auto background = NodeId();
    auto label = NodeId();
    {
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      frame.m_background = SolidFill(make_color(255, 255, 255));
      artboard = transaction.append(NodeId(), make_header("Home"), frame);
      group = transaction.append(
        artboard, make_header("Button", make_translation(20, 20)), Group());
      background = transaction.append(group, make_header("Background"),
        make_rectangle(80, 30, make_color(255, 0, 0)));
      label = transaction.append(group,
        make_header("Label", make_translation(10, 20)), make_label(u"OK"));
      transaction.commit();
    }
    auto editor = Editor(document);
    editor.get_selection().select(group);
    auto make = editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{group}));
    auto component =
      static_cast<const MakeComponentCommand&>(*make).get_component();
    group = static_cast<const MakeComponentCommand&>(*make).get_main();
    auto master = document.get_resources().m_components.at(component).m_master;
    auto master_background = document.get(master).m_children.front();
    auto master_label = document.get(master).m_children.back();
    auto plain = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(component, artboard,
        make_translation(200, 20)))).get_instance();
    auto edited = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(component, artboard,
        make_translation(200, 100)))).get_instance();
    auto edited_background = find_copy(document, edited, master_background);
    editor.get_selection().select(edited_background);
    editor.execute(std::make_unique<SetFillCommand>(
      std::vector{edited_background}, Fill(SolidFill(make_color(0, 255, 0)))));
    auto edited_label = find_copy(document, edited, master_label);
    editor.get_selection().select(edited_label);
    editor.execute(std::make_unique<EditTextCommand>(
      edited_label, make_label(u"Cancel")));
    editor.get_selection().select(background);
    editor.execute(std::make_unique<SetOpacityCommand>(
      std::vector{background}, 0.5));
    auto state = static_cast<const AddStateCommand&>(*editor.execute(
      std::make_unique<AddStateCommand>(
        component, "Hover State", StateKind::HOVER))).get_state();
    auto main_background = document.get(group).m_children.front();
    editor.get_selection().select(main_background);
    editor.execute(std::make_unique<SetFillCommand>(
      std::vector{main_background}, Fill(SolidFill(make_color(0, 0, 255)))));
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{plain, edited}, state));
    auto& role = *get_instance_role(document.get(edited));
    REQUIRE(role.m_state == state);
    REQUIRE(role.m_overrides.m_properties.empty());
    REQUIRE(role.m_states.size() == 1);
    auto& own = role.m_states.front().m_overrides;
    REQUIRE(own.m_properties.size() == 2);
    REQUIRE(get_instance_role(document.get(group))->m_is_main);
    require_round_trip(document);
    auto written = XdPackage(write_xd(document));
    auto imported = Document();
    import_xd(written, imported);
    REQUIRE(get_instance_role(imported.get(group))->m_is_main);
    auto& imported_role = *get_instance_role(imported.get(edited));
    REQUIRE(imported_role.m_overrides == role.m_overrides);
    REQUIRE(imported_role.m_states.size() == 1);
    REQUIRE(imported_role.m_states.front().m_overrides == own);
    REQUIRE(imported.get_resources().m_components.at(component).
      m_states.size() == 1);
  }

  TEST_CASE("layer_wrapped_in_main_with_master_in_another_frame") {
    enum class Wrapper {
      GRID, GROUP, STACK, HORIZONTAL_SCROLL, VERTICAL_SCROLL, SCROLL
    };
    for(auto wrapper : {Wrapper::GRID, Wrapper::GROUP, Wrapper::STACK,
        Wrapper::HORIZONTAL_SCROLL, Wrapper::VERTICAL_SCROLL,
        Wrapper::SCROLL}) {
      auto is_scrolled = wrapper == Wrapper::HORIZONTAL_SCROLL ||
        wrapper == Wrapper::VERTICAL_SCROLL || wrapper == Wrapper::SCROLL;
      auto document = Document();
      auto editor = Editor(document);
      auto note = NodeId();
      {
        auto transaction = Transaction(document);
        note = transaction.append(NodeId(), make_header("Note"), Group());
        transaction.append(note, make_header("Mat"),
          make_rectangle(300, 90, make_color(255, 255, 255)));
        auto words = transaction.append(
          note, make_header("Words", make_translation(130, 10)), Group());
        transaction.append(words, make_header("Title", make_translation(0, 5)),
          make_rectangle(50, 18, make_color(255, 0, 0)));
        transaction.append(words, make_header("Line", make_translation(0, 40)),
          make_rectangle(140, 12, make_color(0, 0, 255)));
        transaction.commit();
      }
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{note})));
      auto component = made.get_component();
      note = made.get_main();
      auto alike = insert(editor, component, NodeId());
      auto following = insert(editor, component, NodeId());
      auto master = document.get_resources().m_components.at(
        component).m_master;
      auto get_words = [&] (const NodeId& root) {
        return document.get(root).m_children.back();
      };
      {
        auto transaction = Transaction(document);
        auto place = [&] (const NodeId& id, const Matrix& transform) {
          if(auto reference = document.get(id).get_reference()) {
            auto placed = *reference;
            placed.m_transform = transform;
            transaction.replace_payload(id, placed);
          } else {
            auto header = document.get(id).m_header;
            header.m_transform = transform;
            transaction.replace_header(header);
          }
        };
        for(auto& root : {note, alike}) {
          place(get_words(root), get_transform(document, get_words(root)));
          for(auto& layer : document.get(get_words(root)).m_children) {
            place(layer, get_transform(document, layer));
          }
        }
        place(get_words(master), make_translation(-270, -310));
        for(auto& layer : document.get(get_words(master)).m_children) {
          place(layer,
            make_translation(400, 320) * get_transform(document, layer));
        }
        transaction.commit();
      }
      auto require_places = [&] (const Document& document, bool is_wrapped) {
        for(auto& root : {note, master, alike, following}) {
          auto frame = get_world_transform(document, root);
          for(auto& [name, place] : {
              std::pair("Title", Rect(130, 15, 50, 18)),
              std::pair("Line", Rect(130, 50, 140, 12))}) {
            auto layer = find_layer(document, root, name);
            auto bounds = *get_bounds(document, layer,
              *invert(frame) * get_world_transform(document, layer));
            REQUIRE(bounds.m_x == doctest::Approx(place.m_x));
            REQUIRE(bounds.m_y == doctest::Approx(place.m_y));
            REQUIRE(bounds.m_width == doctest::Approx(place.m_width));
            REQUIRE(bounds.m_height == doctest::Approx(place.m_height));
          }
          if(is_wrapped && wrapper == Wrapper::GRID) {
            auto title = find_layer(document, root, "Title");
            auto grid = document.get(document.get(title).m_parent).m_parent;
            auto shown = get_world_transform(document, title).map(
              Point(0, 0)) - get_world_transform(document, grid).map(
              Point(0, 0));
            REQUIRE(shown.m_x == doctest::Approx(0));
            REQUIRE(shown.m_y == doctest::Approx(0));
            REQUIRE(find_rendered_node(document, grid)->get_group()->
              m_repeat_grid->m_size == Size(50, 18));
          }
          if(is_wrapped && is_scrolled) {
            auto title = find_layer(document, root, "Title");
            auto group = document.get(title).m_parent;
            auto main_group =
              document.get(find_layer(document, note, "Title")).m_parent;
            REQUIRE(find_rendered_node(document, group)->get_group()->
              m_scroll_group);
            auto shown = *get_bounds(
              document, group, *invert(frame) *
                get_world_transform(document, group));
            auto main_shown = *get_bounds(document, main_group,
              *invert(get_world_transform(document, note)) *
                get_world_transform(document, main_group));
            REQUIRE(shown.m_x == doctest::Approx(main_shown.m_x));
            REQUIRE(shown.m_y == doctest::Approx(main_shown.m_y));
            REQUIRE(shown.m_width == doctest::Approx(main_shown.m_width));
            REQUIRE(shown.m_height == doctest::Approx(main_shown.m_height));
          }
        }
      };
      require_places(document, false);
      auto title = document.get(get_words(note)).m_children.front();
      auto count = editor.get_history().get_undo_count();
      if(wrapper == Wrapper::GRID) {
        execute(editor, title,
          std::make_unique<RepeatGridCommand>(std::vector{title}));
      } else if(is_scrolled) {
        auto direction = ScrollDirection::PANNING;
        if(wrapper == Wrapper::HORIZONTAL_SCROLL) {
          direction = ScrollDirection::HORIZONTAL;
        } else if(wrapper == Wrapper::VERTICAL_SCROLL) {
          direction = ScrollDirection::VERTICAL;
        }
        execute(editor, title, std::make_unique<ScrollGroupCommand>(
          std::vector{title}, direction));
      } else {
        auto layers = std::vector{title};
        if(wrapper == Wrapper::STACK) {
          layers = document.get(get_words(note)).m_children;
        }
        auto group = static_cast<const GroupCommand&>(*wrap(editor, title,
          std::make_unique<GroupCommand>(layers))).get_group();
        if(wrapper == Wrapper::STACK) {
          execute(editor, group, std::make_unique<SetStackCommand>(
            std::vector{group}, Orientation::VERTICAL, estimate_text_bounds));
        }
      }
      require_places(document, true);
      require_round_trip(document);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      require_places(reopened, true);
      while(editor.get_history().get_undo_count() > count) {
        REQUIRE(editor.undo());
      }
      require_places(document, false);
      while(editor.redo()) {}
      require_places(document, true);
    }
  }

  TEST_CASE("reordered_states") {
    auto document = Document();
    auto editor = Editor(document);
    auto card = build_card(document, editor);
    for(auto name : {"Off", "Busy"}) {
      editor.execute(std::make_unique<AddStateCommand>(
        card.m_component, name, StateKind::NEW));
    }
    auto copy = insert(editor, card.m_component, NodeId());
    execute(editor, copy, std::make_unique<SetInstanceStateCommand>(
      std::vector{copy}, card.m_state));
    auto get_names = [&] (const Document& document) {
      auto names = std::vector<std::string>();
      for(auto& state : document.get_resources().m_components.at(
          card.m_component).m_states) {
        names.push_back(state.m_name);
      }
      return names;
    };
    auto before = Document();
    import_xd(XdPackage(write_xd(document)), before);
    editor.execute(std::make_unique<ReorderStateCommand>(
      card.m_component, card.m_state, 2));
    auto expected = std::vector<std::string>({"Off", "Busy", "On"});
    REQUIRE(get_names(document) == expected);
    REQUIRE(get_instance_role(document.get(copy))->m_state == card.m_state);
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    REQUIRE(get_names(reopened) == expected);
    REQUIRE(get_instance_role(reopened.get(copy))->m_state == card.m_state);
    auto other = Editor(reopened);
    other.execute(std::make_unique<ReorderStateCommand>(
      card.m_component, card.m_state, 0));
    auto rewritten = Document();
    import_xd(XdPackage(write_xd(reopened)), rewritten);
    REQUIRE(get_names(rewritten) ==
      std::vector<std::string>({"On", "Off", "Busy"}));
    REQUIRE(editor.undo());
    require_same_file(document, before);
    REQUIRE(editor.redo());
    REQUIRE(get_names(document) == expected);
  }

  TEST_CASE("masked_in_main") {
    for(auto [is_restored, is_reopened] : {std::pair(false, false),
        std::pair(false, true), std::pair(true, false),
        std::pair(true, true)}) {
      CAPTURE(is_restored);
      CAPTURE(is_reopened);
      auto built = Document();
      auto main = NodeId();
      auto component = ComponentId();
      auto copies = std::vector<NodeId>();
      {
        auto editor = Editor(built);
        auto card = NodeId();
        {
          auto transaction = Transaction(built);
          card = transaction.append(NodeId(), make_header("Card"), Group());
          transaction.append(card, make_header("Plate"),
            make_rectangle(300, 90, make_color(255, 255, 255)));
          transaction.append(card, make_header("Photo", make_translation(
            130, 10)), make_rectangle(100, 60, make_color(255, 0, 0)));
          transaction.append(card, make_header("Window", make_translation(
            140, 15)), make_rectangle(60, 40, make_color(0, 0, 255)));
          transaction.commit();
        }
        auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
          std::make_unique<MakeComponentCommand>(std::vector{card})));
        component = made.get_component();
        main = made.get_main();
        for(auto i = 0; i != 3; ++i) {
          copies.push_back(insert(editor, component, NodeId()));
        }
        execute(editor, copies[1], std::make_unique<TransformCommand>(
          std::vector{copies[1]}, make_rect_mapping(
            Rect(0, 0, 300, 90), Rect(0, 0, 200, 90)), "Resize",
          TransformMode::RESIZE, ResizeRule::RESPONSIVE, estimate_text_bounds));
        auto photo = find_layer(built, copies[2], "Photo");
        execute(editor, photo, std::make_unique<TranslateCommand>(
          std::vector{photo}, Point(12, 7)));
        if(is_restored) {
          execute(editor, main,
            std::make_unique<DeleteCommand>(std::vector{main}));
          main = static_cast<const RestoreMainComponentCommand&>(
            *editor.execute(std::make_unique<RestoreMainComponentCommand>(
              component, make_translation(500, 0)))).get_main();
        }
      }
      auto reopened = Document();
      import_xd(XdPackage(write_xd(built)), reopened);
      auto& document = is_reopened ? reopened : built;
      auto editor = Editor(document);
      auto roots = copies;
      roots.push_back(main);
      roots.push_back(document.get_resources().m_components.at(
        component).m_master);
      auto get_boxes = [&] (const Document& document) {
        auto boxes = std::vector<Rect>();
        for(auto& root : roots) {
          auto frame = *invert(get_world_transform(document, root));
          auto photo = find_layer(document, root, "Photo");
          boxes.push_back(*get_bounds(document, photo,
            frame * get_world_transform(document, photo)));
          auto window = find_layer(document, root, "Window");
          if(!window.is_nil()) {
            boxes.push_back(*get_bounds(document, window,
              frame * get_world_transform(document, window)));
            continue;
          }
          auto group = document.get(photo).m_parent;
          CAPTURE(&root - roots.data());
          REQUIRE(find_rendered_node(document, group)->get_group()->m_mask);
          auto& mask = *find_rendered_node(document, group)->get_group()->
            m_mask;
          REQUIRE(mask.m_shapes.size() == 1);
          REQUIRE(mask.m_shapes.front().m_name == "Window");
          boxes.push_back((frame * get_world_transform(document, group) *
            mask.m_shapes.front().m_transform).map(std::get<RectangleShape>(
              mask.m_shapes.front().m_geometry).m_bounds));
        }
        return boxes;
      };
      auto require_boxes = [&] (const Document& document,
          const std::vector<Rect>& expected) {
        auto boxes = get_boxes(document);
        REQUIRE(boxes.size() == expected.size());
        for(auto i = std::size_t(0); i != boxes.size(); ++i) {
          CAPTURE(i);
          REQUIRE(boxes[i].m_x == doctest::Approx(expected[i].m_x));
          REQUIRE(boxes[i].m_y == doctest::Approx(expected[i].m_y));
          REQUIRE(boxes[i].m_width == doctest::Approx(expected[i].m_width));
          REQUIRE(boxes[i].m_height == doctest::Approx(expected[i].m_height));
        }
      };
      auto original = get_boxes(document);
      auto before = Document();
      import_xd(XdPackage(write_xd(document)), before);
      auto photo = find_layer(document, main, "Photo");
      auto window = find_layer(document, main, "Window");
      auto expected = original;
      expected[2].m_x = expected[3].m_x - 10;
      REQUIRE(static_cast<bool>(
        document.get(window).get_reference()) == is_restored);
      auto command =
        make_mask_command(document, {photo, window}, estimate_text_bounds);
      REQUIRE(command);
      wrap(editor, photo, std::move(command));
      REQUIRE(editor.get_history().get_undo_label() == "Mask with Shape");
      for(auto& root : roots) {
        CAPTURE(&root - roots.data());
        REQUIRE(find_layer(document, root, "Window").is_nil());
      }
      require_boxes(document, expected);
      require_round_trip(document);
      auto saved = Document();
      import_xd(XdPackage(write_xd(document)), saved);
      require_boxes(saved, expected);
      auto after = Document();
      import_xd(XdPackage(write_xd(document)), after);
      REQUIRE(editor.undo());
      require_boxes(document, original);
      require_same_file(document, before);
      REQUIRE(editor.redo());
      REQUIRE(join(filter(find_differences(document, after))) == "");
    }
  }

  TEST_CASE("boolean_of_masked_group") {
    auto document = Document();
    auto photo = NodeId();
    auto window = NodeId();
    auto badge = NodeId();
    {
      auto transaction = Transaction(document);
      photo = transaction.append(NodeId(), make_header("Photo"),
        make_rectangle(100, 60, make_color(255, 0, 0)));
      window = transaction.append(NodeId(),
        make_header("Window", make_translation(10, 5)),
        make_rectangle(60, 40, make_color(0, 0, 255)));
      badge = transaction.append(NodeId(),
        make_header("Badge", make_translation(150, 5)),
        make_rectangle(20, 40, make_color(0, 0, 0)));
      transaction.commit();
    }
    auto editor = Editor(document);
    editor.execute(
      make_mask_command(document, {photo, window}, estimate_text_bounds));
    auto group = document.get(photo).m_parent;
    auto before = Document();
    import_xd(XdPackage(write_xd(document)), before);
    auto compound = static_cast<const BooleanCommand&>(*editor.execute(
      std::make_unique<BooleanCommand>(
        std::vector{group, badge}, CompoundOperation::UNION))).get_compound();
    auto get_box = [&] (const Document& document) {
      auto path = std::get<CompoundShape>(
        document.get(compound).get_shape()->m_geometry).m_path;
      return get_bounds(
        transform(*path, get_world_transform(document, compound)));
    };
    auto require_near = [] (const Rect& box, const Rect& expected) {
      REQUIRE(box.m_x == doctest::Approx(expected.m_x));
      REQUIRE(box.m_y == doctest::Approx(expected.m_y));
      REQUIRE(box.m_width == doctest::Approx(expected.m_width));
      REQUIRE(box.m_height == doctest::Approx(expected.m_height));
    };
    require_near(get_box(document), Rect(10, 5, 160, 40));
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    require_near(get_box(reopened), Rect(10, 5, 160, 40));
    REQUIRE(reopened.get(group).m_parent == compound);
    REQUIRE(reopened.get(group).get_group()->m_mask);
    auto other = Editor(reopened);
    other.execute(std::make_unique<TranslateCommand>(
      std::vector{group}, Point(0, 100)));
    require_near(get_box(reopened), Rect(10, 5, 160, 140));
    REQUIRE(editor.undo());
    require_same_file(document, before);
  }

  TEST_CASE("layer_changed_in_group_in_another_frame") {
    enum class Edit { MOVE, RESIZE, ROTATE, MOVE_GROUP };
    for(auto edit : {
        Edit::MOVE, Edit::RESIZE, Edit::ROTATE, Edit::MOVE_GROUP}) {
      CAPTURE(static_cast<int>(edit));
      auto document = Document();
      auto editor = Editor(document);
      auto note = NodeId();
      {
        auto transaction = Transaction(document);
        note = transaction.append(NodeId(), make_header("Note"), Group());
        transaction.append(note, make_header("Mat"),
          make_rectangle(300, 90, make_color(255, 255, 255)));
        auto words = transaction.append(
          note, make_header("Words", make_translation(130, 10)), Group());
        transaction.append(words, make_header("Title", make_translation(0, 5)),
          make_rectangle(50, 18, make_color(255, 0, 0)));
        transaction.append(words, make_header("Line", make_translation(0, 40)),
          make_rectangle(140, 12, make_color(0, 0, 255)));
        transaction.commit();
      }
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{note})));
      auto component = made.get_component();
      note = made.get_main();
      auto framed = insert(editor, component, NodeId());
      auto following = insert(editor, component, NodeId());
      auto get_words = [&] (const NodeId& root) {
        return document.get(root).m_children.back();
      };
      {
        auto transaction = Transaction(document);
        auto words = get_words(framed);
        auto layers = document.get(words).m_children;
        layers.push_back(words);
        for(auto& layer : layers) {
          auto offset = make_translation(400, 320);
          auto reference = *document.get(layer).get_reference();
          reference.m_transform = (layer == words ?
            *invert(offset) : offset) * get_transform(document, layer);
          transaction.replace_payload(layer, reference);
        }
        transaction.commit();
      }
      auto get_places = [&] (const Document& document, const NodeId& root) {
        auto places = std::vector<Rect>();
        auto frame = *invert(get_world_transform(document, root));
        for(auto name : {"Title", "Line"}) {
          auto layer = find_layer(document, root, name);
          places.push_back(*get_bounds(
            document, layer, frame * get_world_transform(document, layer)));
        }
        return places;
      };
      auto require_places = [&] (const Document& document,
          const std::vector<Rect>& expected) {
        for(auto& root : {note, framed, following}) {
          auto places = get_places(document, root);
          for(auto i = std::size_t(0); i != places.size(); ++i) {
            REQUIRE(places[i].m_x == doctest::Approx(expected[i].m_x));
            REQUIRE(places[i].m_y == doctest::Approx(expected[i].m_y));
            REQUIRE(places[i].m_width == doctest::Approx(expected[i].m_width));
            REQUIRE(
              places[i].m_height == doctest::Approx(expected[i].m_height));
          }
        }
      };
      auto before = get_places(document, note);
      require_places(document, before);
      auto title = document.get(get_words(note)).m_children.front();
      if(edit == Edit::MOVE) {
        execute(editor, title, std::make_unique<TranslateCommand>(
          std::vector{title}, Point(7, 3)));
      } else if(edit == Edit::RESIZE) {
        execute(editor, title,
          make_bounds_command(document, title, Rect(-6, -4, 60, 30)));
      } else if(edit == Edit::ROTATE) {
        execute(editor, title, make_rotate_command(std::vector{title}, 0.5,
          get_world_bounds(document, title)->get_center()));
      } else {
        execute(editor, get_words(note), std::make_unique<TranslateCommand>(
          std::vector{get_words(note)}, Point(7, 3)));
      }
      auto after = get_places(document, note);
      REQUIRE(after != before);
      require_places(document, after);
      require_round_trip(document);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      require_places(reopened, after);
      REQUIRE(editor.undo());
      require_places(document, before);
      REQUIRE(editor.redo());
      require_places(document, after);
    }
  }

  TEST_CASE("item_after_grid_spaced_in_main") {
    for(auto orientation : {Orientation::VERTICAL, Orientation::HORIZONTAL}) {
      auto is_vertical = orientation == Orientation::VERTICAL;
      CAPTURE(is_vertical);
      auto document = Document();
      auto main = NodeId();
      auto copy = NodeId();
      {
        auto editor = Editor(document);
        auto note = NodeId();
        auto list = NodeId();
        auto cell = NodeId();
        {
          auto transaction = Transaction(document);
          note = transaction.append(NodeId(), make_header("Note"), Group());
          list = transaction.append(note, make_header("List"), Group());
          transaction.append(list, make_header("Line",
            is_vertical ? make_translation(0, 40) : make_translation(60, 0)),
            make_rectangle(50, 30, make_color(0, 0, 255)));
          cell = transaction.append(list, make_header("Cell"),
            make_rectangle(50, 30, make_color(255, 0, 0)));
          transaction.commit();
        }
        execute(editor, list, std::make_unique<SetStackCommand>(
          std::vector{list}, orientation, estimate_text_bounds));
        execute(editor, cell,
          std::make_unique<RepeatGridCommand>(std::vector{cell}));
        auto grid = document.get(list).m_children.back();
        execute(editor, grid, std::make_unique<ResizeRepeatGridCommand>(
          grid, is_vertical ? Size(50, 150) : Size(250, 30)));
        auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
          std::make_unique<MakeComponentCommand>(std::vector{note})));
        main = made.get_main();
        copy = insert(editor, made.get_component(), NodeId());
        auto line = find_layer(document, copy, "Line");
        execute(editor, line, std::make_unique<TranslateCommand>(
          std::vector{line}, is_vertical ? Point(4, 0) : Point(0, 4)));
      }
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      auto get_gap = [&] (const Document& document, const NodeId& root) {
        auto line = find_layer(document, root, "Line");
        auto& items =
          document.get(document.get(line).m_parent).m_children;
        auto grid = *get_world_bounds(document, items.back());
        auto bounds = *get_world_bounds(document, line);
        return is_vertical ? bounds.get_top() - grid.get_bottom() :
          bounds.get_left() - grid.get_right();
      };
      auto gap = get_gap(reopened, copy);
      REQUIRE(gap == doctest::Approx(get_gap(reopened, main)));
      auto editor = Editor(reopened);
      auto grid = reopened.get(reopened.get(
        find_layer(reopened, main, "Line")).m_parent).m_children.back();
      auto& repetition =
        *find_rendered_node(reopened, grid)->get_group()->m_repeat_grid;
      auto spacing =
        is_vertical ? repetition.m_row_spacing : repetition.m_column_spacing;
      auto extent = *get_world_bounds(reopened, grid);
      execute(editor, grid, std::make_unique<SetRepeatGridSpacingCommand>(
        std::vector{grid}, orientation, spacing + 9));
      REQUIRE(*get_world_bounds(reopened, grid) != extent);
      REQUIRE(get_gap(reopened, main) == doctest::Approx(gap));
      REQUIRE(get_gap(reopened, copy) == doctest::Approx(gap));
      require_round_trip(reopened);
      auto again = Document();
      import_xd(XdPackage(write_xd(reopened)), again);
      REQUIRE(get_gap(again, main) == doctest::Approx(gap));
      REQUIRE(get_gap(again, copy) == doctest::Approx(gap));
      REQUIRE(editor.undo());
      REQUIRE(get_gap(reopened, copy) == doctest::Approx(gap));
    }
  }

  TEST_CASE("layer_with_another_origin_wrapped_in_main") {
    enum class Kind { FRAMED_COPY, FRAMED_MAIN, WIDER_COPY, TURNED_LINE };
    auto make_words = [] (const std::u16string& content,
        TextAlignment alignment, bool is_framed) {
      auto text = make_label(content);
      text.m_paragraph_style.m_alignment = alignment;
      if(is_framed) {
        text.m_frame = AreaFrame(Size(70, 24));
      }
      return text;
    };
    auto get_box = [] (const Document& document, const NodeId& id) {
      return *get_bounds(document, id, get_world_transform(document, id));
    };
    for(auto kind : {Kind::FRAMED_COPY, Kind::FRAMED_MAIN, Kind::WIDER_COPY,
        Kind::TURNED_LINE}) {
      for(auto alignment : {TextAlignment::LEFT, TextAlignment::CENTER,
          TextAlignment::RIGHT}) {
        auto document = Document();
        auto editor = Editor(document);
        auto note = NodeId();
        {
          auto transaction = Transaction(document);
          note = transaction.append(NodeId(), make_header("Note"), Group());
          transaction.append(note, make_header("Mat"),
            make_rectangle(260, 120, make_color(255, 255, 255)));
          if(kind == Kind::TURNED_LINE) {
            transaction.append(note,
              make_header("Item", Matrix(0, -1, 1, 0, 90, 70)),
              make_rectangle(40, 3, make_color(255, 0, 0)));
          } else {
            transaction.append(note,
              make_header("Item", make_translation(90, 40)),
              make_words(u"Fern", alignment, kind == Kind::FRAMED_MAIN));
          }
          transaction.append(note, make_header("Dot",
            make_translation(200, 60)),
            make_rectangle(12, 12, make_color(0, 0, 255)));
          transaction.commit();
        }
        auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
          std::make_unique<MakeComponentCommand>(std::vector{note})));
        auto component = made.get_component();
        note = made.get_main();
        auto alike = insert(editor, component, NodeId());
        auto copy = insert(editor, component, NodeId());
        auto item = find_layer(document, copy, "Item");
        if(kind == Kind::TURNED_LINE) {
          execute(editor, item, std::make_unique<TransformCommand>(
            std::vector{item}, make_rect_mapping(
              Rect(90, 30, 3, 40), Rect(90, 30, 3, 28)), "Resize"));
        } else {
          execute(editor, item, std::make_unique<EditTextCommand>(item,
            make_words(kind == Kind::WIDER_COPY ? u"Fern and moss" : u"Moss",
              alignment, kind == Kind::FRAMED_COPY)));
          execute(editor, item, std::make_unique<TranslateCommand>(
            std::vector{item}, Point(4, -7)));
        }
        auto get_boxes = [&] (const Document& document) {
          auto boxes = std::vector<Rect>();
          for(auto& root : {note, alike, copy}) {
            for(auto& name : {"Mat", "Item", "Dot"}) {
              boxes.push_back(
                get_box(document, find_layer(document, root, name)));
            }
          }
          return boxes;
        };
        auto require_boxes = [&] (
            const Document& document, const std::vector<Rect>& expected) {
          auto boxes = get_boxes(document);
          for(auto i = std::size_t(0); i != boxes.size(); ++i) {
            REQUIRE(boxes[i].m_x == doctest::Approx(expected[i].m_x));
            REQUIRE(boxes[i].m_y == doctest::Approx(expected[i].m_y));
            REQUIRE(boxes[i].m_width == doctest::Approx(expected[i].m_width));
            REQUIRE(
              boxes[i].m_height == doctest::Approx(expected[i].m_height));
          }
        };
        auto find_margin = [&] (const Document& document, const NodeId& root) {
          auto id = find_layer(document, root, "Item");
          auto box = get_box(document, id);
          auto grid = document.get(document.get(id).m_parent).m_parent;
          REQUIRE(find_rendered_node(document, grid)->get_group()->
            m_repeat_grid);
          auto x = box.m_x;
          if(kind != Kind::TURNED_LINE) {
            if(alignment == TextAlignment::CENTER) {
              x += box.m_width / 2;
            } else if(alignment == TextAlignment::RIGHT) {
              x += box.m_width;
            }
          }
          return Point(x, box.m_y) -
            get_world_transform(document, grid).map(Point(0, 0));
        };
        auto require_grids = [&] (const Document& document) {
          auto expected = find_margin(document, note);
          for(auto& root : {alike, copy}) {
            auto margin = find_margin(document, root);
            REQUIRE(margin.m_x == doctest::Approx(expected.m_x));
            REQUIRE(margin.m_y == doctest::Approx(expected.m_y));
          }
        };
        auto expected = get_boxes(document);
        auto edited = find_layer(document, note, "Item");
        execute(editor, edited,
          std::make_unique<RepeatGridCommand>(std::vector{edited}));
        require_boxes(document, expected);
        require_grids(document);
        require_round_trip(document);
        auto reopened = Document();
        import_xd(XdPackage(write_xd(document)), reopened);
        require_boxes(reopened, expected);
        require_grids(reopened);
        REQUIRE(editor.undo());
        require_boxes(document, expected);
        REQUIRE(
          document.get(find_layer(document, copy, "Item")).m_parent == copy);
        REQUIRE(editor.redo());
        require_boxes(document, expected);
        require_grids(document);
        if(kind == Kind::TURNED_LINE) {
          break;
        }
      }
    }
  }

  TEST_CASE("layer_in_copy_with_another_frame_wrapped_in_main") {
    enum class Kind { TURNED_LINE, AREA_TEXT, EMPTY_TEXT };
    for(auto is_restored : {false, true}) {
      for(auto kind : {Kind::TURNED_LINE, Kind::AREA_TEXT, Kind::EMPTY_TEXT}) {
        auto document = Document();
        auto editor = Editor(document);
        auto note = NodeId();
        {
          auto transaction = Transaction(document);
          note = transaction.append(NodeId(), make_header("Note"), Group());
          auto padded = Group();
          padded.m_padding = Padding(Margins(6, 6, 6, 6), true, true);
          auto core = transaction.append(
            note, make_header("Core", make_translation(-12, 0)), padded);
          transaction.append(core,
            make_header("Plate", make_translation(12, 0)),
            make_rectangle(92, 72, make_color(255, 255, 255)));
          transaction.append(core, make_header("Tag", make_translation(18, 6)),
            make_rectangle(80, 60, make_color(0, 255, 0)));
          if(kind == Kind::TURNED_LINE) {
            transaction.append(core,
              make_header("Item", Matrix(0, -1, 1, 0, 40, 50)),
              make_rectangle(40, 3, make_color(255, 0, 0)));
          } else {
            transaction.append(core,
              make_header("Item", make_translation(40, 26)),
              make_label(u"Fern"));
          }
          transaction.commit();
        }
        auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
          std::make_unique<MakeComponentCommand>(std::vector{note})));
        auto component = made.get_component();
        note = made.get_main();
        auto alike = insert(editor, component, NodeId());
        auto copy = insert(editor, component, NodeId());
        auto item = find_layer(document, copy, "Item");
        if(kind == Kind::TURNED_LINE) {
          auto box = *get_bounds(
            document, item, get_world_transform(document, item));
          execute(editor, item, std::make_unique<TransformCommand>(
            std::vector{item}, make_rect_mapping(
              box, Rect(box.m_x, box.m_y, 3, 28)), "Resize"));
        } else {
          auto text = make_label(u"Moss");
          if(kind == Kind::EMPTY_TEXT) {
            text.m_content = Shared(std::u16string());
            text.m_runs.clear();
          }
          text.m_frame = AreaFrame(Size(40, 24));
          execute(editor, item, std::make_unique<EditTextCommand>(item, text));
          if(kind == Kind::AREA_TEXT) {
            execute(editor, item, std::make_unique<TranslateCommand>(
              std::vector{item}, Point(4, -7)));
          }
        }
        {
          auto transaction = Transaction(document);
          auto core = find_layer(document, copy, "Core");
          auto shift = [&] (const NodeId& id, double x) {
            materialize_reference(document, transaction, id);
            auto header = document.get(id).m_header;
            header.m_transform = make_translation(x, 0) * header.m_transform;
            transaction.replace_header(header);
          };
          shift(core, 12);
          for(auto& id : std::vector(document.get(core).m_children)) {
            shift(id, -12);
          }
          transaction.commit();
        }
        if(is_restored) {
          execute(editor, note,
            std::make_unique<DeleteCommand>(std::vector{note}));
          note = static_cast<const RestoreMainComponentCommand&>(
            *editor.execute(std::make_unique<RestoreMainComponentCommand>(
              component, Matrix()))).get_main();
        }
        auto master =
          document.get_resources().m_components.at(component).m_master;
        auto get_corners = [&] (const Document& document) {
          auto corners = std::vector<Point>();
          for(auto& root : {note, master, alike, copy}) {
            for(auto& name : {"Plate", "Tag", "Item"}) {
              auto id = find_layer(document, root, name);
              auto transform = get_world_transform(document, id);
              auto bounds = get_bounds(document, id, transform);
              if(bounds) {
                corners.push_back(Point(bounds->m_x, bounds->m_y));
                corners.push_back(Point(bounds->m_x + bounds->m_width,
                  bounds->m_y + bounds->m_height));
              } else {
                corners.push_back(transform.map(Point(0, 0)));
              }
            }
          }
          return corners;
        };
        auto expected = get_corners(document);
        auto require_corners = [&] (const Document& document) {
          auto corners = get_corners(document);
          REQUIRE(corners.size() == expected.size());
          for(auto i = std::size_t(0); i != corners.size(); ++i) {
            REQUIRE(corners[i].m_x == doctest::Approx(expected[i].m_x));
            REQUIRE(corners[i].m_y == doctest::Approx(expected[i].m_y));
          }
        };
        auto require_grids = [&] (const Document& document) {
          for(auto& root : {note, master, alike, copy}) {
            auto id = find_layer(document, root, "Item");
            auto grid = document.get(document.get(id).m_parent).m_parent;
            REQUIRE(find_rendered_node(document, grid)->get_group()->
              m_repeat_grid);
            auto transform = get_world_transform(document, id);
            auto corner = transform.map(Point(0, 0));
            if(auto bounds = get_bounds(document, id, transform)) {
              corner = Point(bounds->m_x, bounds->m_y);
            }
            auto origin =
              get_world_transform(document, grid).map(Point(0, 0));
            REQUIRE(origin.m_x == doctest::Approx(corner.m_x));
            REQUIRE(origin.m_y == doctest::Approx(corner.m_y));
          }
        };
        auto edited = find_layer(document, note, "Item");
        execute(editor, edited,
          std::make_unique<RepeatGridCommand>(std::vector{edited}));
        require_corners(document);
        require_grids(document);
        require_round_trip(document);
        auto reopened = Document();
        import_xd(XdPackage(write_xd(document)), reopened);
        require_corners(reopened);
        require_grids(reopened);
        REQUIRE(editor.undo());
        require_corners(document);
        REQUIRE(editor.redo());
        require_corners(document);
        require_grids(document);
      }
    }
  }

  TEST_CASE("repeat_grid_cell_wrapped") {
    enum class Place { CANVAS, MAIN, COPY };
    using Boxes = std::map<NodeId, Rect>;
    for(auto place : {Place::CANVAS, Place::MAIN, Place::COPY}) {
      for(auto is_grid : {true, false}) {
        for(auto index : {std::size_t(0), std::size_t(2)}) {
          auto document = Document();
          auto editor = Editor(document);
          auto card = NodeId();
          {
            auto transaction = Transaction(document);
            card = transaction.append(NodeId(), make_header("Card"), Group());
            transaction.append(card,
              make_header("Plate", make_translation(30, 20)),
              make_rectangle(70, 24, make_color(255, 0, 0)));
            transaction.append(card,
              make_header("Dot", make_translation(40, 28)),
              make_rectangle(8, 8, make_color(0, 0, 255)));
            transaction.commit();
          }
          auto grid =
            static_cast<const RepeatGridCommand&>(*wrap(editor, card,
              std::make_unique<RepeatGridCommand>(std::vector{card}))).
                get_grid();
          editor.execute(
            std::make_unique<ResizeRepeatGridCommand>(grid, Size(70, 112)));
          auto roots = std::vector{grid};
          if(place != Place::CANVAS) {
            auto board = static_cast<const GroupCommand&>(*wrap(editor, grid,
              std::make_unique<GroupCommand>(std::vector{grid}))).get_group();
            auto& made =
              static_cast<const MakeComponentCommand&>(*editor.execute(
                std::make_unique<MakeComponentCommand>(std::vector{board})));
            auto component = made.get_component();
            roots = std::vector{
              made.get_main(), insert(editor, component, NodeId())};
          }
          auto find_grid = [&] (const Document& document) {
            if(place == Place::CANVAS) {
              return roots.front();
            }
            return document.get(roots[place == Place::COPY ? 1 : 0]).
              m_children.front();
          };
          auto get_boxes = [&] (const Document& document) {
            auto boxes = Boxes();
            auto pending = roots;
            while(!pending.empty()) {
              auto id = pending.back();
              pending.pop_back();
              auto& children = document.get(id).m_children;
              pending.insert(
                pending.end(), children.begin(), children.end());
              if(find_rendered_node(document, id)->get_shape()) {
                boxes.emplace(id, *get_bounds(
                  document, id, get_world_transform(document, id)));
              }
            }
            return boxes;
          };
          auto require_boxes = [&] (
              const Document& document, const Boxes& expected) {
            auto boxes = get_boxes(document);
            for(auto& [id, box] : expected) {
              REQUIRE(boxes.contains(id));
              REQUIRE(boxes.at(id).m_x == doctest::Approx(box.m_x));
              REQUIRE(boxes.at(id).m_y == doctest::Approx(box.m_y));
              REQUIRE(boxes.at(id).m_width == doctest::Approx(box.m_width));
              REQUIRE(boxes.at(id).m_height == doctest::Approx(box.m_height));
            }
          };
          auto cells = document.get(find_grid(document)).m_children;
          REQUIRE(cells.size() == 3);
          auto expected = get_boxes(document);
          auto wrapper = NodeId();
          editor.get_selection().select(cells[index]);
          if(is_grid) {
            wrapper = static_cast<const RepeatGridCommand&>(*editor.merge(
              std::make_unique<RepeatGridCommand>(
                std::vector{cells[index]}))).get_grid();
          } else {
            wrapper = static_cast<const GroupCommand&>(*editor.merge(
              std::make_unique<GroupCommand>(
                std::vector{cells[index]}))).get_group();
          }
          REQUIRE(
            document.get(find_grid(document)).m_children[index] == wrapper);
          require_boxes(document, expected);
          require_round_trip(document);
          auto reopened = Document();
          import_xd(XdPackage(write_xd(document)), reopened);
          require_boxes(reopened, expected);
          REQUIRE(editor.undo());
          require_boxes(document, expected);
          REQUIRE(editor.redo());
          require_boxes(document, expected);
          if(is_grid) {
            editor.execute(
              std::make_unique<UngroupGridCommand>(std::vector{wrapper}));
          } else {
            editor.execute(
              std::make_unique<UngroupCommand>(std::vector{wrapper}));
          }
          require_boxes(document, expected);
          editor.execute(std::make_unique<ResizeRepeatGridCommand>(
            find_grid(document), Size(70, 156)));
          REQUIRE(document.get(find_grid(document)).m_children.size() == 4);
          require_boxes(document, expected);
        }
      }
    }
  }

  TEST_CASE("grid_in_repeat_grid_cell_resized") {
    auto document = Document();
    auto editor = Editor(document);
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(NodeId(), make_header("Card"), Group());
      transaction.append(card,
        make_header("Plate", make_translation(300, 200)),
        make_rectangle(70, 24, make_color(255, 0, 0)));
      transaction.commit();
    }
    auto grid = static_cast<const RepeatGridCommand&>(*wrap(editor, card,
      std::make_unique<RepeatGridCommand>(std::vector{card}))).get_grid();
    editor.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(70, 112)));
    auto board = static_cast<const GroupCommand&>(*wrap(editor, grid,
      std::make_unique<GroupCommand>(std::vector{grid}))).get_group();
    auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{board})));
    auto component = made.get_component();
    auto roots = std::vector{
      made.get_main(), insert(editor, component, NodeId())};
    auto get_cells = [&] (const Document& document, const NodeId& root) {
      return document.get(document.get(root).m_children.front()).m_children;
    };
    auto get_boxes = [&] (const Document& document) {
      auto boxes = std::vector<Rect>();
      for(auto& root : roots) {
        auto cells = get_cells(document, root);
        REQUIRE(cells.size() == 3);
        for(auto i = std::size_t(1); i != cells.size(); ++i) {
          REQUIRE(document.get(cells[i]).m_children.size() == 1);
          boxes.push_back(*get_bounds(
            document, cells[i], get_world_transform(document, cells[i])));
        }
      }
      return boxes;
    };
    auto expected = get_boxes(document);
    auto wrapped = get_cells(document, roots.front()).front();
    editor.get_selection().select(wrapped);
    auto inner = static_cast<const RepeatGridCommand&>(*get_edited_command(
      wrap(editor, wrapped,
        std::make_unique<RepeatGridCommand>(
        std::vector{wrapped})))).get_grid();
    REQUIRE(get_boxes(document) == expected);
    editor.execute(
      std::make_unique<ResizeRepeatGridCommand>(inner, Size(250, 24)));
    auto require_resized = [&] (const Document& document) {
      REQUIRE(get_boxes(document) == expected);
      for(auto& root : roots) {
        auto cell = get_cells(document, root).front();
        REQUIRE(document.get(cell).m_children.size() == 3);
      }
    };
    require_resized(document);
    require_round_trip(document);
    REQUIRE(editor.undo());
    REQUIRE(get_boxes(document) == expected);
    REQUIRE(editor.redo());
    require_resized(document);
  }

  TEST_CASE("moved_grid_in_resized_copy_follows_main_structure") {
    auto document = Document();
    auto editor = Editor(document);
    auto panel = NodeId();
    auto face = NodeId();
    {
      auto transaction = Transaction(document);
      panel = transaction.append(NodeId(), make_header("Panel"), Group());
      transaction.append(panel, make_header("Plate"),
        make_rectangle(240, 90, make_color(200, 200, 200)));
      face = transaction.append(panel,
        make_header("Face", make_translation(20, 8)),
        make_rectangle(11, 12, make_color(255, 0, 0)));
      transaction.commit();
    }
    execute(editor, face,
      std::make_unique<RepeatGridCommand>(std::vector{face}));
    auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{panel})));
    auto component = made.get_component();
    auto main = made.get_main();
    auto plain = insert(editor, component, NodeId());
    auto moved = insert(editor, component, NodeId());
    auto sized = insert(editor, component, NodeId());
    auto spaced = insert(editor, component, NodeId());
    auto find_grid = [] (const Document& document, const NodeId& root) {
      auto id = find_layer(document, root, "Face");
      while(!find_rendered_node(document, id)->get_group() ||
          !find_rendered_node(document, id)->get_group()->m_repeat_grid) {
        id = document.get(id).m_parent;
      }
      return id;
    };
    auto get_grid = [&] (const Document& document, const NodeId& root) {
      return *find_rendered_node(document, find_grid(document, root))->
        get_group()->m_repeat_grid;
    };
    auto get_corner = [&] (const Document& document, const NodeId& root) {
      return get_world_transform(
        document, find_grid(document, root)).map(Point(0, 0));
    };
    auto resize = [&] (const NodeId& root, double width, double target) {
      execute(editor, root, std::make_unique<TransformCommand>(
        std::vector{root}, make_rect_mapping(
          Rect(0, 0, width, 90), Rect(0, 0, target, 90)), "Resize",
        TransformMode::RESIZE, ResizeRule::RESPONSIVE, estimate_text_bounds));
    };
    for(auto& root : {plain, moved, sized, spaced}) {
      resize(root, 240, 200);
    }
    REQUIRE(get_grid(document, plain) == get_grid(document, main));
    for(auto& root : {moved, sized, spaced}) {
      auto grid = find_grid(document, root);
      execute(editor, grid, std::make_unique<TranslateCommand>(
        std::vector{grid}, Point(30, 15)));
    }
    auto grid = find_grid(document, sized);
    execute(editor, grid,
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(11, 44)));
    grid = find_grid(document, spaced);
    execute(editor, grid, std::make_unique<SetRepeatGridSpacingCommand>(
      std::vector{grid}, Orientation::HORIZONTAL, 7));
    auto corner = get_corner(document, moved);
    auto single = get_grid(document, main);
    auto sized_grid = get_grid(document, sized);
    auto spaced_grid = get_grid(document, spaced);
    REQUIRE(sized_grid.m_row_count == 2);
    REQUIRE(spaced_grid.m_column_spacing == 7);
    auto require_grids = [&] (
        const Document& document, const RepeatGrid& expected) {
      REQUIRE(get_grid(document, main) == expected);
      REQUIRE(get_grid(document, plain) == expected);
      REQUIRE(get_grid(document, moved) == expected);
      REQUIRE(get_corner(document, moved) == corner);
      auto& cells = document.get(find_grid(document, moved)).m_children;
      REQUIRE(std::ssize(cells) == expected.m_column_count);
      for(auto i = std::size_t(0); i != cells.size(); ++i) {
        auto box = *get_bounds(
          document, cells[i], get_world_transform(document, cells[i]));
        REQUIRE(box.m_x == doctest::Approx(corner.m_x + 31 * i));
        REQUIRE(box.m_y == doctest::Approx(corner.m_y));
      }
      auto widened = expected;
      widened.m_row_count = sized_grid.m_row_count;
      widened.m_size.m_height = sized_grid.m_size.m_height;
      REQUIRE(get_grid(document, sized) == widened);
      REQUIRE(std::ssize(document.get(find_grid(document, sized)).m_children) ==
        expected.m_column_count * sized_grid.m_row_count);
      REQUIRE(get_corner(document, sized) == corner);
      REQUIRE(get_grid(document, spaced) == spaced_grid);
      REQUIRE(get_corner(document, spaced) == corner);
    };
    require_grids(document, single);
    auto opened = Document();
    import_xd(XdPackage(write_xd(document)), opened);
    auto& properties =
      get_instance_role(opened.get(moved))->m_overrides.m_properties;
    REQUIRE(properties.size() == 1);
    REQUIRE(properties.at(find_grid(opened, moved)) ==
      std::vector<std::string>{"transform"});
    grid = find_grid(opened, main);
    auto opened_editor = Editor(opened);
    execute(opened_editor, grid,
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(42, 12)));
    REQUIRE(get_grid(opened, main).m_column_count == 2);
    require_grids(opened, get_grid(opened, main));
    grid = find_grid(document, main);
    execute(editor, grid,
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(42, 12)));
    auto pair = get_grid(document, main);
    REQUIRE(pair.m_column_count == 2);
    require_grids(document, pair);
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    require_grids(reopened, pair);
    REQUIRE(editor.undo());
    require_grids(document, single);
    REQUIRE(editor.redo());
    require_grids(document, pair);
    resize(plain, 200, 220);
    resize(moved, 200, 220);
    REQUIRE(get_grid(document, moved) == get_grid(document, plain));
  }

  TEST_CASE("group_with_other_content_in_copy_wrapped_in_main") {
    for(auto is_frame_moved : {false, true}) {
      CAPTURE(is_frame_moved);
      auto document = Document();
      auto editor = Editor(document);
      auto note = NodeId();
      {
        auto transaction = Transaction(document);
        note = transaction.append(NodeId(), make_header("Note"), Group());
        transaction.append(note, make_header("Plate"),
          make_rectangle(120, 80, make_color(255, 255, 255)));
        auto badge = transaction.append(
          note, make_header("Badge", make_translation(20, 10)), Group());
        transaction.append(badge, make_header("Face"),
          make_rectangle(18, 14, make_color(255, 0, 0)));
        transaction.append(badge, make_header("Pin", make_translation(5, 4)),
          make_rectangle(4, 4, make_color(0, 0, 0)));
        transaction.commit();
      }
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{note})));
      auto component = made.get_component();
      note = made.get_main();
      auto alike = insert(editor, component, NodeId());
      auto copy = insert(editor, component, NodeId());
      auto extended = insert(editor, component, NodeId());
      editor.execute(std::make_unique<InsertNodeCommand>(
        "Rectangle", find_layer(document, extended, "Badge"),
        make_header("Mark", make_translation(-9, -6)),
        make_rectangle(40, 30, make_color(0, 0, 255))));
      auto reduced = insert(editor, component, NodeId());
      auto removed = find_layer(document, reduced, "Face");
      execute(editor, removed,
        std::make_unique<DeleteCommand>(std::vector{removed}));
      auto roots = std::vector{note, alike, copy, extended, reduced};
      auto content = std::vector{
        find_layer(document, copy, "Face"), find_layer(document, copy, "Pin")};
      if(is_frame_moved) {
        auto transaction = Transaction(document);
        auto shift = [&] (const NodeId& id, double x) {
          materialize_reference(document, transaction, id);
          auto header = document.get(id).m_header;
          header.m_transform = make_translation(x, 0) * header.m_transform;
          transaction.replace_header(header);
        };
        shift(find_layer(document, copy, "Badge"), -30);
        for(auto& id : content) {
          shift(id, 30);
        }
        transaction.commit();
      } else {
        editor.get_selection().select(content);
        editor.execute(
          std::make_unique<TranslateCommand>(content, Point(30, 9)));
      }
      auto get_box = [] (const Document& document, const NodeId& id) {
        auto bounds =
          get_bounds(document, id, get_world_transform(document, id));
        REQUIRE(bounds);
        return *bounds;
      };
      auto get_boxes = [&] (const Document& document) {
        auto boxes = std::vector<Rect>();
        for(auto& root : roots) {
          for(auto& name : {"Face", "Pin", "Plate", "Mark"}) {
            if(auto id = find_layer(document, root, name); !id.is_nil()) {
              boxes.push_back(get_box(document, id));
            }
          }
        }
        return boxes;
      };
      auto expected = get_boxes(document);
      auto pins = std::vector<Rect>();
      for(auto& root : roots) {
        pins.push_back(get_box(document, find_layer(document, root, "Pin")));
      }
      auto require_boxes = [&] (const Document& document) {
        auto boxes = get_boxes(document);
        REQUIRE(boxes.size() == expected.size());
        for(auto i = std::size_t(0); i != boxes.size(); ++i) {
          CAPTURE(i);
          REQUIRE(boxes[i].m_x == doctest::Approx(expected[i].m_x));
          REQUIRE(boxes[i].m_y == doctest::Approx(expected[i].m_y));
          REQUIRE(boxes[i].m_width == doctest::Approx(expected[i].m_width));
          REQUIRE(boxes[i].m_height == doctest::Approx(expected[i].m_height));
        }
      };
      auto require_grids = [&] (const Document& document) {
        for(auto& root : roots) {
          auto grid = find_layer(document, root, "Badge");
          auto group = find_rendered_node(document, grid)->get_group();
          REQUIRE(group->m_repeat_grid);
          auto corner =
            get_world_transform(document, grid).map(Point(0, 0));
          auto box = get_box(document, find_layer(document, root, "Pin"));
          REQUIRE(corner.m_x == doctest::Approx(box.m_x - 5));
          REQUIRE(corner.m_y == doctest::Approx(box.m_y - 4));
          REQUIRE(group->m_repeat_grid->m_size == Size(18, 14));
        }
      };
      auto badge = find_layer(document, note, "Badge");
      auto grid = static_cast<const RepeatGridCommand&>(*wrap(editor, badge,
        std::make_unique<RepeatGridCommand>(std::vector{badge}))).get_grid();
      require_boxes(document);
      require_grids(document);
      require_round_trip(document);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      require_boxes(reopened);
      require_grids(reopened);
      REQUIRE(editor.undo());
      require_boxes(document);
      REQUIRE(editor.redo());
      require_boxes(document);
      require_grids(document);
      execute(editor, grid,
        std::make_unique<ResizeRepeatGridCommand>(grid, Size(56, 14)));
      for(auto& root : roots) {
        auto& cells = document.get(
          find_layer(document, root, "Badge")).m_children;
        REQUIRE(cells.size() == 2);
        auto first = get_box(document, find_layer(document, cells[0], "Pin"));
        auto second = get_box(document, find_layer(document, cells[1], "Pin"));
        auto& pin = pins[&root - roots.data()];
        REQUIRE(first.m_x == doctest::Approx(pin.m_x));
        REQUIRE(first.m_y == doctest::Approx(pin.m_y));
        REQUIRE(second.m_x == doctest::Approx(pin.m_x + 38));
        REQUIRE(second.m_y == doctest::Approx(pin.m_y));
      }
    }
  }

  TEST_CASE("own_place_kept_by_grouped_layer_in_wider_copy") {
    auto get_box = [] (const Document& document, const NodeId& id) {
      return *get_bounds(document, id, get_world_transform(document, id));
    };
    auto document = Document();
    auto editor = Editor(document);
    auto panel = NodeId();
    {
      auto transaction = Transaction(document);
      panel = transaction.append(NodeId(), make_header("Panel"), Group());
      transaction.append(panel, make_header("Plate"),
        make_rectangle(40, 40, make_color(200, 200, 200)));
      transaction.append(panel, make_header("Dot", make_translation(15, 14)),
        make_rectangle(10, 12, make_color(255, 0, 0)));
      transaction.append(panel, make_header("Edge", make_translation(39, 0)),
        make_rectangle(1, 40, make_color(0, 0, 0)));
      transaction.commit();
    }
    auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{panel})));
    auto component = made.get_component();
    auto main = made.get_main();
    auto wide = insert(editor, component, NodeId());
    auto moved = insert(editor, component, NodeId());
    for(auto& root : {wide, moved}) {
      execute(editor, root, std::make_unique<TransformCommand>(
        std::vector{root}, make_rect_mapping(
          Rect(0, 0, 40, 40), Rect(0, 0, 340, 60)), "Resize",
        TransformMode::RESIZE, ResizeRule::RESPONSIVE, estimate_text_bounds));
    }
    auto dot = find_layer(document, moved, "Dot");
    execute(editor, dot, std::make_unique<TranslateCommand>(
      std::vector{dot}, Point(-30, 5)));
    auto get_boxes = [&] (const Document& document) {
      auto boxes = std::vector<Rect>();
      for(auto& root : {main, wide, moved}) {
        for(auto& name : {"Plate", "Dot", "Edge"}) {
          boxes.push_back(get_box(document, find_layer(document, root, name)));
        }
      }
      return boxes;
    };
    auto require_boxes = [&] (
        const Document& document, const std::vector<Rect>& expected) {
      auto boxes = get_boxes(document);
      for(auto i = std::size_t(0); i != boxes.size(); ++i) {
        CAPTURE(i);
        REQUIRE(boxes[i].m_x == doctest::Approx(expected[i].m_x));
        REQUIRE(boxes[i].m_y == doctest::Approx(expected[i].m_y));
        REQUIRE(boxes[i].m_width == doctest::Approx(expected[i].m_width));
        REQUIRE(boxes[i].m_height == doctest::Approx(expected[i].m_height));
      }
    };
    auto expected = get_boxes(document);
    auto edited = find_layer(document, main, "Dot");
    execute(editor, edited,
      std::make_unique<GroupCommand>(std::vector{edited}));
    REQUIRE(document.get(find_layer(document, moved, "Dot")).m_parent !=
      moved);
    require_boxes(document, expected);
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    require_boxes(reopened, expected);
    REQUIRE(editor.undo());
    require_boxes(document, expected);
    REQUIRE(document.get(find_layer(document, moved, "Dot")).m_parent ==
      moved);
    REQUIRE(editor.redo());
    require_boxes(document, expected);
  }

  TEST_CASE("own_place_handed_to_grid_in_narrower_copy") {
    for(auto is_grouped : {true, false}) {
      CAPTURE(is_grouped);
      auto get_box = [] (const Document& document, const NodeId& id) {
        return *get_bounds(document, id, get_world_transform(document, id));
      };
      auto find_knob = [&] (const Document& document, const NodeId& root) {
        auto face = find_layer(document, root, "Face");
        return is_grouped ? document.get(face).m_parent : face;
      };
      auto document = Document();
      auto editor = Editor(document);
      auto panel = NodeId();
      auto row = NodeId();
      {
        auto transaction = Transaction(document);
        panel = transaction.append(NodeId(), make_header("Panel"), Group());
        transaction.append(panel, make_header("Plate"),
          make_rectangle(186, 42, make_color(200, 200, 200)));
        row = transaction.append(
          panel, make_header("Row", make_translation(8, 8)), Group());
        auto field = transaction.append(row, make_header("Field"), Group());
        transaction.append(field, make_header("Mat"),
          make_rectangle(120, 26, make_color(255, 255, 255)));
        transaction.append(field, make_header("Dot", make_translation(6, 9)),
          make_rectangle(8, 8, make_color(0, 0, 255)));
        auto place = make_translation(50, 7);
        if(is_grouped) {
          field = transaction.append(
            field, make_header("Knob", place), Group());
          place = Matrix();
        }
        transaction.append(field, make_header("Face", place),
          make_rectangle(11, 12, make_color(255, 0, 0)));
        if(is_grouped) {
          transaction.append(field, make_header("Pin", make_translation(2, 2)),
            make_rectangle(4, 4, make_color(0, 0, 0)));
        }
        transaction.append(row, make_header("Next", make_translation(130, 0)),
          make_rectangle(40, 26, make_color(0, 255, 0)));
        transaction.commit();
      }
      execute(editor, row, std::make_unique<SetStackCommand>(
        std::vector{row}, Orientation::HORIZONTAL, estimate_text_bounds));
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{panel})));
      auto component = made.get_component();
      auto main = made.get_main();
      auto alike = insert(editor, component, NodeId());
      auto resized = insert(editor, component, NodeId());
      auto narrow = insert(editor, component, NodeId());
      for(auto& root : {resized, narrow}) {
        execute(editor, root, std::make_unique<TransformCommand>(
          std::vector{root}, make_rect_mapping(
            Rect(0, 0, 186, 42), Rect(0, 0, 143, 42)), "Resize",
          TransformMode::RESIZE, ResizeRule::RESPONSIVE, estimate_text_bounds));
      }
      auto mat = find_layer(document, narrow, "Mat");
      execute(editor, mat, std::make_unique<TransformCommand>(std::vector{mat},
        make_rect_mapping(get_box(document, mat), Rect(8, 8, 77, 26)),
        "Resize"));
      auto knob = find_knob(document, narrow);
      execute(editor, knob, std::make_unique<TranslateCommand>(
        std::vector{knob}, Point(69 - get_box(document, knob).m_x, 0)));
      auto get_boxes = [&] (const Document& document, const NodeId& root) {
        auto boxes = std::vector<Rect>();
        for(auto& name : {"Mat", "Dot", "Face", "Next", "Field"}) {
          boxes.push_back(get_box(document, find_layer(document, root, name)));
        }
        boxes.push_back(get_box(document, root));
        return boxes;
      };
      auto roots = std::vector{main, alike, resized, narrow};
      auto get_all = [&] (const Document& document) {
        auto boxes = std::vector<Rect>();
        for(auto& root : roots) {
          auto part = get_boxes(document, root);
          boxes.insert(boxes.end(), part.begin(), part.end());
        }
        return boxes;
      };
      auto require_boxes = [] (
          const std::vector<Rect>& boxes, const std::vector<Rect>& expected) {
        REQUIRE(boxes.size() == expected.size());
        for(auto i = std::size_t(0); i != boxes.size(); ++i) {
          CAPTURE(i);
          REQUIRE(boxes[i].m_x == doctest::Approx(expected[i].m_x));
          REQUIRE(boxes[i].m_y == doctest::Approx(expected[i].m_y));
          REQUIRE(boxes[i].m_width == doctest::Approx(expected[i].m_width));
          REQUIRE(boxes[i].m_height == doctest::Approx(expected[i].m_height));
        }
      };
      auto find_grid = [&] (const Document& document, const NodeId& root) {
        auto field = find_layer(document, root, "Field");
        auto id = find_knob(document, root);
        while(document.get(id).m_parent != field) {
          id = document.get(id).m_parent;
        }
        return id;
      };
      auto has_own_place = [&] (const Document& document, const NodeId& id) {
        auto& properties =
          get_instance_role(document.get(narrow))->m_overrides.m_properties;
        auto names = properties.find(id);
        return names != properties.end() &&
          std::ranges::contains(names->second, "transform");
      };
      auto require_grids = [&] (const Document& document) {
        for(auto& root : roots) {
          auto corner = get_world_transform(
            document, find_grid(document, root)).map(Point(0, 0));
          auto box = get_box(document, find_layer(document, root, "Face"));
          REQUIRE(corner.m_x == doctest::Approx(box.m_x));
          REQUIRE(corner.m_y == doctest::Approx(box.m_y));
        }
        REQUIRE(has_own_place(document, find_grid(document, narrow)));
        REQUIRE(!has_own_place(document, find_knob(document, narrow)));
      };
      auto expected = get_all(document);
      REQUIRE(has_own_place(document, find_knob(document, narrow)));
      auto count = editor.get_history().get_undo_count();
      auto edited = find_knob(document, main);
      execute(editor, edited,
        std::make_unique<RepeatGridCommand>(std::vector{edited}));
      require_boxes(get_all(document), expected);
      require_grids(document);
      require_round_trip(document);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      require_boxes(get_all(reopened), expected);
      require_grids(reopened);
      REQUIRE(editor.undo());
      require_boxes(get_all(document), expected);
      REQUIRE(has_own_place(document, find_knob(document, narrow)));
      REQUIRE(editor.redo());
      require_boxes(get_all(document), expected);
      require_grids(document);
      auto grid = find_grid(document, main);
      execute(editor, grid,
        std::make_unique<ResizeRepeatGridCommand>(grid, Size(42, 12)));
      for(auto& root : roots) {
        auto id = find_grid(document, root);
        auto corner = get_world_transform(document, id).map(Point(0, 0));
        auto offset = &root - roots.data();
        REQUIRE(corner.m_x == doctest::Approx(expected[6 * offset + 2].m_x));
        REQUIRE(get_box(document, id).m_width == doctest::Approx(42));
        REQUIRE(get_box(document, id).m_height == doctest::Approx(12));
        auto& cells = document.get(id).m_children;
        REQUIRE(cells.size() == 2);
        for(auto i = std::size_t(0); i != cells.size(); ++i) {
          auto box = get_box(document, cells[i]);
          REQUIRE(box.m_x == doctest::Approx(corner.m_x + 31 * i));
          REQUIRE(box.m_y == doctest::Approx(corner.m_y));
        }
      }
      REQUIRE(editor.undo());
      require_boxes(get_all(document), expected);
      execute(editor, grid,
        std::make_unique<DeleteCommand>(std::vector{grid}, true));
      REQUIRE(find_layer(document, narrow, "Face").is_nil());
      REQUIRE(editor.undo());
      require_boxes(get_all(document), expected);
      require_grids(document);
      auto dot = find_layer(document, main, "Dot");
      execute(editor, dot, std::make_unique<TranslateCommand>(
        std::vector{dot}, Point(0, 2)));
      for(auto& root : roots) {
        auto offset = &root - roots.data();
        REQUIRE(get_boxes(document, root)[2] == expected[6 * offset + 2]);
        REQUIRE(get_boxes(document, root)[3] == expected[6 * offset + 3]);
      }
      REQUIRE(editor.undo());
      execute(editor, grid,
        std::make_unique<UngroupGridCommand>(std::vector{grid}));
      require_boxes(get_all(document), expected);
      REQUIRE(has_own_place(document, find_knob(document, narrow)));
      REQUIRE(editor.undo());
      require_boxes(get_all(document), expected);
      require_grids(document);
      auto moved = find_grid(document, narrow);
      execute(editor, moved, std::make_unique<TranslateCommand>(
        std::vector{moved}, Point(5, 3)));
      auto shifted = get_all(document);
      REQUIRE(shifted[20] == Rect(74, 18, 11, 12));
      execute(editor, grid,
        std::make_unique<UngroupGridCommand>(std::vector{grid}));
      require_boxes(get_all(document), shifted);
      REQUIRE(editor.undo());
      REQUIRE(editor.undo());
      execute(editor, narrow,
        std::make_unique<ResetOverridesCommand>(std::vector{narrow}));
      require_boxes(get_boxes(document, narrow), get_boxes(document, main));
      REQUIRE(!has_own_place(document, find_grid(document, narrow)));
      while(editor.get_history().get_undo_count() > count) {
        REQUIRE(editor.undo());
      }
      require_boxes(get_all(document), expected);
      auto scroll = static_cast<const ScrollGroupCommand&>(*wrap(editor, edited,
        std::make_unique<ScrollGroupCommand>(
          std::vector{edited}, ScrollDirection::VERTICAL))).get_group();
      require_boxes(get_all(document), expected);
      REQUIRE(has_own_place(document, find_grid(document, narrow)));
      REQUIRE(!has_own_place(document, find_knob(document, narrow)));
      execute(editor, dot, std::make_unique<TranslateCommand>(
        std::vector{dot}, Point(0, 2)));
      REQUIRE(get_boxes(document, narrow)[2] == expected[20]);
      REQUIRE(editor.undo());
      execute(editor, scroll,
        std::make_unique<UngroupCommand>(std::vector{scroll}));
      require_boxes(get_all(document), expected);
      REQUIRE(has_own_place(document, find_knob(document, narrow)));
      REQUIRE(editor.undo());
      REQUIRE(editor.undo());
      require_boxes(get_all(document), expected);
    }
  }

  TEST_CASE("own_layout_kept_by_grid_in_resized_copy") {
    for(auto kind : {"label", "bar", "pinned", "line"}) {
      CAPTURE(std::string(kind));
      auto is_label = kind == std::string_view("label");
      auto is_bar = kind == std::string_view("bar");
      auto is_pinned = kind == std::string_view("pinned");
      auto document = Document();
      auto editor = Editor(document);
      auto strip = NodeId();
      {
        auto transaction = Transaction(document);
        strip = transaction.append(NodeId(), make_header("Strip"), Group());
        transaction.append(strip, make_header("Plate"),
          make_rectangle(120, 26, make_color(255, 255, 255)));
        auto header = make_header("Mark", make_translation(8, 6));
        if(is_label) {
          auto text = make_label(u"Quantity");
          text.m_frame = AreaFrame(Size(44, 14));
          transaction.append(strip, std::move(header), std::move(text));
        } else if(is_bar) {
          header.m_constraints.m_is_custom = true;
          header.m_constraints.m_left = true;
          header.m_constraints.m_right = true;
          transaction.append(strip, std::move(header),
            make_rectangle(100, 14, make_color(255, 0, 0)));
        } else if(is_pinned) {
          header.m_constraints.m_is_custom = true;
          header.m_constraints.m_left = true;
          header.m_constraints.m_width = true;
          header.m_constraints.m_height = true;
          auto mark = transaction.append(strip, std::move(header), Group());
          transaction.append(mark, make_header("Face"),
            make_rectangle(35, 14, make_color(255, 0, 0)));
          transaction.append(mark, make_header("Pin", make_translation(3, 3)),
            make_rectangle(4, 4, make_color(0, 0, 0)));
        } else {
          auto shape = Shape();
          shape.m_geometry = LineShape(Point(0, 0), Point(60, 0));
          shape.m_style.m_stroke = Stroke();
          transaction.append(strip, std::move(header), std::move(shape));
        }
        transaction.commit();
      }
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{strip})));
      auto component = made.get_component();
      auto main = made.get_main();
      auto alike = insert(editor, component, NodeId());
      auto copy = insert(editor, component, NodeId());
      auto resize = [&] (double width, double target) {
        execute(editor, copy, std::make_unique<TransformCommand>(
          std::vector{copy}, make_rect_mapping(
            Rect(0, 0, width, 26), Rect(0, 0, target, 26)), "Resize",
          TransformMode::RESIZE, ResizeRule::RESPONSIVE, estimate_text_bounds));
      };
      resize(120, 80);
      {
        auto transaction = Transaction(document);
        auto mark = find_layer(document, copy, "Mark");
        materialize_reference(document, transaction, mark);
        auto header = document.get(mark).m_header;
        header.m_transform = make_translation(20, 6);
        auto names = std::vector<std::string>();
        if(is_label) {
          auto text = *document.get(mark).get_text();
          text.m_content = Shared(std::u16string(u"Qty"));
          text.m_runs.front().m_length = 3;
          text.m_frame = AreaFrame(Size(23, 14));
          transaction.replace_payload(mark, std::move(text));
          names = {"text", "transform"};
        } else if(is_bar) {
          names = {"transform"};
        } else if(is_pinned) {
          header.m_constraints.m_left = false;
          header.m_constraints.m_right = true;
          names = {"constraintLeft", "constraintRight"};
        } else {
          auto shape = *document.get(mark).get_shape();
          shape.m_geometry = LineShape(Point(0, 0), Point(48, 0));
          transaction.replace_payload(mark, std::move(shape));
          names = {"startX"};
        }
        transaction.replace_header(std::move(header));
        auto group = *document.get(copy).get_group();
        group.m_component_instance->m_overrides.m_properties[mark] = names;
        transaction.replace_payload(copy, std::move(group));
        transaction.commit();
      }
      auto roots = std::vector{main, alike, copy};
      auto find_mark = [&] (const Document& document, const NodeId& root) {
        if(is_pinned) {
          return find_layer(document, root, "Face");
        }
        auto id = find_layer(document, root, "Mark");
        while(!document.get(id).m_children.empty()) {
          id = document.get(id).m_children.front();
        }
        return id;
      };
      auto get_boxes = [&] (const Document& document) {
        auto boxes = std::vector<Rect>();
        for(auto& root : roots) {
          auto plate = find_layer(document, root, "Plate");
          for(auto& id : {plate, find_mark(document, root)}) {
            auto bounds =
              get_bounds(document, id, get_world_transform(document, id));
            REQUIRE(bounds);
            boxes.push_back(*bounds);
          }
        }
        return boxes;
      };
      auto require_boxes = [&] (
          const Document& document, const std::vector<Rect>& expected) {
        auto boxes = get_boxes(document);
        for(auto i = std::size_t(0); i != boxes.size(); ++i) {
          CAPTURE(i);
          REQUIRE(boxes[i].m_x == doctest::Approx(expected[i].m_x));
          REQUIRE(boxes[i].m_y == doctest::Approx(expected[i].m_y));
          REQUIRE(boxes[i].m_width == doctest::Approx(expected[i].m_width));
          REQUIRE(boxes[i].m_height == doctest::Approx(expected[i].m_height));
        }
      };
      auto require_grids = [&] (const Document& document) {
        auto size = std::optional<Size>();
        for(auto& root : roots) {
          auto id = find_mark(document, root);
          auto group = std::optional<Group>();
          while(!group || !group->m_repeat_grid) {
            id = document.get(id).m_parent;
            REQUIRE(id != root);
            group = *find_rendered_node(document, id)->get_group();
          }
          if(!size) {
            size = group->m_repeat_grid->m_size;
          }
          REQUIRE(group->m_repeat_grid->m_size == *size);
        }
      };
      auto get_records = [&] {
        return get_instance_role(document.get(copy))->m_overrides.m_properties;
      };
      auto expected = get_boxes(document);
      auto records = get_records();
      REQUIRE(expected[5].m_x == doctest::Approx(20));
      auto mark = find_layer(document, main, "Mark");
      resize(80, 100);
      auto widened = get_boxes(document);
      REQUIRE(editor.undo());
      auto grid = static_cast<const RepeatGridCommand&>(*wrap(editor, mark,
        std::make_unique<RepeatGridCommand>(std::vector{mark}))).get_grid();
      require_boxes(document, expected);
      require_grids(document);
      require_round_trip(document);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      require_boxes(reopened, expected);
      require_grids(reopened);
      REQUIRE(editor.undo());
      require_boxes(document, expected);
      REQUIRE(editor.redo());
      require_boxes(document, expected);
      require_grids(document);
      resize(80, 100);
      if(!is_bar) {
        require_boxes(document, widened);
      }
      REQUIRE(editor.undo());
      if(is_pinned || kind == std::string_view("line")) {
        auto size = document.get(grid).get_group()->m_repeat_grid->m_size;
        execute(editor, grid, std::make_unique<ResizeRepeatGridCommand>(
          grid, Size(size.m_width + 10, size.m_height)));
        require_boxes(document, expected);
        require_grids(document);
        REQUIRE(editor.undo());
      }
      auto plate = find_layer(document, main, "Plate");
      execute(editor, plate, std::make_unique<TranslateCommand>(
        std::vector{plate}, Point(0, -2)));
      auto shifted = get_boxes(document);
      REQUIRE(shifted[5].m_x == doctest::Approx(20));
      REQUIRE(shifted[5].m_width == doctest::Approx(expected[5].m_width));
      REQUIRE(editor.undo());
      execute(editor, grid,
        std::make_unique<UngroupGridCommand>(std::vector{grid}));
      require_boxes(document, expected);
      REQUIRE(get_records() == records);
      REQUIRE(editor.undo());
      require_boxes(document, expected);
      execute(editor, copy,
        std::make_unique<ResetOverridesCommand>(std::vector{copy}));
      auto reset = std::vector(expected);
      reset[4] = expected[0];
      reset[5] = expected[1];
      require_boxes(document, reset);
      require_grids(document);
      REQUIRE(get_records().empty());
      execute(editor, grid,
        std::make_unique<UngroupGridCommand>(std::vector{grid}));
      require_boxes(document, reset);
      REQUIRE(get_records().empty());
    }
  }

  TEST_CASE("own_place_kept_by_grid_of_several_layers") {
    for(auto name : {"Knob", "Dial"}) {
      CAPTURE(std::string(name));
      auto document = Document();
      auto editor = Editor(document);
      auto panel = NodeId();
      {
        auto transaction = Transaction(document);
        panel = transaction.append(NodeId(), make_header("Panel"), Group());
        transaction.append(panel, make_header("Plate"),
          make_rectangle(140, 70, make_color(255, 255, 255)));
        transaction.append(panel, make_header("Knob", make_translation(50, 17)),
          make_rectangle(21, 12, make_color(255, 0, 0)));
        transaction.append(panel, make_header("Dial", make_translation(80, 20)),
          make_rectangle(10, 9, make_color(0, 0, 255)));
        transaction.commit();
      }
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{panel})));
      auto main = made.get_main();
      auto copy = insert(editor, made.get_component(), NodeId());
      auto moved = find_layer(document, copy, name);
      execute(editor, moved, std::make_unique<TranslateCommand>(
        std::vector{moved}, Point(13, 5)));
      auto get_boxes = [&] (const Document& document) {
        auto boxes = std::vector<Rect>();
        for(auto& root : {main, copy}) {
          for(auto layer : {"Knob", "Dial"}) {
            auto id = find_layer(document, root, layer);
            auto bounds =
              get_bounds(document, id, get_world_transform(document, id));
            REQUIRE(bounds);
            boxes.push_back(*bounds);
          }
        }
        return boxes;
      };
      auto get_records = [&] {
        return get_instance_role(document.get(copy))->m_overrides.m_properties;
      };
      auto expected = get_boxes(document);
      auto records = get_records();
      auto grid = static_cast<const RepeatGridCommand&>(*wrap(editor,
        find_layer(document, main, "Knob"),
        std::make_unique<RepeatGridCommand>(
          std::vector{find_layer(document, main, "Knob"),
            find_layer(document, main, "Dial")}))).get_grid();
      REQUIRE(get_boxes(document) == expected);
      REQUIRE(get_records() == records);
      require_round_trip(document);
      execute(editor, grid,
        std::make_unique<UngroupGridCommand>(std::vector{grid}));
      REQUIRE(get_boxes(document) == expected);
      REQUIRE(editor.undo());
      REQUIRE(get_boxes(document) == expected);
      execute(editor, grid, std::make_unique<TranslateCommand>(
        std::vector{grid}, Point(4, 2)));
      for(auto& box : expected) {
        box = Rect(box.m_x + 4, box.m_y + 2, box.m_width, box.m_height);
      }
      REQUIRE(get_boxes(document) == expected);
    }
  }

  TEST_CASE("stack_items_after_own_width_in_state") {
    auto document = Document();
    auto editor = Editor(document);
    auto row = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(NodeId(), make_header("Row"), Group());
      transaction.append(row, make_header("Clock"),
        make_rectangle(40, 14, make_color(255, 0, 0)));
      auto count = transaction.append(
        row, make_header("Count", make_translation(42, 0)), Group());
      transaction.append(count, make_header("Box"),
        make_rectangle(40, 14, make_color(255, 255, 255)));
      transaction.append(count, make_header("Mark", make_translation(4, 3)),
        make_rectangle(8, 8, make_color(0, 0, 0)));
      transaction.append(row, make_header("Place", make_translation(84, 0)),
        make_rectangle(30, 14, make_color(0, 255, 0)));
      transaction.append(row, make_header("Tag", make_translation(116, 0)),
        make_rectangle(20, 14, make_color(0, 0, 255)));
      transaction.commit();
    }
    execute(editor, row, std::make_unique<SetStackCommand>(
      std::vector{row}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{row})));
    auto component = made.get_component();
    auto main = made.get_main();
    auto get_box = [] (const Document& document, const NodeId& root,
        const std::string& name) {
      auto layer = find_layer(document, root, name);
      return *get_bounds(document, layer,
        *invert(get_world_transform(document, root)) *
          get_world_transform(document, layer));
    };
    auto resize = [&] (const NodeId& root, const std::string& name,
        double width) {
      auto layer = find_layer(document, root, name);
      auto box = *get_bounds(
        document, layer, get_world_transform(document, layer));
      execute(editor, layer, std::make_unique<TransformCommand>(
        std::vector{layer}, make_rect_mapping(box,
          Rect(box.m_x, box.m_y, width, box.m_height)), "Resize"));
    };
    auto state = static_cast<const AddStateCommand&>(*editor.execute(
      std::make_unique<AddStateCommand>(
        component, "Above", StateKind::NEW))).get_state();
    resize(main, "Box", 52);
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{main}, StateId()));
    auto alike = insert(editor, component, NodeId());
    auto wide = insert(editor, component, NodeId());
    resize(wide, "Box", 46);
    auto stated = insert(editor, component, NodeId());
    auto narrow = insert(editor, component, NodeId());
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{stated, narrow}, state));
    resize(narrow, "Clock", 25);
    auto& definition = document.get_resources().m_components.at(component);
    auto master = definition.m_master;
    auto tree = definition.m_states.front().m_tree;
    struct Places {
      NodeId m_root;
      double m_box;
      double m_width;
      double m_place;
      double m_tag;
    };
    auto require_places = [&] (
        const Document& document, const std::vector<Places>& expected) {
      for(auto& places : expected) {
        CAPTURE(&places - expected.data());
        auto box = get_box(document, places.m_root, "Box");
        REQUIRE(box.m_x == doctest::Approx(places.m_box));
        REQUIRE(box.m_width == doctest::Approx(places.m_width));
        REQUIRE(get_box(document, places.m_root, "Place").m_x ==
          doctest::Approx(places.m_place));
        REQUIRE(get_box(document, places.m_root, "Tag").m_x ==
          doctest::Approx(places.m_tag));
      }
    };
    auto own = std::vector{Places(wide, 42, 46, 90, 122),
      Places(tree, 42, 52, 96, 128), Places(stated, 42, 52, 96, 128),
      Places(narrow, 27, 52, 81, 113)};
    auto before = own;
    auto after = own;
    for(auto& root : {main, master, alike}) {
      before.push_back(Places(root, 42, 40, 84, 116));
      after.push_back(Places(root, 42, 30, 74, 106));
    }
    require_places(document, before);
    auto layers = document.get(find_layer(document, main, "Count")).m_children;
    editor.get_selection().select(layers.front());
    editor.execute(std::make_unique<TransformCommand>(layers,
      make_rect_mapping(Rect(42, 0, 40, 14), Rect(42, 0, 30, 14)), "Resize"));
    for(auto& places : after) {
      REQUIRE(get_box(document, places.m_root, "Mark").m_width ==
        doctest::Approx(6));
    }
    require_places(document, after);
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    require_places(reopened, after);
    REQUIRE(editor.undo());
    require_places(document, before);
    REQUIRE(editor.redo());
    require_places(document, after);
  }

  TEST_CASE("cell_of_grid_measured_after_border_in_component") {
    for(auto is_main : {true, false}) {
      auto document = Document();
      auto editor = Editor(document);
      auto board = NodeId();
      auto plate = NodeId();
      {
        auto transaction = Transaction(document);
        board = transaction.append(NodeId(), make_header("Board"), Group());
        transaction.append(board, make_header("Mat"),
          make_rectangle(200, 160, make_color(255, 255, 255)));
        plate = transaction.append(board,
          make_header("Plate", make_translation(30, 20)),
          make_rectangle(70, 24, make_color(255, 0, 0)));
        transaction.commit();
      }
      auto grid = static_cast<const RepeatGridCommand&>(*wrap(editor, plate,
        std::make_unique<RepeatGridCommand>(std::vector{plate}))).get_grid();
      editor.execute(
        std::make_unique<ResizeRepeatGridCommand>(grid, Size(70, 112)));
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{board})));
      auto component = made.get_component();
      board = made.get_main();
      execute(editor, board,
        std::make_unique<DeleteCommand>(std::vector{board}));
      board = static_cast<const RestoreMainComponentCommand&>(
        *editor.execute(std::make_unique<RestoreMainComponentCommand>(
          component, make_translation(0, 0)))).get_main();
      auto copy = insert(editor, component, NodeId());
      auto master = document.get_resources().m_components.at(
        component).m_master;
      auto roots = is_main ? std::vector{board, master, copy} :
        std::vector{copy};
      auto get_grid = [&] (const Document& document, const NodeId& root) {
        return *find_rendered_node(document,
          document.get(root).m_children.back())->get_group()->m_repeat_grid;
      };
      auto before = get_grid(document, copy);
      REQUIRE(before.m_row_count == 3);
      auto expected = before;
      expected.m_cell_size = Size(before.m_cell_size.m_width + 6,
        before.m_cell_size.m_height + 6);
      expected.m_column_spacing -= 6;
      expected.m_row_spacing -= 6;
      auto edited = document.get(is_main ? board : copy).m_children.back();
      REQUIRE(document.get(edited).get_reference());
      edited = document.get(edited).m_children[1];
      edited = document.get(edited).m_children.front();
      auto border = StrokeEdit();
      border.m_is_enabled = true;
      border.m_width = 3;
      border.m_alignment = StrokeAlignment::OUTSIDE;
      border.m_color = make_color(0, 0, 0);
      execute(editor, edited,
        std::make_unique<SetStrokeCommand>(std::vector{edited}, border));
      auto require_grids = [&] (
          const Document& document, const RepeatGrid& grid) {
        for(auto& root : roots) {
          REQUIRE(get_grid(document, root) == grid);
        }
      };
      require_grids(document, expected);
      require_round_trip(document);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      require_grids(reopened, expected);
      REQUIRE(editor.undo());
      require_grids(document, before);
      REQUIRE(editor.redo());
      require_grids(document, expected);
    }
  }

  TEST_CASE("own_text_in_grid_cell_of_copy_in_main") {
    auto document = Document();
    auto editor = Editor(document);
    auto bar = NodeId();
    auto room = NodeId();
    {
      auto transaction = Transaction(document);
      bar = transaction.append(NodeId(), make_header("Bar"), Group());
      transaction.append(bar, make_header("Frame"),
        make_rectangle(500, 60, make_color(255, 255, 255)));
      auto item = transaction.append(
        bar, make_header("Item", make_translation(10, 10)), Group());
      transaction.append(item, make_header("Dot"),
        make_rectangle(20, 8, make_color(255, 0, 0)));
      transaction.append(item, make_header("Value", make_translation(0, 24)),
        make_label(u"One"));
      room = transaction.append(
        NodeId(), make_header("Room", make_translation(0, 200)), Group());
      transaction.append(room, make_header("Floor"),
        make_rectangle(520, 80, make_color(0, 255, 0)));
      transaction.commit();
    }
    auto grid = static_cast<const RepeatGridCommand&>(*wrap(editor,
      document.get(bar).m_children.back(),
      std::make_unique<RepeatGridCommand>(std::vector{
        document.get(bar).m_children.back()}))).get_grid();
    auto size = document.get(grid).get_group()->m_repeat_grid->m_cell_size;
    editor.execute(std::make_unique<ResizeRepeatGridCommand>(
      grid, Size(3 * size.m_width + 60, size.m_height)));
    auto make = [&] (NodeId& group) {
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{group})));
      group = made.get_main();
      return made.get_component();
    };
    auto inner = insert(editor, make(bar), room);
    auto copy = insert(editor, make(room), NodeId());
    auto get_value = [] (const Document& document, NodeId root, int cell) {
      while(!find_rendered_node(document, root)->get_group()->m_repeat_grid) {
        root = document.get(root).m_children.back();
      }
      auto id = document.get(root).m_children[cell];
      return document.get(id).m_children.back();
    };
    auto set_text = [&] (Document& document, Editor& editor,
        const NodeId& root, int cell, const std::u16string& text) {
      auto value = get_value(document, root, cell);
      execute(editor, value,
        std::make_unique<EditTextCommand>(value, make_label(text)));
    };
    auto get_texts = [&] (const Document& document, const NodeId& root) {
      auto texts = std::vector<std::u16string>();
      for(auto cell = 0; cell != 3; ++cell) {
        texts.push_back(*find_rendered_node(document,
          get_value(document, root, cell))->get_text()->m_content);
      }
      return texts;
    };
    set_text(document, editor, inner, 1, u"Longer");
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    for(auto cell = 0; cell != 3; ++cell) {
      CAPTURE(cell);
      REQUIRE(!document.get(
        get_value(document, inner, cell)).get_reference() == (cell == 1));
      REQUIRE(!reopened.get(
        get_value(reopened, inner, cell)).get_reference() == (cell == 1));
    }
    auto reopened_editor = Editor(reopened);
    set_text(document, editor, bar, 0, u"Two");
    set_text(reopened, reopened_editor, bar, 0, u"Two");
    auto expected = std::vector<std::u16string>({u"Two", u"Longer", u"One"});
    for(auto& root : {inner, copy}) {
      REQUIRE(get_texts(document, root) == expected);
      REQUIRE(get_texts(reopened, root) == expected);
    }
    require_round_trip(document);
    require_round_trip(reopened);
  }

  TEST_CASE("cells_of_grid_in_copies_after_deleting_text") {
    for(auto i = 0; i != 32; ++i) {
      auto is_tagged = i % 2 == 1;
      auto is_tag_first = i / 2 % 2 == 1;
      auto is_copied_first = i / 4 % 2 == 1;
      CAPTURE(is_tagged);
      CAPTURE(is_tag_first);
      CAPTURE(is_copied_first);
      auto draft = Document();
      auto drafter = Editor(draft);
      auto tag = NodeId();
      auto bar = NodeId();
      auto list = NodeId();
      auto room = NodeId();
      {
        auto transaction = Transaction(draft);
        tag = transaction.append(
          NodeId(), make_header("Tag", make_translation(0, 300)), Group());
        transaction.append(tag, make_header("Plate"),
          make_rectangle(40, 20, make_color(255, 0, 0)));
        bar = transaction.append(NodeId(), make_header("Bar"), Group());
        transaction.append(bar, make_header("Frame"),
          make_rectangle(500, 40, make_color(255, 255, 255)));
        list = transaction.append(
          bar, make_header("List", make_translation(30, 5)), Group());
        room = transaction.append(
          NodeId(), make_header("Room", make_translation(0, 100)), Group());
        transaction.append(room, make_header("Floor"),
          make_rectangle(540, 80, make_color(0, 255, 0)));
        transaction.commit();
      }
      auto make = [&] (NodeId& group) {
        auto& made = static_cast<const MakeComponentCommand&>(*drafter.execute(
          std::make_unique<MakeComponentCommand>(std::vector{group})));
        group = made.get_main();
        return made.get_component();
      };
      auto tag_component = make(tag);
      auto add_tag = [&] {
        auto offset = make_translation(is_tag_first ? 0 : 80, 0);
        if(is_tagged) {
          drafter.execute(std::make_unique<InsertInstanceCommand>(
            tag_component, list, offset));
        } else {
          drafter.execute(std::make_unique<InsertNodeCommand>("Rectangle", list,
            make_header("Mark", offset),
            make_rectangle(40, 20, make_color(255, 0, 0))));
        }
      };
      if(is_tag_first) {
        add_tag();
      }
      auto box = NodeId();
      {
        auto transaction = Transaction(draft);
        box = transaction.append(list,
          make_header("Box", make_translation(is_tag_first ? 46 : 0, 0)),
          Group());
        transaction.append(
          box, make_header("Value", make_translation(0, 14)), make_label(u"1"));
        transaction.append(box, make_header("Caret", make_translation(46, 0)),
          make_rectangle(26, 20, make_color(0, 0, 255)));
        transaction.commit();
      }
      if(!is_tag_first) {
        add_tag();
      }
      drafter.execute(std::make_unique<SetStackCommand>(
        std::vector{list}, Orientation::HORIZONTAL, estimate_text_bounds));
      auto component = make(bar);
      auto copy = NodeId();
      auto add_copies = [&] {
        insert(drafter, component, room);
        copy = insert(drafter, make(room), NodeId());
      };
      if(is_copied_first) {
        add_copies();
      }
      auto grid = static_cast<const RepeatGridCommand&>(*drafter.execute(
        std::make_unique<RepeatGridCommand>(
          std::vector{draft.get(bar).m_children.back()}))).get_grid();
      auto get_data = [] (const Document& document, const NodeId& grid) {
        return *find_rendered_node(document, grid)->get_group()->m_repeat_grid;
      };
      auto cell = get_data(draft, grid).m_cell_size;
      drafter.execute(std::make_unique<ResizeRepeatGridCommand>(
        grid, Size(3 * cell.m_width + 60, cell.m_height)));
      REQUIRE(draft.get(grid).m_children.size() == 3);
      auto items = draft.get(draft.get(grid).m_children[1]).m_children;
      box = *std::ranges::find_if(items, [&] (const auto& item) {
        return draft.get(item).m_header.m_name == "Box";
      });
      auto value = draft.get(box).m_children.front();
      auto get_copies = [&] (const Document& document) {
        auto copies = std::vector<NodeId>();
        for(auto& root : {room, copy}) {
          copies.push_back(document.get(
            document.get(root).m_children.back()).m_children.back());
        }
        return copies;
      };
      if(!is_copied_first) {
        execute(drafter, value, std::make_unique<EditTextCommand>(
          value, make_label(u"12345678901234567890")));
        REQUIRE(get_data(draft, grid).m_cell_size.m_width > cell.m_width);
        add_copies();
        for(auto index : {0, 1}) {
          auto item = get_copies(draft)[index];
          for(auto position : {1, is_tag_first ? 0 : 1, 1}) {
            item = draft.get(item).m_children[position];
          }
          execute(drafter, item,
            std::make_unique<SetOpacityCommand>(std::vector{item}, 0.5));
        }
      }
      auto document = Document();
      import_xd(XdPackage(write_xd(draft)), document);
      auto editor = Editor(document);
      auto require_data = [&] (
          const Document& document, const RepeatGrid& data) {
        REQUIRE(get_data(document, grid) == data);
        for(auto& copy : get_copies(document)) {
          REQUIRE(get_data(document, copy) == data);
        }
      };
      auto before = get_data(document, grid);
      require_data(document, before);
      execute(editor, value,
        std::make_unique<DeleteCommand>(std::vector{value}));
      auto after = get_data(document, grid);
      REQUIRE(after.m_cell_size.m_width < cell.m_width);
      REQUIRE(after.m_cell_size.m_width + after.m_column_spacing ==
        doctest::Approx(before.m_cell_size.m_width + before.m_column_spacing));
      require_data(document, after);
      REQUIRE(editor.undo());
      require_data(document, before);
      REQUIRE(editor.redo());
      require_data(document, after);
      require_round_trip(document);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      require_data(reopened, after);
      auto require_gap = [&] (Document& document, Editor& editor) {
        for(auto index : {0, 1}) {
          auto copy = get_copies(document)[index];
          execute(editor, copy, std::make_unique<SetRepeatGridSpacingCommand>(
            std::vector{copy}, Orientation::HORIZONTAL, 40));
          copy = get_copies(document)[index];
          auto& cells = document.get(copy).m_children;
          REQUIRE(get_world_transform(document, cells[1]).m_tx -
            get_world_transform(document, cells[0]).m_tx ==
              doctest::Approx(after.m_cell_size.m_width + 40));
          REQUIRE(editor.undo());
          require_data(document, after);
        }
      };
      require_gap(document, editor);
      auto reopened_editor = Editor(reopened);
      require_gap(reopened, reopened_editor);
    }
  }

  TEST_CASE("cells_of_grid_in_group_of_copy_after_hiding_layer") {
    auto draft = Document();
    auto drafter = Editor(draft);
    auto main = NodeId();
    auto item = NodeId();
    auto edge = NodeId();
    {
      auto transaction = Transaction(draft);
      main = transaction.append(NodeId(), make_header("Bar"), Group());
      transaction.append(main, make_header("Frame"),
        make_rectangle(500, 40, make_color(255, 255, 255)));
      auto panel = transaction.append(main, make_header("Panel"), Group());
      item = transaction.append(panel, make_header("Item"), Group());
      auto icon = transaction.append(item, make_header("Icon"), Group());
      transaction.append(
        icon, make_header("Plate"), make_rectangle(40, 20, Color()));
      edge = transaction.append(icon, make_header("Edge",
        make_translation(50, 0)), make_rectangle(20, 20, Color()));
      transaction.commit();
    }
    auto& made = static_cast<const MakeComponentCommand&>(*drafter.execute(
      std::make_unique<MakeComponentCommand>(std::vector{main})));
    main = made.get_main();
    auto copy = insert(drafter, made.get_component(), NodeId());
    auto copied_panel = draft.get(copy).m_children.back();
    auto document = Document();
    import_xd(XdPackage(write_xd(draft)), document);
    auto editor = Editor(document);
    auto grid = static_cast<const RepeatGridCommand&>(*editor.execute(
      std::make_unique<RepeatGridCommand>(std::vector{item}))).get_grid();
    editor.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(250, 20)));
    REQUIRE(document.get(grid).m_children.size() == 3);
    auto get_data = [] (const Document& document, const NodeId& grid) {
      return *find_rendered_node(document, grid)->get_group()->m_repeat_grid;
    };
    auto get_copied_data = [&] (const Document& document) {
      return get_data(document, document.get(copied_panel).m_children.back());
    };
    auto before = get_data(document, grid);
    REQUIRE(get_copied_data(document) == before);
    execute(editor, edge, std::make_unique<SetVisibilityCommand>(
      std::vector{edge}, false));
    auto after = get_data(document, grid);
    REQUIRE(after.m_cell_size == Size(40, 20));
    REQUIRE(get_copied_data(document) == after);
    REQUIRE(editor.undo());
    REQUIRE(get_copied_data(document) == before);
    REQUIRE(editor.redo());
    REQUIRE(get_copied_data(document) == after);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    REQUIRE(get_copied_data(reopened) == after);
  }

  TEST_CASE("hidden_cells_of_grid_in_copy_after_deleting_layer") {
    auto document = Document();
    auto editor = Editor(document);
    auto main = NodeId();
    auto item = NodeId();
    auto edge = NodeId();
    {
      auto transaction = Transaction(document);
      main = transaction.append(NodeId(), make_header("Bar"), Group());
      transaction.append(main, make_header("Frame"),
        make_rectangle(500, 40, make_color(255, 255, 255)));
      item = transaction.append(main, make_header("Item"), Group());
      transaction.append(
        item, make_header("Plate"), make_rectangle(40, 20, Color()));
      edge = transaction.append(item, make_header("Edge",
        make_translation(50, 0)), make_rectangle(20, 20, Color()));
      transaction.commit();
    }
    auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{main})));
    main = made.get_main();
    auto component = made.get_component();
    auto grid = static_cast<const RepeatGridCommand&>(*editor.execute(
      std::make_unique<RepeatGridCommand>(std::vector{item}))).get_grid();
    editor.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(250, 20)));
    REQUIRE(document.get(grid).m_children.size() == 3);
    auto copy = insert(editor, component, NodeId());
    for(auto position : {0, 1, 2}) {
      auto cell = document.get(
        document.get(copy).m_children.back()).m_children[position];
      execute(editor, cell, std::make_unique<SetVisibilityCommand>(
        std::vector{cell}, false));
    }
    auto get_data = [] (const Document& document, const NodeId& grid) {
      return *find_rendered_node(document, grid)->get_group()->m_repeat_grid;
    };
    auto get_copied_data = [&] (const Document& document) {
      return get_data(document, document.get(copy).m_children.back());
    };
    auto before = get_data(document, grid);
    REQUIRE(get_copied_data(document) == before);
    execute(editor, edge, std::make_unique<DeleteCommand>(std::vector{edge}));
    auto after = get_data(document, grid);
    REQUIRE(after.m_cell_size == Size(40, 20));
    REQUIRE(get_copied_data(document) == after);
    REQUIRE(editor.undo());
    REQUIRE(get_copied_data(document) == before);
    REQUIRE(editor.redo());
    REQUIRE(get_copied_data(document) == after);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    REQUIRE(get_copied_data(reopened) == after);
  }

  TEST_CASE("nested_own_changes_in_another_state") {
    auto document = Document();
    auto editor = Editor(document);
    auto [button, card, component, state] = build_card(document, editor);
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card}, StateId()));
    auto copy = insert(editor, component, NodeId());
    auto get_layers = [&] (const Document& document) {
      return document.get(
        document.get(copy).m_children.back()).m_children;
    };
    auto green = Fill(SolidFill(make_color(0, 255, 0)));
    auto background = get_layers(document)[0];
    execute(editor, background,
      std::make_unique<SetFillCommand>(std::vector{background}, green));
    auto label = get_layers(document)[1];
    execute(editor, label,
      std::make_unique<EditTextCommand>(label, make_label(u"Cancel")));
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{copy}, state));
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    auto reopened_editor = Editor(reopened);
    auto layers = reopened.get(button).m_children;
    execute(reopened_editor, layers[0], std::make_unique<SetFillCommand>(
      std::vector{layers[0]}, Fill(SolidFill(make_color(0, 0, 255)))));
    execute(reopened_editor, layers[1],
      std::make_unique<EditTextCommand>(layers[1], make_label(u"Apply")));
    auto require_layers = [&] (
        const Fill& fill, const std::u16string& content) {
      auto layers = get_layers(reopened);
      REQUIRE(find_rendered_node(
        reopened, layers[0])->get_shape()->m_style.m_fill == fill);
      REQUIRE(*find_rendered_node(
        reopened, layers[1])->get_text()->m_content == content);
      require_round_trip(reopened);
    };
    require_layers(Fill(SolidFill(make_color(0, 0, 255))), u"Apply");
    reopened_editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{copy}, StateId()));
    require_layers(green, u"Cancel");
  }

  TEST_CASE("nested_text_of_main_in_state") {
    for(auto is_default : {false, true}) {
      auto document = Document();
      auto editor = Editor(document);
      auto card = build_card(document, editor);
      auto get_label = [] (const Document& document, const NodeId& root) {
        return document.get(document.get(root).m_children.back()).
          m_children.back();
      };
      if(is_default) {
        editor.execute(std::make_unique<SetInstanceStateCommand>(
          std::vector{card.m_card}, StateId()));
      }
      auto label = get_label(document, card.m_card);
      execute(editor, label,
        std::make_unique<EditTextCommand>(label, make_label(u"Own")));
      auto copy = insert(editor, card.m_component, NodeId());
      if(!is_default) {
        for(auto& state : {StateId(), card.m_state}) {
          editor.execute(std::make_unique<SetInstanceStateCommand>(
            std::vector{card.m_card, copy}, state));
        }
      }
      require_round_trip(document);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      auto reopened_editor = Editor(reopened);
      auto main_label = reopened.get(card.m_button).m_children.back();
      execute(reopened_editor, main_label,
        std::make_unique<EditTextCommand>(main_label, make_label(u"Base")));
      auto& definition =
        reopened.get_resources().m_components.at(card.m_component);
      auto tree = is_default ? definition.m_master :
        definition.m_states.front().m_tree;
      for(auto& root : {card.m_card, copy, tree}) {
        REQUIRE(*find_rendered_node(reopened, get_label(reopened, root))->
          get_text()->m_content == u"Own");
      }
      require_round_trip(reopened);
    }
  }

  TEST_CASE("repeat_grid_cell_edits") {
    auto document = Document();
    auto row = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(NodeId(), make_header("Row"), Group());
      auto cell = transaction.append(row, make_header("Cell"), Group());
      transaction.append(cell, make_header("Dot"),
        make_rectangle(8, 8, make_color(255, 0, 0)));
      transaction.append(cell, make_header("Mark", make_translation(0, 10)),
        make_rectangle(6, 4, make_color(0, 0, 255)));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto grid = static_cast<const RepeatGridCommand&>(*wrap(editor,
      document.get(row).m_children.front(),
      std::make_unique<RepeatGridCommand>(std::vector{
        document.get(row).m_children.front()}))).get_grid();
    editor.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(70, 14)));
    auto& make = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{row})));
    auto component = make.get_component();
    auto main = make.get_main();
    auto copy = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(
        component, NodeId(), make_translation(0, 50)))).get_instance();
    auto get_layers = [] (const Document& document, const NodeId& instance,
        std::size_t index) {
      auto layers = std::vector<NodeId>();
      auto grid = document.get(instance).m_children.front();
      for(auto& cell : document.get(grid).m_children) {
        layers.push_back(document.get(cell).m_children[index]);
      }
      REQUIRE(layers.size() == 3);
      return layers;
    };
    auto dot = get_layers(document, copy, 0)[1];
    auto green = Fill(SolidFill(make_color(0, 255, 0)));
    execute(editor, dot,
      std::make_unique<SetFillCommand>(std::vector{dot}, green));
    dot = get_layers(document, copy, 0)[1];
    execute(editor, dot, std::make_unique<TranslateCommand>(
      std::vector{dot}, Point(3, 2), "Move"));
    dot = get_layers(document, copy, 0)[1];
    execute(editor, dot, make_bounds_command(
      document, dot, Rect(0, 0, 5, 6), estimate_text_bounds));
    dot = get_layers(document, copy, 0)[1];
    execute(editor, dot,
      std::make_unique<SetVisibilityCommand>(std::vector{dot}, false));
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    auto reopened_editor = Editor(reopened);
    auto mark = get_layers(reopened, main, 1)[0];
    execute(reopened_editor, mark, std::make_unique<TranslateCommand>(
      std::vector{mark}, Point(1, 0), "Move"));
    dot = get_layers(reopened, main, 0)[2];
    execute(reopened_editor, dot,
      std::make_unique<SetOpacityCommand>(std::vector{dot}, 0.5));
    for(auto i : {0, 1, 2}) {
      dot = get_layers(reopened, main, 0)[i];
      execute(reopened_editor, dot, std::make_unique<TranslateCommand>(
        std::vector{dot}, Point(0, 1), "Move"));
      execute(reopened_editor, dot, std::make_unique<SetFillCommand>(
        std::vector{dot}, Fill(SolidFill(make_color(0, 0, 255)))));
      execute(reopened_editor, dot, make_bounds_command(
        reopened, dot, Rect(0, 0, 7 + i, 7), estimate_text_bounds));
      for(auto is_visible : {false, true}) {
        execute(reopened_editor, dot, std::make_unique<SetVisibilityCommand>(
          std::vector{dot}, is_visible));
      }
    }
    for(auto& id : get_layers(reopened, copy, 0)) {
      auto& node = *find_rendered_node(reopened, id);
      REQUIRE(!node.m_header.m_is_visible);
      REQUIRE(node.m_header.m_opacity == 0.5);
      REQUIRE(node.get_shape()->m_style.m_fill == green);
      REQUIRE(get_transform(reopened, id) == make_translation(3, 2));
      REQUIRE(get_bounds(reopened, id, Matrix())->get_size() == Size(5, 6));
    }
    require_round_trip(reopened);
    for(auto& id : get_layers(reopened, copy, 1)) {
      REQUIRE(get_transform(reopened, id) == make_translation(1, 10));
    }
  }

  TEST_CASE("repeat_grid_own_changes_in_new_cells") {
    auto document = Document();
    auto row = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(NodeId(), make_header("Row"), Group());
      auto cell = transaction.append(row, make_header("Cell"), Group());
      transaction.append(cell, make_header("Dot"),
        make_rectangle(8, 8, make_color(255, 0, 0)));
      transaction.append(cell, make_header("Label", make_translation(0, 30)),
        make_label(u"One"));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto grid = static_cast<const RepeatGridCommand&>(*wrap(editor,
      document.get(row).m_children.front(),
      std::make_unique<RepeatGridCommand>(std::vector{
        document.get(row).m_children.front()}))).get_grid();
    editor.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(130, 30)));
    auto& make = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{row})));
    auto component = make.get_component();
    auto main = make.get_main();
    auto copy = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(
        component, NodeId(), make_translation(0, 90)))).get_instance();
    auto get_layers = [] (const Document& document, const NodeId& instance,
        std::size_t index) {
      auto layers = std::vector<NodeId>();
      auto grid = document.get(instance).m_children.front();
      for(auto& cell : document.get(grid).m_children) {
        layers.push_back(document.get(cell).m_children[index]);
      }
      return layers;
    };
    auto execute = [] (Editor& editor, const NodeId& id,
        std::unique_ptr<Command> command) {
      editor.get_selection().select(id);
      editor.execute(std::move(command));
    };
    auto change = [&] (Editor& editor, const NodeId& instance,
        std::size_t index, const Color& color, Point offset, Size size,
        double font_size) {
      auto& document = editor.get_document();
      auto get_layer = [&] (std::size_t layer) {
        return get_layers(document, instance, layer)[index];
      };
      execute(editor, get_layer(0), std::make_unique<SetFillCommand>(
        std::vector{get_layer(0)}, Fill(SolidFill(color))));
      execute(editor, get_layer(0), std::make_unique<TranslateCommand>(
        std::vector{get_layer(0)}, offset, "Move"));
      execute(editor, get_layer(0), make_bounds_command(document,
        get_layer(0), Rect(0, 0, size.m_width, size.m_height),
        estimate_text_bounds));
      auto style = TextStyleEdit();
      style.m_size = font_size;
      execute(editor, get_layer(1), std::make_unique<SetTextStyleCommand>(
        std::vector{get_layer(1)}, style));
      execute(editor, get_layer(0), std::make_unique<SetVisibilityCommand>(
        std::vector{get_layer(0)}, false));
    };
    auto require_own = [&] (const Document& document) {
      auto count = get_layers(document, main, 0).size();
      for(auto& id : get_layers(document, copy, 0)) {
        auto& node = *find_rendered_node(document, id);
        REQUIRE(!node.m_header.m_is_visible);
        REQUIRE(node.get_shape()->m_style.m_fill ==
          Fill(SolidFill(make_color(0, 255, 0))));
        REQUIRE(get_transform(document, id) == make_translation(3, 2));
        REQUIRE(get_bounds(document, id, Matrix())->get_size() == Size(5, 6));
        --count;
      }
      REQUIRE(count == 0);
      for(auto& id : get_layers(document, copy, 1)) {
        REQUIRE(find_rendered_node(document, id)->get_text()->
          m_runs.front().m_style.m_font.m_size == 20);
      }
    };
    change(
      editor, copy, 1, make_color(0, 255, 0), Point(3, 2), Size(5, 6), 20);
    require_own(document);
    auto count = get_layers(document, main, 0).size();
    editor.execute(std::make_unique<ResizeRepeatGridCommand>(
      document.get(main).m_children.front(), Size(300, 30)));
    require_own(document);
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    auto reopened_editor = Editor(reopened);
    require_own(reopened);
    auto cells = get_layers(reopened, main, 0).size();
    REQUIRE(cells > count);
    for(auto i = std::size_t(0); i != cells; ++i) {
      change(reopened_editor, main, i, make_color(0, 0, 255), Point(1, 1),
        Size(9 + i, 7), 11 + i);
      require_own(reopened);
    }
    require_round_trip(reopened);
    reopened_editor.execute(
      std::make_unique<ResetOverridesCommand>(std::vector{copy}));
    for(auto& id : get_layers(reopened, copy, 0)) {
      auto& node = *find_rendered_node(reopened, id);
      REQUIRE(node.get_shape()->m_style.m_fill ==
        Fill(SolidFill(make_color(0, 0, 255))));
      REQUIRE(get_bounds(reopened, id, Matrix())->get_size() ==
        Size(8 + cells, 7));
      auto place = get_transform(reopened, id);
      REQUIRE(place.m_tx == doctest::Approx(cells));
      REQUIRE(place.m_ty == doctest::Approx(cells));
    }
  }

  TEST_CASE("repeat_grid_cell_structure") {
    for(auto is_pasted : {false, true}) {
      auto document = Document();
      auto row = NodeId();
      {
        auto transaction = Transaction(document);
        row = transaction.append(NodeId(), make_header("Row"), Group());
        auto cell = transaction.append(row, make_header("Cell"), Group());
        transaction.append(cell, make_header("Dot"),
          make_rectangle(8, 8, make_color(255, 0, 0)));
        transaction.append(cell, make_header("Mark", make_translation(0, 10)),
          make_rectangle(6, 4, make_color(0, 0, 255)));
        transaction.append(cell, make_header("Bar", make_translation(0, 16)),
          make_rectangle(6, 2, make_color(0, 0, 0)));
        transaction.commit();
      }
      auto editor = Editor(document);
      auto grid = static_cast<const RepeatGridCommand&>(*wrap(editor,
        document.get(row).m_children.front(),
        std::make_unique<RepeatGridCommand>(std::vector{
          document.get(row).m_children.front()}))).get_grid();
      editor.execute(
        std::make_unique<ResizeRepeatGridCommand>(grid, Size(70, 18)));
      auto& make = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{row})));
      auto main = make.get_main();
      auto copy = static_cast<const InsertInstanceCommand&>(*editor.execute(
        std::make_unique<InsertInstanceCommand>(make.get_component(),
          NodeId(), make_translation(0, 50)))).get_instance();
      auto get_cells = [] (const Document& document, const NodeId& instance) {
        auto grid = document.get(instance).m_children.front();
        auto cells = document.get(grid).m_children;
        REQUIRE(cells.size() == 3);
        return cells;
      };
      auto require_names = [&] (const Document& document,
          const NodeId& instance, const std::vector<std::string>& expected) {
        for(auto& cell : get_cells(document, instance)) {
          auto names = std::vector<std::string>();
          for(auto& child : document.get(cell).m_children) {
            names.push_back(
              find_rendered_node(document, child)->m_header.m_name);
          }
          REQUIRE(names == expected);
        }
      };
      auto cell = get_cells(document, copy)[1];
      auto dot = document.get(cell).m_children.front();
      editor.get_selection().select(dot);
      auto expected = std::vector<std::string>({"Mark", "Bar"});
      if(is_pasted) {
        auto clipboard = Clipboard();
        REQUIRE(clipboard.copy(document, std::vector{dot}));
        auto target = PasteTarget();
        target.m_selection = std::vector{dot};
        target.m_container = cell;
        editor.execute(clipboard.make_paste_command(target));
        expected = std::vector<std::string>({"Dot", "Mark", "Bar", "Dot"});
      } else {
        editor.execute(std::make_unique<DeleteCommand>(std::vector{dot}));
      }
      require_names(document, copy, expected);
      auto require_recorded = [&] (const Document& document) {
        auto& overrides = document.get(
          copy).get_group()->m_component_instance->m_overrides;
        REQUIRE(overrides.m_added.size() == (is_pasted ? 3 : 0));
        REQUIRE(overrides.m_removed.size() == (is_pasted ? 0 : 3));
      };
      require_recorded(document);
      require_round_trip(document);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      require_recorded(reopened);
      auto reopened_editor = Editor(reopened);
      for(auto& cell : get_cells(reopened, main)) {
        for(auto& layer :
            std::vector<NodeId>(reopened.get(cell).m_children)) {
          reopened_editor.get_selection().select(layer);
          reopened_editor.execute(std::make_unique<TranslateCommand>(
            std::vector{layer}, Point(1, 0), "Move"));
          require_names(reopened, copy, expected);
        }
      }
      require_round_trip(reopened);
      reopened_editor.execute(std::make_unique<ResetOverridesCommand>(
        std::vector{copy}));
      require_names(reopened, copy, {"Dot", "Mark", "Bar"});
      require_round_trip(reopened);
    }
  }

  TEST_CASE("reset_in_nested_main") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto frame = Artboard();
    frame.m_frame = Rect(0, 0, 400, 300);
    auto artboard = transaction.append(NodeId(), make_header("Home"), frame);
    auto group = transaction.append(
      artboard, make_header("Button", make_translation(20, 20)), Group());
    for(auto& name : {"Background", "Dot", "Mark"}) {
      transaction.append(group, make_header(name),
        make_rectangle(80, 30, make_color(255, 0, 0)));
    }
    transaction.commit();
    auto editor = Editor(document);
    auto run = [&] (Editor& editor, const NodeId& id, auto command) {
      editor.get_context().enclose(std::vector{id});
      editor.get_selection().select(id);
      return static_cast<const decltype(command)::element_type*>(
        editor.execute(std::move(command)));
    };
    auto button = run(editor, group,
      std::make_unique<MakeComponentCommand>(std::vector{group}))->
        get_component();
    auto copy = run(editor, group, std::make_unique<InsertInstanceCommand>(
      button, artboard, make_translation(20, 100)))->get_instance();
    run(editor, copy, std::make_unique<GroupCommand>(std::vector{copy}));
    auto around = document.get(copy).m_parent;
    auto made = run(editor, around,
      std::make_unique<MakeComponentCommand>(std::vector{around}));
    auto card = made->get_component();
    auto main = made->get_main();
    auto outer = run(editor, main, std::make_unique<InsertInstanceCommand>(
      card, artboard, make_translation(200, 100)))->get_instance();
    auto get_layers = [&] (const Document& document, const NodeId& root) {
      return document.get(document.get(root).m_children.front()).m_children;
    };
    auto dot = get_layers(document, outer)[1];
    run(editor, dot,
      std::make_unique<SetOpacityCommand>(std::vector{dot}, 0.5));
    dot = get_layers(document, main)[1];
    run(editor, dot, std::make_unique<SetFillCommand>(
      std::vector{dot}, Fill(SolidFill(make_color(0, 255, 0)))));
    auto mark = get_layers(document, main)[2];
    run(editor, mark, std::make_unique<DeleteCommand>(std::vector{mark}));
    REQUIRE(get_layers(document, outer).size() == 2);
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    auto check = [&] (Document& document, Editor& editor) {
      copy = document.get(main).m_children.front();
      run(editor, copy,
        std::make_unique<ResetOverridesCommand>(std::vector{copy}));
      for(auto& root : {main, outer}) {
        auto layers = get_layers(document, root);
        REQUIRE(layers.size() == 3);
        auto resolution = resolve_reference(document.get_nodes(), layers[1]);
        auto& node =
          document.get(resolution ? resolution->m_source : layers[1]);
        REQUIRE(node.get_shape()->m_style.m_fill ==
          Fill(SolidFill(make_color(255, 0, 0))));
        REQUIRE(node.m_header.m_opacity == (root == main ? 1 : 0.5));
      }
      require_sync_maps(document);
      require_round_trip(document);
    };
    check(document, editor);
    auto reopened_editor = Editor(reopened);
    check(reopened, reopened_editor);
  }

  TEST_CASE("reset_in_nested_main_keeps_own_layers_of_groups") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto frame = Artboard();
    frame.m_frame = Rect(0, 0, 400, 300);
    auto artboard = transaction.append(NodeId(), make_header("Home"), frame);
    auto group = transaction.append(
      artboard, make_header("Icon", make_translation(20, 20)), Group());
    transaction.append(group, make_header("Background"),
      make_rectangle(80, 30, make_color(255, 0, 0)));
    auto cluster = transaction.append(group, make_header("Cluster"), Group());
    for(auto& name : {"Dot", "Mark"}) {
      transaction.append(cluster, make_header(name),
        make_rectangle(20, 10, make_color(255, 0, 0)));
    }
    transaction.commit();
    auto editor = Editor(document);
    auto run = [&] (Editor& editor, const NodeId& id, auto command) {
      editor.get_context().enclose(std::vector{id});
      editor.get_selection().select(id);
      return static_cast<const decltype(command)::element_type*>(
        editor.execute(std::move(command)));
    };
    auto wrap = [&] (const NodeId& id, const Matrix& place) {
      auto component = run(editor, id,
        std::make_unique<MakeComponentCommand>(std::vector{id}))->
          get_component();
      auto copy = run(editor, id, std::make_unique<InsertInstanceCommand>(
        component, artboard, place))->get_instance();
      run(editor, copy, std::make_unique<GroupCommand>(std::vector{copy}));
      return document.get(copy).m_parent;
    };
    auto button = wrap(group, make_translation(20, 100));
    auto around = wrap(button, make_translation(200, 20));
    auto made = run(editor, around,
      std::make_unique<MakeComponentCommand>(std::vector{around}));
    auto main = made->get_main();
    auto outer = run(editor, main, std::make_unique<InsertInstanceCommand>(
      made->get_component(), artboard, make_translation(200, 100)))->
        get_instance();
    auto get_dot = [&] (const Document& document, const NodeId& root) {
      auto button = document.get(root).m_children.front();
      auto icon = document.get(button).m_children.front();
      auto cluster = document.get(icon).m_children.back();
      return document.get(cluster).m_children.front();
    };
    auto change = [&] (Document& document, Editor& editor) {
      auto dot = get_dot(document, main);
      run(editor, dot, std::make_unique<SetFillCommand>(
        std::vector{dot}, Fill(SolidFill(make_color(0, 255, 0)))));
    };
    auto require_dots = [&] (const Document& document, const Color& color) {
      for(auto& root : {main, outer}) {
        auto id = get_dot(document, root);
        auto resolution = resolve_reference(document.get_nodes(), id);
        auto& node = document.get(resolution ? resolution->m_source : id);
        REQUIRE(node.get_shape()->m_style.m_fill == Fill(SolidFill(color)));
        REQUIRE(node.m_header.m_opacity == (root == main ? 1 : 0.5));
      }
      require_sync_maps(document);
      require_round_trip(document);
    };
    change(document, editor);
    auto dot = get_dot(document, outer);
    run(editor, dot,
      std::make_unique<SetOpacityCommand>(std::vector{dot}, 0.5));
    auto reset = [&] (Document& document, Editor& editor) {
      require_dots(document, make_color(0, 255, 0));
      auto copy = document.get(main).m_children.front();
      run(editor, copy,
        std::make_unique<ResetOverridesCommand>(std::vector{copy}));
      require_dots(document, make_color(255, 0, 0));
    };
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    auto reopened_editor = Editor(reopened);
    reset(document, editor);
    reset(reopened, reopened_editor);
    auto saved = Document();
    import_xd(XdPackage(write_xd(document)), saved);
    auto saved_editor = Editor(saved);
    change(saved, saved_editor);
    reset(saved, saved_editor);
  }

  TEST_CASE("reset_in_nested_main_keeps_own_texts") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto frame = Artboard();
    frame.m_frame = Rect(0, 0, 600, 600);
    auto artboard = transaction.append(NodeId(), make_header("Home"), frame);
    auto tag = transaction.append(
      artboard, make_header("Tag", make_translation(20, 20)), Group());
    transaction.append(tag, make_header("Background"),
      make_rectangle(80, 30, make_color(255, 0, 0)));
    auto label =
      transaction.append(tag, make_header("Label"), make_label(u"Base"));
    transaction.commit();
    auto editor = Editor(document);
    auto run = [&] (Editor& editor, const NodeId& id, auto command) {
      editor.get_context().enclose(std::vector{id});
      editor.get_selection().select(id);
      return static_cast<const decltype(command)::element_type*>(
        editor.execute(std::move(command)));
    };
    auto set_text = [&] (
        Editor& editor, const NodeId& id, const std::u16string& content) {
      run(editor, id,
        std::make_unique<EditTextCommand>(id, make_label(content)));
    };
    auto add_copy = [&] (const ComponentId& component, double y) {
      auto copy = run(editor, artboard,
        std::make_unique<InsertInstanceCommand>(
          component, artboard, make_translation(200, y)))->get_instance();
      run(editor, copy, std::make_unique<GroupCommand>(std::vector{copy}));
      return document.get(copy).m_parent;
    };
    auto make = [&] (const NodeId& id) {
      auto made = run(editor, id,
        std::make_unique<MakeComponentCommand>(std::vector{id}));
      return std::pair(made->get_component(), made->get_main());
    };
    auto component = make(tag).first;
    auto tags = std::vector{add_copy(component, 20), add_copy(component, 80),
      add_copy(component, 140)};
    run(editor, tags.front(), std::make_unique<GroupCommand>(tags));
    auto [row, row_main] = make(document.get(tags.front()).m_parent);
    auto get_child = [] (const Document& document, NodeId id,
        const std::vector<std::size_t>& path) {
      for(auto index : path) {
        id = document.get(id).m_children[index];
      }
      return id;
    };
    set_text(editor, get_child(document, row_main, {1, 0, 1}), u"Row");
    auto entry = make(add_copy(row, 220)).first;
    auto [card, main] = make(add_copy(entry, 320));
    auto copy = run(editor, main, std::make_unique<InsertInstanceCommand>(
      card, artboard, make_translation(20, 420)))->get_instance();
    set_text(editor, get_child(document, copy, {0, 0, 0, 0, 1}), u"First");
    set_text(editor, get_child(document, copy, {0, 0, 1, 0, 1}), u"Second");
    auto require_texts = [&] (
        const Document& document, const std::u16string& base) {
      auto get_texts = [&] (const NodeId& root) {
        auto texts = std::vector<std::u16string>();
        for(auto i : {0, 1, 2}) {
          auto id = get_child(
            document, root, {0, 0, static_cast<std::size_t>(i), 0, 1});
          auto resolution = resolve_reference(document.get_nodes(), id);
          texts.push_back(*document.get(
            resolution ? resolution->m_source : id).get_text()->m_content);
        }
        return texts;
      };
      REQUIRE(get_texts(main) == std::vector<std::u16string>{
        base, u"Row", base});
      REQUIRE(get_texts(copy) == std::vector<std::u16string>{
        u"First", u"Second", base});
      require_sync_maps(document);
      require_round_trip(document);
    };
    auto check = [&] (Document& document, Editor& editor) {
      require_texts(document, u"Base");
      auto target = get_child(document, main, {0, 0});
      run(editor, target,
        std::make_unique<ResetOverridesCommand>(std::vector{target}));
      require_texts(document, u"Base");
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      require_texts(reopened, u"Base");
      auto reopened_editor = Editor(reopened);
      set_text(reopened_editor, label, u"Later");
      require_texts(reopened, u"Later");
    };
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    check(document, editor);
    auto reopened_editor = Editor(reopened);
    check(reopened, reopened_editor);
  }

  TEST_CASE("reset_in_nested_main_reaches_states") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto button = transaction.append(NodeId(), make_header("Button"), Group());
    transaction.append(button, make_header("Background"),
      make_rectangle(80, 30, make_color(255, 0, 0)));
    auto icon = transaction.append(
      button, make_header("Icon", make_translation(-70, -30)), Group());
    transaction.append(icon, make_header("Plate", make_translation(70, 30)),
      make_rectangle(16, 16, make_color(0, 0, 0)));
    transaction.append(icon, make_header("Cross", make_translation(75, 35)),
      make_rectangle(6, 6, make_color(0, 0, 255)));
    auto header = make_header("Mark", make_translation(60, 5));
    header.m_is_visible = false;
    header.m_is_locked = true;
    header.m_opacity = 0.5;
    transaction.append(button, std::move(header),
      make_rectangle(8, 8, make_color(0, 255, 0)));
    auto card = transaction.append(
      NodeId(), make_header("Card", make_translation(0, 100)), Group());
    transaction.commit();
    auto editor = Editor(document);
    auto make = [&] (NodeId& group) {
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{group})));
      group = made.get_main();
      return made.get_component();
    };
    insert(editor, make(button), card);
    auto component = make(card);
    auto get_layers = [] (const Document& document, const NodeId& root) {
      auto button = document.get(root).m_children.front();
      auto icon = document.get(button).m_children[1];
      return std::vector{icon, document.get(icon).m_children[0],
        document.get(icon).m_children[1], document.get(button).m_children[2]};
    };
    auto layers = get_layers(document, card);
    for(auto i = 0; i != 3; ++i) {
      execute(editor, layers[i], std::make_unique<TranslateCommand>(
        std::vector{layers[i]}, i == 0 ? Point(70, 30) : Point(-70, -30),
        "Move"));
    }
    auto mark = std::vector{layers[3]};
    execute(
      editor, mark[0], std::make_unique<SetVisibilityCommand>(mark, true));
    execute(editor, mark[0], std::make_unique<SetLockCommand>(mark, false));
    execute(editor, mark[0], std::make_unique<SetOpacityCommand>(mark, 1));
    auto state = static_cast<const AddStateCommand&>(*editor.execute(
      std::make_unique<AddStateCommand>(
        component, "On", StateKind::NEW))).get_state();
    auto show = [&] (const NodeId& instance, const StateId& state) {
      editor.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{instance}, state));
    };
    show(card, state);
    auto cross = get_layers(document, card)[2];
    execute(editor, cross,
      std::make_unique<SetOpacityCommand>(std::vector{cross}, 0.25));
    show(card, StateId());
    auto plain = insert(editor, component, NodeId());
    auto shown = insert(editor, component, NodeId());
    show(shown, state);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    auto require_layers = [&] (const Document& document, bool is_reset) {
      auto offset = is_reset ? Point(70, 30) : Point(0, 0);
      for(auto& root : {card, plain, shown}) {
        auto layers = get_layers(document, root);
        REQUIRE(get_transform(document, layers[0]) ==
          make_translation(-offset.m_x, -offset.m_y));
        REQUIRE(get_transform(document, layers[1]) ==
          make_translation(offset.m_x, offset.m_y));
        REQUIRE(get_transform(document, layers[2]) ==
          make_translation(offset.m_x + 5, offset.m_y + 5));
        REQUIRE(find_rendered_node(document, layers[2])->
          m_header.m_opacity == (root == shown ? 0.25 : 1));
        auto& header = find_rendered_node(document, layers[3])->m_header;
        REQUIRE(header.m_is_visible == !is_reset);
        REQUIRE(header.m_is_locked == is_reset);
        REQUIRE(header.m_opacity == (is_reset ? 0.5 : 1));
      }
    };
    auto check = [&] (const Document& document, Editor& editor) {
      require_layers(document, false);
      auto target = document.get(card).m_children.front();
      execute(editor, target,
        std::make_unique<ResetOverridesCommand>(std::vector{target}));
      require_layers(document, true);
      require_sync_maps(document);
      require_round_trip(document);
      auto saved = Document();
      import_xd(XdPackage(write_xd(document)), saved);
      require_layers(saved, true);
      REQUIRE(editor.get_history().undo());
      require_layers(document, false);
      REQUIRE(editor.get_history().redo());
      require_layers(document, true);
    };
    check(document, editor);
    auto reopened_editor = Editor(reopened);
    check(reopened, reopened_editor);
  }

  TEST_CASE("reset_in_main_reaches_unlinked_state") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto tag = transaction.append(NodeId(), make_header("Tag"), Group());
    transaction.append(
      tag, make_header("Plate"), make_rectangle(40, 20, make_color(0, 0, 0)));
    transaction.append(
      tag, make_header("Edge"), make_rectangle(5, 20, make_color(0, 0, 0)));
    auto card = transaction.append(
      NodeId(), make_header("Card", make_translation(0, 100)), Group());
    transaction.commit();
    auto editor = Editor(document);
    auto make = [&] (NodeId& group) {
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{group})));
      group = made.get_main();
      return made.get_component();
    };
    insert(editor, make(tag), card);
    auto component = make(card);
    auto get_layer = [] (const Document& document, const NodeId& root,
        std::size_t index) {
      return document.get(document.get(root).m_children.front()).
        m_children[index];
    };
    auto edge = get_layer(document, card, 1);
    execute(editor, edge,
      std::make_unique<SetOpacityCommand>(std::vector{edge}, 0.5));
    editor.execute(std::make_unique<AddStateCommand>(
      component, "On", StateKind::NEW));
    auto plate = get_layer(document, card, 0);
    execute(editor, plate, std::make_unique<SetFillCommand>(
      std::vector{plate}, Fill(SolidFill(make_color(0, 126, 0)))));
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card}, StateId()));
    auto state = document.get_resources().m_components.at(component).
      m_states.front().m_tree;
    {
      auto transaction = Transaction(document);
      auto nested = document.get(state).m_children.front();
      materialize_references(document, transaction, std::vector{nested});
      auto group = *document.get(nested).get_group();
      auto& role = *group.m_component_instance;
      auto sync_map = SyncMap();
      for(auto& entry : role.m_sync_map) {
        sync_map.emplace(entry.first, generate_node_id());
      }
      role.m_sync_map = std::move(sync_map);
      role.m_overrides.m_properties.erase(get_layer(document, state, 1));
      transaction.replace_payload(nested, std::move(group));
      transaction.commit();
    }
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    auto require_layers = [&] (const Document& document, double opacity) {
      for(auto& root : {card, state}) {
        REQUIRE(find_rendered_node(document, get_layer(document, root, 1))->
          m_header.m_opacity == opacity);
      }
      REQUIRE(find_rendered_node(document, get_layer(document, state, 0))->
        get_shape()->m_style.m_fill ==
          Fill(SolidFill(make_color(0, 126, 0))));
      REQUIRE(find_rendered_node(document, get_layer(document, card, 0))->
        get_shape()->m_style.m_fill == Fill(SolidFill(make_color(0, 0, 0))));
    };
    auto check = [&] (const Document& document, Editor& editor) {
      require_layers(document, 0.5);
      auto target = document.get(card).m_children.front();
      execute(editor, target,
        std::make_unique<ResetOverridesCommand>(std::vector{target}));
      require_layers(document, 1);
      require_round_trip(document);
      auto saved = Document();
      import_xd(XdPackage(write_xd(document)), saved);
      require_layers(saved, 1);
      REQUIRE(editor.get_history().undo());
      require_layers(document, 0.5);
      REQUIRE(editor.get_history().redo());
      require_layers(document, 1);
    };
    check(document, editor);
    auto reopened_editor = Editor(reopened);
    check(reopened, reopened_editor);
  }

  TEST_CASE("nested_instance_beside_resized_stack_item") {
    auto document = Document();
    auto editor = Editor(document);
    auto tag = NodeId();
    auto card = NodeId();
    auto row = NodeId();
    {
      auto transaction = Transaction(document);
      tag = transaction.append(
        NodeId(), make_header("Tag", make_translation(0, 200)), Group());
      transaction.append(tag, make_header("Plate"),
        make_rectangle(80, 30, make_color(255, 0, 0)));
      card = transaction.append(NodeId(), make_header("Card"), Group());
      row = transaction.append(
        card, make_header("Row", make_translation(5, 5)), Group());
      transaction.commit();
    }
    auto add_cell = [&] (double x) {
      auto transaction = Transaction(document);
      auto cell = transaction.append(
        row, make_header("Cell", make_translation(x, 0)), Group());
      transaction.append(cell, make_header("Body"),
        make_rectangle(40, 30, make_color(0, 255, 0)));
      transaction.append(cell, make_header("Edge", make_translation(40, 0)),
        make_rectangle(20, 30, make_color(0, 0, 255)));
      transaction.commit();
    };
    auto make = [&] (const NodeId& id) {
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{id})));
      return std::pair(made.get_component(), made.get_main());
    };
    add_cell(175);
    auto label = insert(editor, make(tag).first, row);
    execute(editor, label, std::make_unique<TranslateCommand>(
      std::vector{label}, Point(70, 0)));
    add_cell(0);
    execute(editor, row, std::make_unique<SetStackCommand>(
      std::vector{row}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto [component, main] = make(card);
    execute(
      editor, main, std::make_unique<DeleteCommand>(std::vector{main}));
    main = static_cast<const RestoreMainComponentCommand&>(*editor.execute(
      std::make_unique<RestoreMainComponentCommand>(
        component, make_translation(0, 0)))).get_main();
    auto copy = insert(editor, component, NodeId());
    auto master =
      document.get_resources().m_components.at(component).m_master;
    for(auto& root : {main, copy}) {
      auto id = document.get(root).m_children.front();
      if(document.get(id).get_reference()) {
        REQUIRE(document.get(id).get_reference()->m_has_children);
        continue;
      }
      auto spacing = document.get(id).get_group()->m_stack->m_spacing;
      auto children = document.get(id).m_children;
      auto header = NodeHeader();
      header.m_id = id;
      auto reference = Reference(document.get(master).m_children.front());
      reference.m_has_children = true;
      auto transaction = Transaction(document);
      for(auto& child : children) {
        transaction.move(child, root, 0);
      }
      transaction.remove(id);
      transaction.insert(root, 0, header, reference);
      for(auto& child : children) {
        transaction.move(child, id, document.get(id).m_children.size());
        if(auto entry = spacing.find(child); entry != spacing.end()) {
          auto header = document.get(child).m_header;
          header.m_stack_margin = entry->second;
          transaction.replace_header(std::move(header));
        }
      }
      transaction.commit();
    }
    auto require_places = [&] (
        const Document& document, double middle, double last) {
      for(auto& root : {main, master, copy}) {
        auto& items =
          document.get(document.get(root).m_children.front()).m_children;
        REQUIRE(get_transform(document, items[1]).m_tx == middle);
        REQUIRE(get_transform(document, items[0]).m_tx == last);
      }
      require_round_trip(document);
    };
    auto check = [&] (Document& document, Editor& editor) {
      require_places(document, 70, 175);
      auto& row = document.get(document.get(main).m_children.front());
      REQUIRE(row.get_reference());
      auto edge = document.get(row.m_children.back()).m_children.back();
      execute(
        editor, edge, std::make_unique<DeleteCommand>(std::vector{edge}));
      require_places(document, 50, 155);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      require_places(reopened, 50, 155);
      REQUIRE(editor.undo());
      require_places(document, 70, 175);
      REQUIRE(editor.redo());
      require_places(document, 50, 155);
    };
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    check(document, editor);
    auto reopened_editor = Editor(reopened);
    check(reopened, reopened_editor);
  }

  TEST_CASE("partly_styled_text") {
    for(auto is_repeated : {false, true}) {
      CAPTURE(is_repeated);
      auto document = Document();
      auto transaction = Transaction(document);
      auto frame = Artboard();
      frame.m_frame = Rect(0, 0, 400, 300);
      auto artboard = transaction.append(NodeId(), make_header("Home"), frame);
      auto group = transaction.append(
        artboard, make_header("Button", make_translation(20, 20)), Group());
      auto text = transaction.append(
        group, make_header("Label"), make_label(u"One two"));
      transaction.commit();
      auto editor = Editor(document);
      if(is_repeated) {
        editor.get_selection().select(text);
        auto grid = static_cast<const RepeatGridCommand&>(*wrap(editor, text,
          std::make_unique<RepeatGridCommand>(std::vector{text}))).get_grid();
        editor.execute(std::make_unique<ResizeRepeatGridCommand>(
          grid, Size(200, 100)));
      }
      editor.get_selection().select(group);
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{group})));
      auto component = made.get_component();
      group = made.get_main();
      auto copy = static_cast<const InsertInstanceCommand&>(*editor.execute(
        std::make_unique<InsertInstanceCommand>(
          component, artboard, make_translation(200, 20)))).get_instance();
      auto find_label = [] (const Document& document, NodeId id) {
        while(!document.get(id).m_children.empty()) {
          id = document.get(id).m_children.front();
        }
        return id;
      };
      auto label = find_label(document, copy);
      auto style = TextStyleEdit();
      style.m_size = 20;
      execute(editor, label,
        std::make_unique<SetTextStyleCommand>(label, TextRange(0, 2), style));
      auto require_runs = [&] (const Document& document) {
        auto& text = *document.get(label).get_text();
        auto expected =
          document.get(find_label(document, group)).get_text()->m_base_style;
        REQUIRE(text.m_runs.size() == 2);
        REQUIRE(text.m_runs[0].m_length == 2);
        REQUIRE(text.m_runs[1].m_style == expected);
        expected.m_font.m_size = 20;
        REQUIRE(text.m_runs[0].m_style == expected);
      };
      auto change = [&] (Document& document, Editor& editor, bool is_set) {
        auto main = find_label(document, group);
        auto style = TextStyleEdit();
        style.m_is_underlined = is_set;
        execute(editor, main,
          std::make_unique<SetTextStyleCommand>(std::vector{main}, style));
        require_runs(document);
        auto fill = SolidFill(make_color(is_set ? 255 : 0, 0, 255));
        execute(editor, main,
          std::make_unique<SetFillCommand>(std::vector{main}, fill));
        require_runs(document);
        auto text = *document.get(main).get_text();
        text.m_content = Shared<std::u16string>(is_set ? u"One" : u"Another");
        text.m_runs = std::vector{
          TextRun(text.m_content->size(), text.m_base_style)};
        text.m_layout = std::nullopt;
        execute(editor, main, std::make_unique<EditTextCommand>(main, text));
        REQUIRE(*document.get(label).get_text()->m_content == *text.m_content);
        require_runs(document);
      };
      change(document, editor, true);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      REQUIRE(reopened.get(label).get_text()->m_runs ==
        document.get(label).get_text()->m_runs);
      auto reopened_editor = Editor(reopened);
      change(reopened, reopened_editor, false);
      require_round_trip(reopened);
      auto main = find_label(reopened, group);
      auto run = reopened.get(label).get_text()->m_runs.front();
      for(auto& content : {u"A", u"Another"}) {
        auto text = *reopened.get(main).get_text();
        text.m_content = Shared<std::u16string>(content);
        text.m_runs = std::vector{
          TextRun(text.m_content->size(), text.m_base_style)};
        text.m_layout = std::nullopt;
        execute(
          reopened_editor, main, std::make_unique<EditTextCommand>(main, text));
        run.m_length = text.m_content->size();
        REQUIRE(reopened.get(label).get_text()->m_runs == std::vector{run});
        require_round_trip(reopened);
      }
    }
  }

  TEST_CASE("compound_converted_in_copy") {
    auto is_nested = false;
    auto is_repeated = false;
    SUBCASE("copy") {}
    SUBCASE("nested_copy") {
      is_nested = true;
    }
    SUBCASE("repeat_grid") {
      is_repeated = true;
    }
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 900, 900);
    auto board =
      transaction.append(NodeId(), make_header("Board"), artboard);
    auto card = transaction.append(
      board, make_header("Card", make_translation(20, 20)), Group());
    transaction.append(card, make_header("Fill"),
      make_rectangle(300, 200, make_color(10, 20, 30)));
    auto first = transaction.append(
      card, make_header("First", make_translation(20, 20)),
      make_rectangle(40, 40, make_color(40, 50, 60)));
    auto second = transaction.append(
      card, make_header("Second", make_translation(40, 30)),
      make_rectangle(40, 40, make_color(40, 50, 60)));
    transaction.commit();
    auto editor = Editor(document);
    auto mark = static_cast<const BooleanCommand&>(*wrap(editor, first,
      std::make_unique<BooleanCommand>(std::vector{first, second},
        CompoundOperation::UNION, TextOutliner()))).get_compound();
    if(is_repeated) {
      auto grid = static_cast<const RepeatGridCommand&>(*wrap(editor, mark,
        std::make_unique<RepeatGridCommand>(std::vector{mark}))).get_grid();
      editor.execute(
        std::make_unique<ResizeRepeatGridCommand>(grid, Size(140, 50)));
      REQUIRE(document.get_children(grid).size() > 1);
    }
    auto make = [&] (const NodeId& node) {
      return static_cast<const MakeComponentCommand&>(*wrap(editor, node,
        std::make_unique<MakeComponentCommand>(
          std::vector{node}))).get_component();
    };
    auto insert = [&] (const ComponentId& component, Point position) {
      editor.get_context().enclose({});
      return static_cast<const InsertInstanceCommand&>(*editor.execute(
        std::make_unique<InsertInstanceCommand>(component, board,
          make_translation(position.m_x, position.m_y)))).get_instance();
    };
    auto component = make(card);
    if(is_nested) {
      component = make(insert(component, Point(450, 20)));
    }
    auto instance = insert(component, Point(20, 300));
    auto sibling = insert(component, Point(20, 600));
    auto collect = [&] (const Document& document, const NodeId& root) {
      auto marks = std::vector<NodeId>();
      auto nodes = std::vector{root};
      while(!nodes.empty()) {
        auto node = nodes.back();
        nodes.pop_back();
        auto shape = find_rendered_node(document, node)->get_shape();
        if(shape && find_rendered_header(document, node)->m_name != "Fill") {
          marks.push_back(node);
          continue;
        }
        auto& children = document.get_children(node);
        nodes.insert(nodes.end(), children.begin(), children.end());
      }
      return marks;
    };
    auto marks = collect(document, instance);
    REQUIRE(!marks.empty());
    auto before = Document();
    import_xd(XdPackage(write_xd(document)), before);
    execute(editor, marks.front(), std::make_unique<ConvertToPathCommand>(
      std::vector{marks.front()}));
    auto after = Document();
    import_xd(XdPackage(write_xd(document)), after);
    REQUIRE(editor.undo());
    require_same_file(document, before);
    REQUIRE(editor.redo());
    require_same_file(document, after);
    auto require_marks = [&] (const Document& document) {
      REQUIRE(collect(document, instance).size() == marks.size());
      for(auto& id : collect(document, instance)) {
        auto shape = find_rendered_node(document, id)->get_shape();
        REQUIRE(std::holds_alternative<PathShape>(shape->m_geometry));
        REQUIRE(document.get_children(id).empty());
      }
      for(auto& id : collect(document, sibling)) {
        auto shape = find_rendered_node(document, id)->get_shape();
        REQUIRE(std::holds_alternative<CompoundShape>(shape->m_geometry));
        REQUIRE(document.get_children(id).size() == 2);
      }
    };
    require_marks(document);
    for(auto& id : collect(document, instance)) {
      REQUIRE(find_mirrored_node(document, id).is_nil());
    }
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    REQUIRE(join(filter(find_differences(document, reopened))) == "");
    for(auto target : {&document, &reopened}) {
      auto editor = Editor(*target);
      auto main = mark;
      execute(editor, main, std::make_unique<SetOpacityCommand>(
        std::vector{main}, 0.5));
      for(auto& id : collect(*target, instance)) {
        REQUIRE(find_rendered_header(*target, id)->m_opacity == 1);
      }
      for(auto& id : collect(*target, sibling)) {
        REQUIRE(find_rendered_header(*target, id)->m_opacity == 0.5);
      }
      execute(editor, first, std::make_unique<TransformCommand>(
        std::vector{first}, make_translation(-5, -5), "Move"));
      require_marks(*target);
    }
  }

  TEST_CASE("text_converted_to_path") {
    auto is_nested = false;
    auto is_repeated = false;
    auto is_main = false;
    auto is_opened = false;
    SUBCASE("copy") {}
    SUBCASE("copy_in_opened_file") {
      is_opened = true;
    }
    SUBCASE("nested_copy") {
      is_nested = true;
    }
    SUBCASE("repeat_grid_in_copy") {
      is_repeated = true;
    }
    SUBCASE("main") {
      is_main = true;
    }
    SUBCASE("main_in_opened_file") {
      is_main = true;
      is_opened = true;
    }
    SUBCASE("main_of_nested_copy") {
      is_main = true;
      is_nested = true;
    }
    SUBCASE("repeat_grid_in_main") {
      is_main = true;
      is_repeated = true;
    }
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 900, 900);
    auto board =
      transaction.append(NodeId(), make_header("Board"), artboard);
    auto card = transaction.append(
      board, make_header("Card", make_translation(20, 20)), Group());
    transaction.append(card, make_header("Fill"),
      make_rectangle(300, 200, make_color(10, 20, 30)));
    auto title = transaction.append(card,
      make_header("Title", make_translation(20, 40)), make_label(u"Open"));
    transaction.commit();
    auto editor = Editor(document);
    if(is_repeated) {
      auto grid = static_cast<const RepeatGridCommand&>(*wrap(editor, title,
        std::make_unique<RepeatGridCommand>(std::vector{title}))).get_grid();
      editor.execute(
        std::make_unique<ResizeRepeatGridCommand>(grid, Size(140, 50)));
      REQUIRE(document.get_children(grid).size() > 1);
    }
    auto make = [&] (const NodeId& node) {
      return static_cast<const MakeComponentCommand&>(*wrap(editor, node,
        std::make_unique<MakeComponentCommand>(
          std::vector{node}))).get_component();
    };
    auto insert = [&] (const ComponentId& component, Point position) {
      editor.get_context().enclose({});
      return static_cast<const InsertInstanceCommand&>(*editor.execute(
        std::make_unique<InsertInstanceCommand>(component, board,
          make_translation(position.m_x, position.m_y)))).get_instance();
    };
    auto component = make(card);
    if(is_nested) {
      component = make(insert(component, Point(450, 20)));
    }
    auto instance = insert(component, Point(20, 300));
    auto sibling = insert(component, Point(20, 600));
    auto collect = [&] (const Document& document, const NodeId& root) {
      auto titles = std::vector<NodeId>();
      auto nodes = std::vector{root};
      while(!nodes.empty()) {
        auto node = nodes.back();
        nodes.pop_back();
        if(find_rendered_header(document, node)->m_name == "Title") {
          titles.push_back(node);
        }
        auto& children = document.get_children(node);
        nodes.insert(nodes.end(), children.begin(), children.end());
      }
      return titles;
    };
    auto opened = Document();
    import_xd(XdPackage(write_xd(document)), opened);
    auto& target = is_opened ? opened : document;
    auto count = collect(target, instance).size();
    REQUIRE(count != 0);
    auto places = std::unordered_map<NodeId, Matrix>();
    for(auto& root : {instance, sibling}) {
      for(auto& id : collect(target, root)) {
        places.emplace(id, get_transform(target, id));
      }
    }
    auto outline = Path();
    outline.move_to(Point(1, -10));
    outline.line_to(Point(30, -10));
    outline.line_to(Point(30, 0));
    outline.close();
    auto registry = CommandRegistry();
    add_path_commands(registry, [&] (const auto&) {
      return outline;
    });
    auto converter = Editor(target);
    auto converted = is_main ? title : collect(target, instance).front();
    converter.get_context().enclose(std::vector{converted});
    converter.get_selection().select(converted);
    auto before = Document();
    import_xd(XdPackage(write_xd(target)), before);
    converter.execute(registry.make(
      "object.path.convert", target, std::vector{converted}));
    REQUIRE(converter.get_selection().get_nodes() == std::vector{converted});
    auto after = Document();
    import_xd(XdPackage(write_xd(target)), after);
    REQUIRE(converter.undo());
    require_same_file(target, before);
    REQUIRE(converter.redo());
    require_same_file(target, after);
    auto require_titles = [&] (const Document& document) {
      for(auto& root : {instance, sibling}) {
        auto titles = collect(document, root);
        REQUIRE(titles.size() == count);
        for(auto& id : titles) {
          auto shape = find_rendered_node(document, id)->get_shape();
          REQUIRE(static_cast<bool>(shape) == (is_main || root == instance));
          if(shape) {
            REQUIRE(shape->m_geometry ==
              ShapeGeometry(PathShape(Shared(outline))));
            REQUIRE(get_transform(document, id) == places.at(id));
          }
        }
      }
    };
    require_titles(target);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(target)), reopened);
    REQUIRE(join(filter(find_differences(target, reopened))) == "");
    for(auto document : {&target, &reopened}) {
      auto editor = Editor(*document);
      execute(editor, title, std::make_unique<SetOpacityCommand>(
        std::vector{title}, 0.5));
      for(auto& root : {instance, sibling}) {
        for(auto& id : collect(*document, root)) {
          REQUIRE(find_rendered_header(*document, id)->m_opacity ==
            (is_main || root == sibling ? 0.5 : 1));
        }
      }
      require_titles(*document);
    }
  }

  TEST_CASE("background_fits_own_content_of_copy") {
    auto document = Document();
    auto panel = NodeId();
    auto parent = NodeId();
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(0, 0, 900, 900);
      parent = transaction.append(NodeId(), make_header("Board"), artboard);
      panel = transaction.append(parent, make_header("Panel"), Group());
      transaction.append(panel, make_header("Plate"),
        make_rectangle(64, 14, make_color(255, 0, 0)));
      transaction.append(panel, make_header("Title", make_translation(2, 2)),
        make_rectangle(60, 10, make_color(0, 255, 0)));
      transaction.append(panel, make_header("Mark", make_translation(40, 2)),
        make_rectangle(10, 10, make_color(0, 0, 255)));
      transaction.commit();
    }
    auto editor = Editor(document);
    execute(editor, panel, std::make_unique<SetPaddingCommand>(
      std::vector{panel}, true, estimate_text_bounds));
    auto& made = static_cast<const MakeComponentCommand&>(*wrap(editor, panel,
      std::make_unique<MakeComponentCommand>(std::vector{panel})));
    auto component = made.get_component();
    panel = made.get_main();
    editor.get_context().enclose({});
    auto plain = insert(editor, component, parent);
    auto hidden = insert(editor, component, parent);
    auto resized = insert(editor, component, parent);
    auto hidden_mark = find_layer(document, hidden, "Mark");
    execute(editor, hidden_mark, std::make_unique<SetVisibilityCommand>(
      std::vector{hidden_mark}, false));
    auto resized_mark = find_layer(document, resized, "Mark");
    execute(editor, resized_mark, make_bounds_command(document, resized_mark,
      Rect(0, 0, 12, 10), estimate_text_bounds));
    auto opened = Document();
    import_xd(XdPackage(write_xd(document)), opened);
    for(auto target : {&document, &opened}) {
      auto& document = *target;
      auto get_width = [&] (const Document& document, const NodeId& root) {
        return get_local_bounds(document, find_layer(document, root, "Plate"),
          BoundsType::GEOMETRY, estimate_text_bounds)->m_width;
      };
      auto require_widths = [&] (
          double main, double hidden_width, double resized_width) {
        auto reopened = Document();
        import_xd(XdPackage(write_xd(document)), reopened);
        for(auto document : {target, &reopened}) {
          REQUIRE(get_width(*document, panel) == doctest::Approx(main));
          REQUIRE(get_width(*document, plain) == doctest::Approx(main));
          REQUIRE(
            get_width(*document, hidden) == doctest::Approx(hidden_width));
          REQUIRE(
            get_width(*document, resized) == doctest::Approx(resized_width));
        }
      };
      require_widths(64, 64, 64);
      auto before = Document();
      import_xd(XdPackage(write_xd(document)), before);
      auto editor = Editor(document);
      auto mark = find_layer(document, panel, "Mark");
      auto title = find_layer(document, panel, "Title");
      execute(editor, mark, make_bounds_command(
        document, mark, Rect(0, 0, 40, 10), estimate_text_bounds));
      require_widths(82, 64, 64);
      execute(editor, mark, make_bounds_command(
        document, mark, Rect(0, 0, 50, 10), estimate_text_bounds));
      require_widths(92, 64, 64);
      execute(editor, title, make_bounds_command(
        document, title, Rect(0, 0, 70, 10), estimate_text_bounds));
      require_widths(92, 74, 74);
      execute(editor, mark, make_bounds_command(
        document, mark, Rect(0, 0, 10, 10), estimate_text_bounds));
      require_widths(74, 74, 74);
      for(auto i = 0; i != 4; ++i) {
        REQUIRE(editor.undo());
      }
      require_same_file(document, before);
      for(auto i = 0; i != 4; ++i) {
        REQUIRE(editor.redo());
      }
      require_widths(74, 74, 74);
    }
  }

  TEST_CASE("background_edited_in_nested_copy") {
    auto is_main = false;
    auto is_grouped = false;
    auto is_opened = false;
    SUBCASE("copy") {}
    SUBCASE("copy_in_opened_file") {
      is_opened = true;
    }
    SUBCASE("main") {
      is_main = true;
    }
    SUBCASE("main_in_opened_file") {
      is_main = true;
      is_opened = true;
    }
    SUBCASE("group_in_copy") {
      is_grouped = true;
    }
    SUBCASE("group_in_main") {
      is_main = true;
      is_grouped = true;
    }
    auto document = Document();
    auto key = NodeId();
    {
      auto transaction = Transaction(document);
      auto parent = is_grouped ?
        transaction.append(NodeId(), make_header("Holder"), Group()) :
        NodeId();
      key = transaction.append(parent, make_header("Key"), Group());
      transaction.append(key, make_header("Plate"),
        make_rectangle(50, 28, make_color(255, 0, 0)));
      transaction.append(key, make_header("Mark", make_translation(8, 7)),
        make_rectangle(34, 14, make_color(0, 0, 255)));
      transaction.commit();
    }
    auto editor = Editor(document);
    execute(editor, key, std::make_unique<SetPaddingCommand>(
      std::vector{key}, true, estimate_text_bounds));
    auto make = [&] (const NodeId& id) {
      return static_cast<const MakeComponentCommand&>(*wrap(editor, id,
        std::make_unique<MakeComponentCommand>(std::vector{id}))).
          get_component();
    };
    auto inner =
      make(is_grouped ? document.get(key).m_parent : key);
    editor.get_context().enclose({});
    auto nested = insert(editor, inner, NodeId());
    auto outer = make(nested);
    editor.get_context().enclose({});
    auto main = NodeId();
    document.get_nodes().for_each([&] (const auto& node) {
      auto role = get_instance_role(node);
      if(role && role->m_is_main && role->m_component == outer) {
        main = node.get_id();
      }
    });
    auto copy = insert(editor, outer, NodeId());
    auto sibling = insert(editor, outer, NodeId());
    auto opened = Document();
    import_xd(XdPackage(write_xd(document)), opened);
    auto& target = is_opened ? opened : document;
    auto require_layout = [&] (const Document& document, const NodeId& root,
        const Size& size, const Margins& padding) {
      auto plate = find_layer(document, root, "Plate");
      auto bounds = get_local_bounds(
        document, plate, BoundsType::GEOMETRY, estimate_text_bounds);
      REQUIRE(bounds->m_width == doctest::Approx(size.m_width));
      REQUIRE(bounds->m_height == doctest::Approx(size.m_height));
      auto group = find_rendered_node(document,
        document.get(plate).m_parent)->get_group();
      REQUIRE(group->m_padding->m_padding == padding);
    };
    auto require_layouts = [&] (const Document& document, const Size& size,
        const Margins& padding) {
      for(auto& root : {main, copy, sibling}) {
        if(is_main || root == copy) {
          require_layout(document, root, size, padding);
        } else {
          require_layout(document, root, Size(50, 28), Margins(7, 8, 7, 8));
        }
      }
    };
    require_layout(target, copy, Size(50, 28), Margins(7, 8, 7, 8));
    auto before = Document();
    import_xd(XdPackage(write_xd(target)), before);
    auto edit = [&] (Editor& editor, const Rect& bounds) {
      auto& document = editor.get_document();
      auto plate = find_layer(document, is_main ? main : copy, "Plate");
      execute(editor, plate, make_bounds_command(
        document, plate, bounds, estimate_text_bounds));
    };
    auto resizer = Editor(target);
    edit(resizer, Rect(0, 0, 62, 34));
    require_layouts(target, Size(62, 34), Margins(7, 20, 13, 8));
    auto after = Document();
    import_xd(XdPackage(write_xd(target)), after);
    require_layouts(after, Size(62, 34), Margins(7, 20, 13, 8));
    REQUIRE(join(filter(find_differences(target, after))) == "");
    REQUIRE(resizer.undo());
    require_same_file(target, before);
    REQUIRE(resizer.redo());
    require_same_file(target, after);
    auto reopened = Editor(after);
    edit(reopened, Rect(0, 0, 70, 30));
    require_layouts(after, Size(70, 30), Margins(7, 28, 9, 8));
    auto mark = find_layer(after, sibling, "Mark");
    execute(reopened, mark, make_bounds_command(
      after, mark, Rect(0, 0, 30, 14), estimate_text_bounds));
    auto plate = find_layer(after, is_main ? main : copy, "Plate");
    execute(reopened, plate,
      make_rotate_command(std::vector{plate}, 0.4, Point(35, 15)));
    for(auto& root : {main, copy, sibling}) {
      auto rotation =
        get_transform(after, find_layer(after, root, "Plate")).m_b;
      REQUIRE(rotation ==
        doctest::Approx(is_main || root == copy ? std::sin(0.4) : 0));
    }
  }

  TEST_CASE("layer_removed_from_group_wrapped_in_main") {
    auto document = Document();
    auto card = NodeId();
    auto item = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(NodeId(), make_header("Card"), Group());
      transaction.append(card, make_header("Base"),
        make_rectangle(90, 90, make_color(0, 0, 0)));
      item = transaction.append(card, make_header("Item"), Group());
      transaction.append(item, make_header("Dot"),
        make_rectangle(20, 20, make_color(255, 0, 0)));
      transaction.append(item, make_header("Status"),
        make_rectangle(10, 10, make_color(0, 255, 0)));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{card})));
    card = made.get_main();
    auto copy = insert(editor, made.get_component(), NodeId());
    auto dot = find_layer(document, copy, "Dot");
    execute(
      editor, dot, std::make_unique<DeleteCommand>(std::vector{dot}));
    item = document.get(card).m_children.back();
    execute(
      editor, item, std::make_unique<RepeatGridCommand>(std::vector{item}));
    auto require_removed = [&] (const Document& document) {
      REQUIRE(!find_layer(document, card, "Dot").is_nil());
      REQUIRE(find_layer(document, copy, "Dot").is_nil());
      auto status = find_layer(document, copy, "Status");
      REQUIRE(!status.is_nil());
      auto& overrides =
        get_instance_role(document.get(copy))->m_overrides;
      REQUIRE(overrides.m_removed.size() == 1);
      REQUIRE(overrides.m_owners.at(overrides.m_removed.front()) ==
        document.get(status).m_parent);
    };
    require_removed(document);
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    require_removed(reopened);
  }

  TEST_CASE("state_left_by_copy") {
    auto document = Document();
    auto icon = NodeId();
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(NodeId(), make_header("Icon"), Group());
      transaction.append(icon, make_header("Pin"),
        make_rectangle(9, 9, make_color(0, 0, 0)));
      transaction.append(icon, make_header("Dot"),
        make_rectangle(4, 4, make_color(255, 0, 0)));
      card = transaction.append(
        NodeId(), make_header("Card", make_translation(0, 100)), Group());
      transaction.append(card, make_header("Base"),
        make_rectangle(90, 60, make_color(0, 0, 255)));
      transaction.append(card, make_header("Label"), make_label(u"Time"));
      auto tools = transaction.append(
        card, make_header("Tools", make_translation(5, 30)), Group());
      for(auto i : {1, 2}) {
        transaction.append(tools, make_header("Tool " + std::to_string(i),
          make_translation(12 * i, 0)),
          make_rectangle(8, 8, make_color(0, 255, 0)));
      }
      transaction.commit();
    }
    auto editor = Editor(document);
    auto inner = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{icon}))).
      get_component();
    editor.execute(std::make_unique<InsertInstanceCommand>(
      inner, card, make_translation(60, 30)));
    auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{card})));
    auto component = made.get_component();
    auto main = made.get_main();
    auto state = static_cast<const AddStateCommand&>(*editor.execute(
      std::make_unique<AddStateCommand>(component, "On", StateKind::NEW))).
      get_state();
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{main}, StateId()));
    auto copy = insert(editor, component, NodeId());
    for(auto& name : {"Tool 1", "Dot"}) {
      auto layer = find_layer(document, copy, name);
      execute(
        editor, layer, std::make_unique<DeleteCommand>(std::vector{layer}));
    }
    auto nested = find_layer(document, copy, "Icon");
    execute(editor, nested, std::make_unique<InsertNodeCommand>("Rectangle",
      nested, make_header("Star", make_translation(9, 3)),
      make_rectangle(4, 4, make_color(255, 255, 0))));
    auto label = find_layer(document, copy, "Label");
    execute(editor, label,
      std::make_unique<EditTextCommand>(label, make_label(u"Price")));
    auto take = [&] (const Document& document) {
      auto nodes = std::vector<Node>();
      auto pending = std::vector{copy};
      while(!pending.empty()) {
        auto node = document.get(pending.back());
        pending.pop_back();
        pending.insert(
          pending.end(), node.m_children.begin(), node.m_children.end());
        if(node.get_id() == copy) {
          auto group = *node.get_group();
          group.m_component_instance->m_states.clear();
          node.m_payload = group;
        }
        nodes.push_back(std::move(node));
      }
      return nodes;
    };
    auto original = Document();
    import_xd(XdPackage(write_xd(document)), original);
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{copy}, state));
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    REQUIRE(
      get_instance_role(reopened.get(copy))->m_states.size() == 1);
    REQUIRE(!find_layer(reopened, copy, "Tool 1").is_nil());
    auto next = Editor(reopened);
    next.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{copy}, StateId()));
    REQUIRE(take(reopened) == take(original));
    require_round_trip(reopened);
  }

  TEST_CASE("nested_layers_changed_in_state_left_by_copy") {
    auto document = Document();
    auto editor = Editor(document);
    auto card = build_card(document, editor);
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card.m_card}, StateId()));
    auto inner =
      get_instance_role(document.get(card.m_button))->m_component;
    auto state = static_cast<const AddStateCommand&>(*editor.execute(
      std::make_unique<AddStateCommand>(inner, "Hover", StateKind::NEW))).
      get_state();
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card.m_button}, StateId()));
    auto copy = insert(editor, card.m_component, NodeId());
    auto label = find_layer(document, copy, "Label");
    execute(editor, label,
      std::make_unique<EditTextCommand>(label, make_label(u"Cancel")));
    auto show = [&] (Document& document, Editor& editor,
        const StateId& state) {
      auto nested = document.get(copy).m_children.back();
      execute(editor, nested, std::make_unique<SetInstanceStateCommand>(
        std::vector{nested}, state));
    };
    show(document, editor, state);
    auto nested = document.get(card.m_card).m_children.back();
    execute(editor, nested, std::make_unique<InsertNodeCommand>("Rectangle",
      nested, make_header("Star"),
      make_rectangle(4, 4, make_color(255, 255, 0))));
    auto background = find_layer(document, nested, "Background");
    execute(editor, background,
      std::make_unique<DeleteCommand>(std::vector{background}));
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    auto reopened_editor = Editor(reopened);
    show(reopened, reopened_editor, StateId());
    REQUIRE(!find_layer(reopened, copy, "Star").is_nil());
    REQUIRE(find_layer(reopened, copy, "Background").is_nil());
    REQUIRE(*find_rendered_node(reopened, find_layer(
      reopened, copy, "Label"))->get_text()->m_content == u"Cancel");
  }

  TEST_CASE("layer_back_after_unwrapping") {
    auto document = Document();
    auto editor = Editor(document);
    auto card = build_card(document, editor);
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card.m_card}, StateId()));
    auto copy = insert(editor, card.m_component, NodeId());
    auto edge = find_layer(document, copy, "Edge");
    execute(
      editor, edge, std::make_unique<DeleteCommand>(std::vector{edge}));
    auto main_edge = find_layer(document, card.m_card, "Edge");
    wrap(editor, main_edge,
      std::make_unique<RepeatGridCommand>(std::vector{main_edge}));
    auto grid = document.get(card.m_card).m_children.front();
    editor.execute(std::make_unique<UngroupGridCommand>(std::vector{grid}));
    REQUIRE(!find_layer(document, copy, "Edge").is_nil());
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    auto next = Editor(reopened);
    for(auto& state : {card.m_state, StateId()}) {
      next.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{copy}, state));
      REQUIRE(!find_layer(reopened, copy, "Edge").is_nil());
    }
    require_round_trip(reopened);
  }

  TEST_CASE("deleted") {
    auto document = Document();
    auto group = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(NodeId(), make_header("Card"), Group());
      transaction.append(group, make_header("Fill"),
        make_rectangle(40, 40, make_color(10, 20, 30)));
      transaction.append(group, make_header("Label"), make_label(u"Card"));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto make = editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{group}));
    auto inner =
      static_cast<const MakeComponentCommand&>(*make).get_component();
    group = static_cast<const MakeComponentCommand&>(*make).get_main();
    auto nested = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(inner, NodeId(),
        make_translation(100, 0)))).get_instance();
    make = editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{nested}));
    auto outer =
      static_cast<const MakeComponentCommand&>(*make).get_component();
    auto outer_instance = static_cast<const InsertInstanceCommand&>(
      *editor.execute(std::make_unique<InsertInstanceCommand>(outer, NodeId(),
        make_translation(300, 0)))).get_instance();
    editor.get_selection().select(group);
    editor.execute(std::make_unique<DeleteComponentsCommand>(
      std::vector{inner}, editor.get_selection().get_nodes()));
    REQUIRE(!document.find(group));
    auto converted = editor.get_selection().get_primary();
    REQUIRE(!converted.is_nil());
    REQUIRE(converted != group);
    REQUIRE(!get_instance_role(document.get(converted)));
    auto outer_master =
      document.get_resources().m_components.at(outer).m_master;
    auto copy = document.get(outer_instance).m_children.front();
    auto resolution = resolve_reference(document.get_nodes(), copy);
    REQUIRE(resolution);
    REQUIRE(resolution->m_source ==
      document.get(outer_master).m_children.front());
    require_round_trip(document);
    auto imported = Document();
    import_xd(XdPackage(write_xd(document)), imported);
    REQUIRE(imported.find(converted));
    REQUIRE(!imported.find(group));
    REQUIRE(resolve_reference(imported.get_nodes(), copy));
    REQUIRE(editor.undo());
    REQUIRE(document.find(group));
    REQUIRE(get_instance_role(document.get(group))->m_component == inner);
    REQUIRE(!document.find(converted));
  }

  TEST_CASE("stack_background_smaller_than_content") {
    auto document = Document();
    auto editor = Editor(document);
    auto box = NodeId();
    {
      auto transaction = Transaction(document);
      box = transaction.append(NodeId(), make_header("Box"), Group());
      auto button =
        transaction.append(box, make_header("Button"), Group());
      transaction.append(button, make_header("Arrow", make_translation(9, 5)),
        make_rectangle(6, 6, make_color(255, 0, 0)));
      transaction.append(button, make_header("Area"),
        make_rectangle(25, 16, make_color(0, 0, 255)));
      transaction.commit();
    }
    auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{box})));
    auto main = made.get_main();
    auto copy = insert(editor, made.get_component(), NodeId());
    auto require_boxes = [&] (const Document& document, const Rect& arrow,
        const Rect& area) {
      for(auto& root : {main, copy}) {
        for(auto& [name, expected] :
            {std::pair(std::string("Arrow"), arrow),
              std::pair(std::string("Area"), area)}) {
          CAPTURE(name);
          auto layer = find_layer(document, root, name);
          REQUIRE(*get_bounds(document, layer,
            *invert(get_world_transform(document, root)) *
              get_world_transform(document, layer)) == expected);
        }
      }
    };
    auto arrow = Rect(9, 5, 6, 6);
    auto area = Rect(0, 0, 25, 16);
    require_boxes(document, arrow, area);
    auto button = find_layer(document, main, "Button");
    execute(editor, button, std::make_unique<SetStackCommand>(
      std::vector{button}, Orientation::VERTICAL, estimate_text_bounds));
    require_boxes(document, arrow, area);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    for(auto& root : {main, copy}) {
      auto group = find_rendered_node(
        reopened, find_layer(reopened, root, "Button"));
      REQUIRE(group->get_group()->m_stack->m_padding ==
        Margins(-5, -10, -5, -9));
    }
    require_boxes(reopened, arrow, area);
    REQUIRE(join(filter(find_differences(document, reopened))) == "");
    for(auto opened : {&document, &reopened}) {
      auto editor = Editor(*opened);
      auto resize = [&] (double height) {
        auto layer = find_layer(*opened, main, "Area");
        auto bounds = *get_bounds(
          *opened, layer, get_world_transform(*opened, layer));
        execute(editor, layer, std::make_unique<TransformCommand>(
          std::vector{layer}, make_rect_mapping(bounds,
            Rect(bounds.m_x, bounds.m_y, bounds.m_width, height)), "Resize"));
      };
      resize(30);
      require_boxes(*opened, Rect(9, 5, 6, 20), Rect(0, 0, 25, 30));
      resize(8);
      require_boxes(*opened, Rect(9, 5, 6, 1), Rect(0, 0, 25, 8));
      resize(16);
      require_boxes(*opened, arrow, area);
      auto stack = find_layer(*opened, main, "Button");
      execute(editor, stack, std::make_unique<InsertNodeCommand>("Rectangle",
        stack, make_header("Above"),
        make_rectangle(25, 10, make_color(0, 255, 0))));
      require_boxes(*opened, Rect(9, 5, 6, 26), Rect(0, 20, 25, 16));
      for(auto i = 0; i != 4; ++i) {
        REQUIRE(editor.undo());
      }
      require_boxes(*opened, arrow, area);
    }
  }

  TEST_CASE("stacked_scroll_bars_of_own_length") {
    for(auto& [orientation, copy_orientation, has_buttons] : {
        std::tuple(Orientation::VERTICAL, Orientation::VERTICAL, false),
        std::tuple(Orientation::HORIZONTAL, Orientation::HORIZONTAL, false),
        std::tuple(Orientation::VERTICAL, Orientation::HORIZONTAL, false),
        std::tuple(Orientation::VERTICAL, Orientation::VERTICAL, true),
        std::tuple(Orientation::HORIZONTAL, Orientation::HORIZONTAL, true)}) {
      CAPTURE(static_cast<int>(orientation));
      CAPTURE(static_cast<int>(copy_orientation));
      CAPTURE(has_buttons);
      auto make_bar = [] (Orientation orientation, double start, double size) {
        return orientation == Orientation::VERTICAL ?
          Rect(0, start, 6, size) : Rect(start, 0, size, 6);
      };
      auto document = Document();
      auto editor = Editor(document);
      auto region = NodeId();
      {
        auto transaction = Transaction(document);
        region = transaction.append(NodeId(), make_header("Region"), Group());
        auto bar = transaction.append(region, make_header("Bar"), Group());
        auto append = [&] (const std::string& name, double start, double size) {
          auto bounds = make_bar(orientation, start, size);
          transaction.append(bar,
            make_header(name, make_translation(bounds.m_x, bounds.m_y)),
            make_rectangle(
              bounds.m_width, bounds.m_height, make_color(0, 0, 255)));
        };
        append("Track", 0, 316);
        if(has_buttons) {
          append("First", 0, 10);
        }
        append("Thumb", 60, 50);
        if(has_buttons) {
          append("Last", 306, 10);
        }
        transaction.commit();
      }
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{region})));
      auto main = made.get_main();
      auto copy = insert(editor, made.get_component(), NodeId());
      auto get_place = [] (const Document& document, const NodeId& root,
          const std::string& name) {
        auto layer = find_layer(document, root, name);
        return *get_bounds(document, layer,
          *invert(get_world_transform(document, root)) *
            get_world_transform(document, layer));
      };
      auto resize = [&] (const std::string& name, double start, double size) {
        auto layer = find_layer(document, copy, name);
        auto bounds =
          *get_bounds(document, layer, get_world_transform(document, layer));
        execute(editor, layer, std::make_unique<TransformCommand>(
          std::vector{layer}, make_rect_mapping(bounds,
            make_bar(copy_orientation, start, size)), "Resize"));
      };
      resize("Track", 0, 538);
      if(orientation != copy_orientation) {
        resize("Thumb", 60, 50);
      }
      if(has_buttons) {
        resize("Last", 528, 10);
      }
      auto require_places = [&] (const Document& document, double thumb) {
        REQUIRE(get_place(document, main, "Track") ==
          make_bar(orientation, 0, 316));
        REQUIRE(get_place(document, copy, "Track") ==
          make_bar(copy_orientation, 0, 538));
        REQUIRE(get_place(document, copy, "Thumb") ==
          make_bar(copy_orientation, thumb, 50));
        if(has_buttons) {
          REQUIRE(get_place(document, copy, "First") ==
            make_bar(copy_orientation, 0, 10));
          REQUIRE(get_place(document, copy, "Last") ==
            make_bar(copy_orientation, 528, 10));
        }
      };
      require_places(document, 60);
      auto bar = find_layer(document, main, "Bar");
      execute(editor, bar, std::make_unique<SetStackCommand>(
        std::vector{bar}, orientation, estimate_text_bounds));
      require_places(document, 60);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      require_places(reopened, 60);
      REQUIRE(join(filter(find_differences(document, reopened))) == "");
      REQUIRE(editor.undo());
      require_places(document, 60);
      REQUIRE(editor.redo());
      require_places(document, 60);
      auto track = find_layer(document, main, "Track");
      auto color = make_color(255, 0, 0);
      execute(editor, track, std::make_unique<SetFillCommand>(
        std::vector{track}, Fill(SolidFill(color))));
      require_places(document, 60);
      auto filled = find_rendered_node(
        document, find_layer(document, copy, "Track"));
      REQUIRE(
        filled->get_shape()->m_style.m_fill == Fill(SolidFill(color)));
      if(has_buttons) {
        auto last = find_layer(document, main, "Last");
        auto length = get_place(document, copy, "Track");
        auto button = get_place(document, copy, "Last");
        execute(editor, last, std::make_unique<TranslateCommand>(
          std::vector{last}, orientation == Orientation::VERTICAL ?
            Point(0, -4) : Point(-4, 0)));
        REQUIRE(get_place(document, copy, "Track") == length);
        REQUIRE(get_place(document, copy, "Last") == button);
      }
      auto saved = Document();
      import_xd(XdPackage(write_xd(document)), saved);
      REQUIRE(join(filter(find_differences(document, saved))) == "");
      REQUIRE(get_place(saved, copy, "Track") ==
        get_place(document, copy, "Track"));
    }
  }

  TEST_CASE("padding_of_background_smaller_than_content") {
    auto document = Document();
    auto editor = Editor(document);
    auto box = NodeId();
    {
      auto transaction = Transaction(document);
      box = transaction.append(NodeId(), make_header("Box"), Group());
      auto button =
        transaction.append(box, make_header("Button"), Group());
      transaction.append(button, make_header("Arrow", make_translation(9, 5)),
        make_rectangle(6, 6, make_color(255, 0, 0)));
      transaction.append(button, make_header("Area"),
        make_rectangle(25, 16, make_color(0, 0, 255)));
      transaction.commit();
    }
    auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{box})));
    auto main = made.get_main();
    auto copy = insert(editor, made.get_component(), NodeId());
    auto button = find_layer(document, main, "Button");
    execute(editor, button, std::make_unique<SetPaddingCommand>(
      std::vector{button}, true, estimate_text_bounds));
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    for(auto opened : {&document, &reopened}) {
      for(auto& root : {main, copy}) {
        auto group = find_rendered_node(
          *opened, find_layer(*opened, root, "Button"));
        REQUIRE(group->get_group()->m_padding->m_padding ==
          Margins(-5, -10, -5, -9));
        for(auto& [name, expected] :
            {std::pair(std::string("Arrow"), Rect(9, 5, 6, 6)),
              std::pair(std::string("Area"), Rect(0, 0, 25, 16))}) {
          CAPTURE(name);
          auto layer = find_layer(*opened, root, name);
          REQUIRE(*get_bounds(*opened, layer,
            *invert(get_world_transform(*opened, root)) *
              get_world_transform(*opened, layer)) == expected);
        }
      }
    }
    REQUIRE(join(filter(find_differences(document, reopened))) == "");
  }

  TEST_CASE("stacks_kept_by_making_component") {
    for(auto name : {"Middle", "Stack", "Holder"}) {
      CAPTURE(name);
      auto document = Document();
      auto editor = Editor(document);
      auto holder = NodeId();
      auto neighbour = NodeId();
      {
        auto transaction = Transaction(document);
        holder = transaction.append(NodeId(), make_header("Holder"), Group());
        auto stack = transaction.append(holder,
          make_header("Stack", make_translation(10, 10)), Group());
        auto group = Group();
        group.m_stack = Stack();
        group.m_stack->m_orientation = Orientation::VERTICAL;
        auto position = 60;
        for(auto item : {"Last", "Middle", "First"}) {
          auto padded = Group();
          padded.m_padding = Padding(Margins(2, 2, 2, 2), true, true);
          auto id = transaction.append(stack,
            make_header(item, make_translation(0, position)),
            std::move(padded));
          auto background = make_header("Background");
          background.m_is_visible = false;
          transaction.append(id, std::move(background),
            make_rectangle(26, 22, make_color(200, 200, 200)));
          transaction.append(id, make_header("Swatch", make_translation(2, 2)),
            make_rectangle(22, 18, make_color(255, 0, 0)));
          group.m_stack->m_spacing.emplace(id, 0);
          neighbour = id;
          position -= 22;
        }
        transaction.replace_payload(stack, std::move(group));
        transaction.append(holder, make_header("Below",
          make_translation(0, 120)), make_rectangle(40, 4, Color()));
        transaction.commit();
      }
      auto get_boxes = [&] (const Document& document) {
        auto boxes = std::vector<Rect>();
        for(auto item : {"First", "Middle", "Last"}) {
          auto swatch = find_layer(document,
            find_layer(document, document.get_children(NodeId()).front(), item),
            "Swatch");
          boxes.push_back(*get_bounds(
            document, swatch, get_world_transform(document, swatch)));
        }
        return boxes;
      };
      auto expected = get_boxes(document);
      auto nudge = [&] {
        execute(editor, neighbour, std::make_unique<TranslateCommand>(
          std::vector{neighbour}, Point(3, 0)));
        auto boxes = get_boxes(document);
        REQUIRE(editor.undo());
        return boxes;
      };
      auto nudged = nudge();
      REQUIRE(nudged != expected);
      REQUIRE(get_boxes(document) == expected);
      auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
        std::make_unique<MakeComponentCommand>(
          std::vector{find_layer(document, holder, name)})));
      auto component = made.get_component();
      REQUIRE(get_boxes(document) == expected);
      auto swatch = find_layer(document,
        document.get_resources().m_components.at(component).m_master,
        "Swatch");
      auto main_swatch = find_layer(document, made.get_main(), "Swatch");
      auto get_place = [&] (const NodeId& root, const NodeId& id) {
        return *invert(get_world_transform(document, root)) *
          get_world_transform(document, id);
      };
      REQUIRE(get_place(
        document.get_resources().m_components.at(component).m_master, swatch) ==
          get_place(made.get_main(), main_swatch));
      REQUIRE(nudge() == nudged);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      REQUIRE(get_boxes(reopened) == expected);
      REQUIRE(editor.undo());
      REQUIRE(get_boxes(document) == expected);
      REQUIRE(editor.redo());
      REQUIRE(get_boxes(document) == expected);
    }
  }

  TEST_CASE("own_stroke_before_first_stroke_of_main") {
    auto document = Document();
    auto editor = Editor(document);
    auto card = build_card(document, editor);
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card.m_card}, StateId()));
    auto copy = insert(editor, card.m_component, NodeId());
    auto plain = insert(editor, card.m_component, NodeId());
    auto edge = find_layer(document, card.m_card, "Edge");
    auto own_edge = find_layer(document, copy, "Edge");
    auto edit = StrokeEdit();
    edit.m_color = make_color(255, 0, 0);
    edit.m_width = 5;
    edit.m_dashes = std::vector{4.0, 2.0};
    execute(editor, own_edge,
      std::make_unique<SetStrokeCommand>(std::vector{own_edge}, edit));
    auto own_stroke =
      find_rendered_node(document, own_edge)->get_shape()->m_style.m_stroke;
    REQUIRE(own_stroke->m_width == 5);
    REQUIRE(own_stroke->m_dashes == std::vector{4.0, 2.0});
    edit = StrokeEdit();
    edit.m_color = make_color(0, 0, 255);
    execute(editor, edge,
      std::make_unique<SetStrokeCommand>(std::vector{edge}, edit));
    auto get_stroke = [&] (const Document& document, const NodeId& id) {
      return *find_rendered_node(document, id)->get_shape()->m_style.m_stroke;
    };
    REQUIRE(get_stroke(document, edge).m_width == 1);
    REQUIRE(get_stroke(document, find_layer(document, plain, "Edge")) ==
      get_stroke(document, edge));
    REQUIRE(get_stroke(document, own_edge) == *own_stroke);
    REQUIRE(editor.undo());
    REQUIRE(get_stroke(document, own_edge) == *own_stroke);
    REQUIRE(editor.redo());
    REQUIRE(get_stroke(document, own_edge) == *own_stroke);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    REQUIRE(get_stroke(reopened, own_edge) == *own_stroke);
    auto next = Editor(reopened);
    edit = StrokeEdit();
    edit.m_width = 3;
    edit.m_dashes = std::vector{1.0};
    execute(next, edge,
      std::make_unique<SetStrokeCommand>(std::vector{edge}, edit));
    REQUIRE(get_stroke(reopened, edge).m_width == 3);
    REQUIRE(get_stroke(reopened, find_layer(reopened, plain, "Edge")) ==
      get_stroke(reopened, edge));
    REQUIRE(get_stroke(reopened, own_edge) == *own_stroke);
  }

  TEST_CASE("layer_repeated_in_copy") {
    auto document = Document();
    auto editor = Editor(document);
    auto card = build_card(document, editor);
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card.m_card}, StateId()));
    auto copy = insert(editor, card.m_component, NodeId());
    auto edge = find_layer(document, copy, "Edge");
    execute(editor, edge,
      std::make_unique<SetOpacityCommand>(std::vector{edge}, 0.5));
    auto repeated = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto group = *document.get(copy).get_group();
      auto& sync_map = group.m_component_instance->m_sync_map;
      for(auto i = 0; i != 5; ++i) {
        auto header = document.get(edge).m_header;
        header.m_id = generate_node_id();
        repeated.push_back(transaction.insert(
          copy, 1, header, document.get(edge).m_payload));
        sync_map.emplace(repeated.back(), sync_map.at(edge));
      }
      transaction.replace_payload(copy, group);
      transaction.commit();
    }
    std::ranges::sort(repeated);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    auto& role = *get_instance_role(reopened.get(copy));
    REQUIRE(role.m_sync_map.contains(edge));
    REQUIRE(role.m_overrides.m_added == repeated);
    require_round_trip(reopened);
    auto next = Editor(reopened);
    auto main_edge = find_layer(reopened, card.m_card, "Edge");
    auto fill = Fill(SolidFill(make_color(0, 0, 255)));
    execute(next, main_edge,
      std::make_unique<SetFillCommand>(std::vector{main_edge}, fill));
    auto get_fill = [&] (const NodeId& id) {
      return reopened.get(id).get_shape()->m_style.m_fill;
    };
    REQUIRE(get_fill(edge) == fill);
    for(auto& id : repeated) {
      REQUIRE(get_fill(id) == Fill(SolidFill(make_color(0, 0, 0))));
    }
  }

  TEST_CASE("mask_shape_moved_in_copy") {
    for(auto is_reopened : {false, true}) {
      CAPTURE(is_reopened);
      auto built = Document();
      auto card = build_photo_card(built);
      auto opened = Document();
      import_xd(XdPackage(write_xd(built)), opened);
      auto& document = is_reopened ? opened : built;
      auto places = get_window_places(document, card);
      REQUIRE(places[2] == Point(152, 22));
      auto own_window = find_layer(document, card.m_copies[2], "Window");
      auto before = Document();
      import_xd(XdPackage(write_xd(document)), before);
      auto editor = Editor(document);
      auto photo = find_layer(document, card.m_main, "Photo");
      wrap(editor, photo, make_mask_command(document,
        {photo, find_layer(document, card.m_main, "Window")},
        estimate_text_bounds));
      REQUIRE(get_window_places(document, card) == places);
      auto& role = *get_instance_role(document.get(card.m_copies[2]));
      REQUIRE(role.m_sync_map.contains(own_window));
      REQUIRE(role.m_overrides.m_properties.at(own_window) ==
        std::vector<std::string>{"transform"});
      require_round_trip(document);
      auto plate = find_layer(document, card.m_copies[2], "Plate");
      execute(editor, plate,
        std::make_unique<DeleteCommand>(std::vector{plate}));
      REQUIRE(get_instance_role(document.get(card.m_copies[2]))->
        m_sync_map.contains(own_window));
      require_round_trip(document);
      REQUIRE(editor.undo());
      REQUIRE(editor.undo());
      REQUIRE(get_window_places(document, card) == places);
      require_same_file(document, before);
    }
  }

  TEST_CASE("mask_ungrouped_in_main") {
    for(auto is_reopened : {false, true}) {
      CAPTURE(is_reopened);
      auto built = Document();
      auto card = build_photo_card(built);
      auto places = get_window_places(built, card);
      auto builder = Editor(built);
      auto photo = find_layer(built, card.m_main, "Photo");
      wrap(builder, photo, make_mask_command(built,
        {photo, find_layer(built, card.m_main, "Window")},
        estimate_text_bounds));
      auto opened = Document();
      import_xd(XdPackage(write_xd(built)), opened);
      auto& document = is_reopened ? opened : built;
      auto editor = Editor(document);
      auto group =
        document.get(find_layer(document, card.m_main, "Photo")).m_parent;
      editor.execute(std::make_unique<UngroupCommand>(
        std::vector{group}, "Ungroup Mask", estimate_text_bounds));
      auto require_ungrouped = [&] (const Document& document) {
        for(auto& copy : card.m_copies) {
          REQUIRE(document.get(copy).m_children.size() == 3);
          REQUIRE(!find_layer(document, copy, "Window").is_nil());
        }
        REQUIRE(get_window_places(document, card) == places);
      };
      require_ungrouped(document);
      require_round_trip(document);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      require_ungrouped(reopened);
      auto next = Editor(reopened);
      auto window = find_layer(reopened, card.m_main, "Window");
      execute(next, window, std::make_unique<TranslateCommand>(
        std::vector{window}, Point(3, 4)));
      auto moved = get_window_places(reopened, card);
      REQUIRE(moved[0] == Point(143, 19));
      REQUIRE(moved[1] == Point(143, 19));
      REQUIRE(moved[2] == places[2]);
      REQUIRE(editor.undo());
      REQUIRE(find_layer(document, card.m_main, "Window").is_nil());
      REQUIRE(get_window_places(document, card) == places);
    }
  }

  TEST_CASE("boolean_mask_in_main") {
    for(auto is_reopened : {false, true}) {
      CAPTURE(is_reopened);
      auto built = Document();
      auto card = build_photo_card(built, true);
      auto own_left = find_layer(built, card.m_copies[2], "Left");
      {
        auto builder = Editor(built);
        execute(builder, own_left, std::make_unique<TranslateCommand>(
          std::vector{own_left}, Point(0, 9)));
      }
      auto opened = Document();
      import_xd(XdPackage(write_xd(built)), opened);
      auto& document = is_reopened ? opened : built;
      auto before = Document();
      import_xd(XdPackage(write_xd(document)), before);
      auto places = get_window_places(document, card);
      auto get_boxes = [&] (const Document& document) {
        auto roots = card.m_copies;
        roots.push_back(card.m_main);
        auto boxes = std::vector<Rect>();
        for(auto& root : roots) {
          auto window = find_layer(document, root, "Window");
          auto geometry = ShapeGeometry();
          auto place = Matrix();
          if(window.is_nil()) {
            auto group =
              document.get(find_layer(document, root, "Photo")).m_parent;
            auto& mask = find_rendered_node(document, group)->get_group()->
              m_mask->m_shapes.front();
            geometry = mask.m_geometry;
            place = get_world_transform(document, group) * mask.m_transform;
          } else {
            geometry =
              find_rendered_node(document, window)->get_shape()->m_geometry;
            place = get_world_transform(document, window);
          }
          boxes.push_back(get_bounds(transform(to_path(geometry), place)));
        }
        return boxes;
      };
      auto boxes = get_boxes(document);
      auto editor = Editor(document);
      auto photo = find_layer(document, card.m_main, "Photo");
      wrap(editor, photo, make_mask_command(document,
        {photo, find_layer(document, card.m_main, "Window")},
        estimate_text_bounds));
      REQUIRE(find_layer(document, card.m_main, "Window").is_nil());
      REQUIRE(get_window_places(document, card) == places);
      REQUIRE(get_boxes(document) == boxes);
      auto get_layers = [&] (const Document& document, const NodeId& root) {
        auto group =
          document.get(find_layer(document, root, "Photo")).m_parent;
        return get_ids(find_rendered_node(document, group)->get_group()->
          m_mask->m_shapes.front().m_layers);
      };
      REQUIRE(get_layers(document, card.m_main).size() == 2);
      REQUIRE(get_layers(document, card.m_copies[2]).front() == own_left);
      REQUIRE(get_layers(document, card.m_copies[2]).size() == 2);
      require_round_trip(document);
      auto masked = Document();
      import_xd(XdPackage(write_xd(document)), masked);
      REQUIRE(get_boxes(masked) == boxes);
      auto next = Editor(masked);
      auto group =
        masked.get(find_layer(masked, card.m_main, "Photo")).m_parent;
      next.execute(std::make_unique<UngroupCommand>(
        std::vector{group}, "Ungroup Mask", estimate_text_bounds));
      REQUIRE(get_boxes(masked) == boxes);
      for(auto& copy : card.m_copies) {
        REQUIRE(!find_layer(masked, copy, "Left").is_nil());
        REQUIRE(!find_layer(masked, copy, "Right").is_nil());
      }
      require_round_trip(masked);
      auto right = find_layer(masked, card.m_main, "Right");
      execute(next, right, std::make_unique<TranslateCommand>(
        std::vector{right}, Point(5, 0)));
      auto widened = get_boxes(masked);
      for(auto i = std::size_t(0); i != boxes.size(); ++i) {
        REQUIRE(widened[i].m_width ==
          doctest::Approx(boxes[i].m_width + 5));
      }
      REQUIRE(editor.undo());
      require_same_file(document, before);
      REQUIRE(editor.redo());
      REQUIRE(get_boxes(document) == boxes);
    }
  }

  TEST_CASE("stroke_turned_on_in_copy") {
    auto document = Document();
    auto editor = Editor(document);
    auto card = build_card(document, editor);
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card.m_card}, StateId()));
    auto copy = insert(editor, card.m_component, NodeId());
    auto edge = find_layer(document, card.m_card, "Edge");
    auto own_edge = find_layer(document, copy, "Edge");
    auto set_enabled = [&] (Editor& editor, const NodeId& id, bool is_enabled) {
      auto edit = StrokeEdit();
      edit.m_is_enabled = is_enabled;
      execute(editor, id,
        std::make_unique<SetStrokeCommand>(std::vector{id}, edit));
    };
    set_enabled(editor, own_edge, true);
    auto require_own = [&] (const Document& document) {
      REQUIRE(is_property_overridden(document, own_edge, "strokeEnabled"));
      REQUIRE(find_rendered_node(document, own_edge)->get_shape()->m_style.
        m_stroke->m_is_enabled);
    };
    require_own(document);
    require_round_trip(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    auto next = Editor(reopened);
    for(auto shown : {&editor, &next}) {
      set_enabled(*shown, edge, true);
      set_enabled(*shown, edge, false);
    }
    require_own(document);
    require_own(reopened);
  }

  TEST_CASE("own_text_in_state_left_by_copy") {
    auto document = Document();
    auto editor = Editor(document);
    auto card = build_card(document, editor);
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card.m_card}, StateId()));
    auto inner =
      get_instance_role(document.get(card.m_button))->m_component;
    auto state = static_cast<const AddStateCommand&>(*editor.execute(
      std::make_unique<AddStateCommand>(inner, "Hover", StateKind::NEW))).
      get_state();
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{card.m_button}, StateId()));
    auto copy = insert(editor, card.m_component, NodeId());
    auto label = find_layer(document, copy, "Label");
    execute(editor, label,
      std::make_unique<EditTextCommand>(label, make_label(u"Cancel")));
    auto nested = document.get(copy).m_children.back();
    auto show = [&] (Editor& editor, const StateId& state) {
      execute(editor, nested, std::make_unique<SetInstanceStateCommand>(
        std::vector{nested}, state));
    };
    for(auto& shown : {state, StateId(), state}) {
      CAPTURE(shown == state);
      show(editor, shown);
      require_round_trip(document);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      auto next = Editor(reopened);
      auto main_label = find_layer(reopened, card.m_card, "Label");
      execute(next, main_label, std::make_unique<EditTextCommand>(
        main_label, make_label(u"Base")));
      show(next, StateId());
      REQUIRE(*find_rendered_node(reopened, find_layer(
        reopened, copy, "Label"))->get_text()->m_content == u"Cancel");
      require_round_trip(reopened);
    }
    auto main_label = find_layer(document, card.m_card, "Label");
    execute(editor, main_label, std::make_unique<EditTextCommand>(
      main_label, make_label(u"Base")));
    show(editor, StateId());
    REQUIRE(*find_rendered_node(document, find_layer(
      document, copy, "Label"))->get_text()->m_content == u"Cancel");
  }

  TEST_CASE("layer_added_by_main_changed_in_state_left_by_copy") {
    for(auto is_reopened : {false, true}) {
      CAPTURE(is_reopened);
      auto built = Document();
      auto card = Card();
      auto copy = NodeId();
      auto nested = NodeId();
      {
        auto editor = Editor(built);
        card = build_card(built, editor);
        editor.execute(std::make_unique<SetInstanceStateCommand>(
          std::vector{card.m_card}, StateId()));
        auto inner =
          get_instance_role(built.get(card.m_button))->m_component;
        auto state = static_cast<const AddStateCommand&>(*editor.execute(
          std::make_unique<AddStateCommand>(inner, "Hover", StateKind::NEW))).
          get_state();
        editor.execute(std::make_unique<SetInstanceStateCommand>(
          std::vector{card.m_button}, StateId()));
        copy = insert(editor, card.m_component, NodeId());
        nested = built.get(card.m_card).m_children.back();
        execute(editor, nested, std::make_unique<InsertNodeCommand>(
          "Rectangle", nested, make_header("Star"),
          make_rectangle(4, 4, make_color(255, 255, 0))));
        auto own_star = find_layer(built, copy, "Star");
        execute(editor, own_star,
          std::make_unique<SetOpacityCommand>(std::vector{own_star}, 0.5));
        auto own_nested = built.get(copy).m_children.back();
        execute(editor, own_nested, std::make_unique<SetInstanceStateCommand>(
          std::vector{own_nested}, state));
      }
      auto opened = Document();
      import_xd(XdPackage(write_xd(built)), opened);
      auto& document = is_reopened ? opened : built;
      auto editor = Editor(document);
      auto star = find_layer(document, nested, "Star");
      auto fill = Fill(SolidFill(make_color(0, 0, 255)));
      execute(editor, star,
        std::make_unique<SetFillCommand>(std::vector{star}, fill));
      require_round_trip(document);
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      for(auto shown : {&document, &reopened}) {
        auto editor = Editor(*shown);
        auto own_nested = shown->get(copy).m_children.back();
        execute(editor, own_nested, std::make_unique<SetInstanceStateCommand>(
          std::vector{own_nested}, StateId()));
        auto layer = find_rendered_node(*shown, find_layer(
          *shown, copy, "Star"));
        REQUIRE(layer->m_header.m_opacity == 0.5);
        REQUIRE(layer->get_shape()->m_style.m_fill == fill);
      }
    }
  }

  TEST_CASE("layer_moved_in_instance_in_stack_of_copy") {
    auto document = Document();
    auto row = NodeId();
    auto card = NodeId();
    auto list = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(NodeId(), make_header("Row"), Group());
      transaction.append(row, make_header("Base"),
        make_rectangle(90, 20, make_color(255, 255, 255)));
      transaction.append(row, make_header("Mark", make_translation(5, 5)),
        make_rectangle(8, 8, make_color(255, 0, 0)));
      card = transaction.append(
        NodeId(), make_header("Card", make_translation(0, 100)), Group());
      transaction.append(card, make_header("Plate"),
        make_rectangle(200, 200, make_color(0, 0, 255)));
      auto stack = Group();
      stack.m_stack = Stack(Orientation::VERTICAL);
      list = transaction.append(
        card, make_header("List", make_translation(10, 10)), stack);
      transaction.append(list, make_header("Title"),
        make_rectangle(60, 10, make_color(0, 0, 0)));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto inner = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{row}))).
      get_component();
    editor.execute(std::make_unique<InsertInstanceCommand>(
      inner, list, make_translation(0, 30)));
    auto component = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{card}))).
      get_component();
    auto copy = insert(editor, component, NodeId());
    auto own_list = find_layer(document, copy, "List");
    auto mark = find_layer(document, copy, "Mark");
    REQUIRE(!mark.is_nil());
    REQUIRE(document.get(own_list).get_reference());
    auto before = Document();
    import_xd(XdPackage(write_xd(document)), before);
    for(auto i = 1; i != 3; ++i) {
      execute(editor, mark, std::make_unique<TranslateCommand>(
        std::vector{mark}, Point(1, 1)));
      REQUIRE(document.get(own_list).get_reference());
      REQUIRE(get_transform(document, mark) ==
        make_translation(5 + i, 5 + i));
      require_round_trip(document);
    }
    auto base = find_layer(document, copy, "Base");
    execute(editor, base, std::make_unique<TransformCommand>(
      std::vector{base}, make_translation(0, 0) * Matrix(1, 0, 0, 2, 0, 0),
      "Resize", TransformMode::RESIZE, ResizeRule::RESPONSIVE,
      estimate_text_bounds));
    require_round_trip(document);
    REQUIRE(editor.undo());
    REQUIRE(editor.undo());
    REQUIRE(editor.undo());
    require_same_file(document, before);
  }

  TEST_CASE("padding_raised_in_copy") {
    auto document = Document();
    auto editor = Editor(document);
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      card = transaction.append(NodeId(), make_header("Card"), group);
      transaction.append(card, make_header("Box"),
        make_rectangle(60, 30, make_color(255, 255, 255)));
      transaction.append(card, make_header("Dot", make_translation(10, 5)),
        make_rectangle(40, 20, make_color(255, 0, 0)));
      transaction.commit();
    }
    auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{card})));
    auto component = made.get_component();
    auto main = made.get_main();
    struct Side {
      PaddingSide m_side;
      double m_padding;
      Margins m_overflow;
      Point m_shift;
      Size m_size;
      double m_angle;
    };
    for(auto& side : {
        Side(PaddingSide::TOP, 5, Margins(6, 0, 0, 0), Point(0, -6),
          Size(60, 36), 0),
        Side(PaddingSide::RIGHT, 10, Margins(0, 6, 0, 0), Point(0, 0),
          Size(66, 30), 0),
        Side(PaddingSide::BOTTOM, 5, Margins(0, 0, 6, 0), Point(0, 0),
          Size(60, 36), 0),
        Side(PaddingSide::LEFT, 10, Margins(0, 0, 0, 6), Point(-6, 0),
          Size(66, 30), 0),
        Side(PaddingSide::TOP, 5, Margins(6, 0, 0, 0), Point(0, -6),
          Size(60, 36), std::numbers::pi / 2)}) {
      CAPTURE(static_cast<int>(side.m_side));
      CAPTURE(side.m_angle);
      auto origin = make_translation(300, 200) * make_rotation(side.m_angle);
      auto copy = static_cast<const InsertInstanceCommand&>(*editor.execute(
        std::make_unique<InsertInstanceCommand>(
          component, NodeId(), origin))).get_instance();
      auto before = Document();
      import_xd(XdPackage(write_xd(document)), before);
      auto set_padding = [&] (Editor& editor, double value) {
        execute(editor, copy, std::make_unique<SetPaddingValueCommand>(
          std::vector{copy}, side.m_side, value, estimate_text_bounds));
      };
      set_padding(editor, side.m_padding + 6);
      auto placed =
        origin * make_translation(side.m_shift.m_x, side.m_shift.m_y);
      auto require_place = [&] (const Document& document, const NodeId& id,
          const Matrix& expected) {
        auto place = get_world_transform(document, id);
        REQUIRE(place.m_a == doctest::Approx(expected.m_a));
        REQUIRE(place.m_b == doctest::Approx(expected.m_b));
        REQUIRE(place.m_tx == doctest::Approx(expected.m_tx));
        REQUIRE(place.m_ty == doctest::Approx(expected.m_ty));
      };
      auto reopened = Document();
      import_xd(XdPackage(write_xd(document)), reopened);
      for(auto shown : {&document, &reopened}) {
        auto& role = *get_instance_role(shown->get(copy));
        REQUIRE(role.m_overflow == side.m_overflow);
        REQUIRE(role.m_size == side.m_size);
        require_place(*shown, copy, placed);
        require_place(*shown, find_layer(*shown, copy, "Box"), placed);
        require_place(*shown, find_layer(*shown, copy, "Dot"),
          origin * make_translation(10, 5));
      }
      require_round_trip(document);
      auto next = Editor(reopened);
      auto dot = find_layer(reopened, main, "Dot");
      auto box = find_layer(reopened, main, "Box");
      execute(next, box, std::make_unique<SetFillCommand>(
        std::vector{box}, Fill(SolidFill(make_color(0, 255, 0)))));
      require_place(reopened, find_layer(reopened, copy, "Box"), placed);
      execute(next, dot, std::make_unique<SetFillCommand>(
        std::vector{dot}, Fill(SolidFill(make_color(0, 0, 255)))));
      require_place(reopened, find_layer(reopened, copy, "Dot"),
        origin * make_translation(10, 5));
      set_padding(next, side.m_padding);
      REQUIRE(get_instance_role(reopened.get(copy))->m_overflow ==
        Margins(0, 0, 0, 0));
      require_place(reopened, copy, origin);
      require_place(reopened, find_layer(reopened, copy, "Dot"),
        origin * make_translation(10, 5));
      REQUIRE(editor.undo());
      require_same_file(document, before);
      REQUIRE(editor.redo());
      require_place(document, copy, placed);
    }
  }

  TEST_CASE("padding_raised_in_nested_component") {
    auto document = Document();
    auto editor = Editor(document);
    auto panel = NodeId();
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      panel = transaction.append(NodeId(), make_header("Panel"), Group());
      auto group = Group();
      group.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      card = transaction.append(
        panel, make_header("Card", make_translation(20, 30)), group);
      transaction.append(card, make_header("Box"),
        make_rectangle(60, 30, make_color(255, 255, 255)));
      transaction.append(card, make_header("Dot", make_translation(10, 5)),
        make_rectangle(40, 20, make_color(255, 0, 0)));
      transaction.append(panel, make_header("Line"),
        make_rectangle(200, 5, make_color(0, 0, 255)));
      transaction.commit();
    }
    auto nested = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(
        std::vector{card}))).get_component();
    auto instance = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(
        nested, panel, make_translation(100, 30)))).get_instance();
    auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{panel})));
    auto component = made.get_component();
    auto main = made.get_main();
    auto copy = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(
        component, NodeId(), make_translation(0, 300)))).get_instance();
    auto own = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(
        component, NodeId(), make_translation(0, 600)))).get_instance();
    auto index = get_index(document, instance);
    auto own_instance = document.get_children(own)[index];
    execute(editor, own_instance, std::make_unique<SetPaddingValueCommand>(
      std::vector{own_instance}, PaddingSide::RIGHT, 20,
      estimate_text_bounds));
    auto get_places = [&] (const NodeId& id) {
      auto places = std::vector<Point>();
      for(auto& child : document.get_children(id)) {
        places.push_back(get_world_transform(document, child).map(Point()));
      }
      return places;
    };
    auto own_places = get_places(own_instance);
    auto dot = get_places(instance).back();
    execute(editor, instance, std::make_unique<SetPaddingValueCommand>(
      std::vector{instance}, PaddingSide::LEFT, 16, estimate_text_bounds));
    execute(editor, instance, std::make_unique<SetPaddingValueCommand>(
      std::vector{instance}, PaddingSide::TOP, 9, estimate_text_bounds));
    auto& master =
      document.get_resources().m_components.at(component).m_master;
    auto place = get_transform(document, instance);
    for(auto& tree : {main, master, copy}) {
      auto layer = document.get_children(tree)[index];
      REQUIRE(get_transform(document, layer) == place);
      auto& role = *get_instance_role(document.get(layer));
      REQUIRE(role.m_size == Size(66, 34));
      REQUIRE(role.m_overflow == Margins(4, 0, 0, 6));
      auto children = document.get_children(layer);
      auto expected = document.get_children(instance);
      REQUIRE(children.size() == expected.size());
      for(auto i = std::size_t(0); i != children.size(); ++i) {
        REQUIRE(get_transform(document, children[i]) ==
          get_transform(document, expected[i]));
      }
    }
    REQUIRE(get_places(instance).front() == dot - Point(16, 9));
    REQUIRE(get_places(instance).back() == dot);
    REQUIRE(get_places(own_instance) == own_places);
    require_round_trip(document);
  }

  TEST_CASE("background_rotated_in_main") {
    auto document = Document();
    auto panel = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      panel = transaction.append(NodeId(), make_header("Panel"), payload);
      transaction.append(panel, make_header("Plate"),
        make_rectangle(60, 30, make_color(255, 0, 0)));
      transaction.append(panel, make_header("Dot", make_translation(10, 5)),
        make_rectangle(40, 20, make_color(0, 0, 0)));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{panel})));
    auto component = made.get_component();
    auto main = made.get_main();
    auto plain = insert(editor, component, NodeId());
    auto filled = insert(editor, component, NodeId());
    auto fill = find_layer(document, filled, "Plate");
    execute(editor, fill, std::make_unique<SetFillCommand>(
      std::vector{fill}, SolidFill(make_color(0, 255, 0))));
    auto state = static_cast<const AddStateCommand&>(*editor.execute(
      std::make_unique<AddStateCommand>(
        component, "On", StateKind::NEW))).get_state();
    auto shown = find_layer(document, main, "Plate");
    execute(editor, shown, std::make_unique<SetFillCommand>(
      std::vector{shown}, SolidFill(make_color(0, 0, 255))));
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{main}, StateId()));
    auto tree = document.get_resources().m_components.at(component).
      m_states.front().m_tree;
    auto before = Document();
    import_xd(XdPackage(write_xd(document)), before);
    auto plate = find_layer(document, main, "Plate");
    execute(editor, plate,
      make_rotate_command(std::vector{plate}, 0.4, Point(30, 15)));
    auto padding =
      find_rendered_node(document, main)->get_group()->m_padding->m_padding;
    REQUIRE(padding.m_top == doctest::Approx(
      30 * std::sin(0.4) + 15 * std::cos(0.4) - 10));
    for(auto& copy : {plain, filled, tree}) {
      REQUIRE(get_transform(document, find_layer(document, copy, "Plate")) ==
        get_transform(document, plate));
      REQUIRE(find_rendered_node(document, copy)->get_group()->m_padding->
        m_padding == padding);
    }
    require_round_trip(document);
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{plain}, state));
    REQUIRE(get_transform(document, find_layer(document, plain, "Plate")) ==
      get_transform(document, plate));
    REQUIRE(editor.undo());
    REQUIRE(editor.undo());
    require_same_file(document, before);
  }

  TEST_CASE("background_in_nested_copy_rotated_in_main_with_state") {
    auto document = Document();
    auto tag = NodeId();
    auto card = NodeId();
    {
      auto transaction = Transaction(document);
      card = transaction.append(NodeId(), make_header("Card"), Group());
      transaction.append(card, make_header("Mat"),
        make_rectangle(300, 200, make_color(255, 255, 255)));
      auto payload = Group();
      payload.m_padding = Padding(Margins(5, 10, 5, 10), true, true);
      tag = transaction.append(
        card, make_header("Tag", make_translation(50, 60)), payload);
      transaction.append(tag, make_header("Plate"),
        make_rectangle(60, 30, make_color(255, 0, 0)));
      transaction.append(tag, make_header("Dot", make_translation(10, 5)),
        make_rectangle(40, 20, make_color(0, 0, 0)));
      transaction.commit();
    }
    auto editor = Editor(document);
    editor.get_context().enclose(std::vector{tag});
    editor.execute(std::make_unique<MakeComponentCommand>(std::vector{tag}));
    auto nested = insert(editor, document.get_resources().m_components.begin()->
      first, card);
    editor.get_context().enclose({});
    auto& made = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{card})));
    auto component = made.get_component();
    auto main = made.get_main();
    auto state = static_cast<const AddStateCommand&>(*editor.execute(
      std::make_unique<AddStateCommand>(
        component, "On", StateKind::NEW))).get_state();
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{main}, StateId()));
    auto plain = insert(editor, component, NodeId());
    auto switched = insert(editor, component, NodeId());
    editor.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{switched}, state));
    auto find_tag = [&] (const Document& document, const NodeId& root) {
      auto& layers = document.get(root).m_children;
      auto index = std::ranges::find(document.get(main).m_children, nested) -
        document.get(main).m_children.begin();
      return layers[index];
    };
    for(auto& root : {plain, switched}) {
      auto dot = find_layer(document, find_tag(document, root), "Dot");
      execute(editor, dot, make_bounds_command(
        document, dot, Rect(10, 5, 50, 20), estimate_text_bounds));
    }
    auto before = Document();
    import_xd(XdPackage(write_xd(document)), before);
    auto plate = find_layer(document, nested, "Plate");
    execute(editor, plate,
      make_rotate_command(std::vector{plate}, 0.4, Point(30, 15)));
    auto require_rotated = [&] (const Document& document) {
      for(auto& root : {main, plain, switched}) {
        auto layer = find_layer(document, find_tag(document, root), "Plate");
        REQUIRE(get_transform(document, layer).m_b ==
          doctest::Approx(std::sin(0.4)));
        auto bounds = get_local_bounds(
          document, layer, BoundsType::GEOMETRY, estimate_text_bounds);
        REQUIRE(bounds->m_width ==
          doctest::Approx(root == main ? 60 : 70.7374));
      }
    };
    require_rotated(document);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    require_rotated(reopened);
    REQUIRE(editor.undo());
    require_same_file(document, before);
    REQUIRE(editor.redo());
    require_rotated(document);
  }

  TEST_CASE("text_in_copy_edited_with_double_clicks") {
    auto document = Document();
    auto board = NodeId();
    auto card = NodeId();
    auto group = NodeId();
    auto label = NodeId();
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(0, 0, 800, 800);
      board = transaction.append(NodeId(), make_header("Board"), artboard);
      card = transaction.append(
        board, make_header("Card", make_translation(20, 20)), Group());
      transaction.append(card, make_header("Fill"),
        make_rectangle(300, 200, make_color(10, 20, 30)));
      group = transaction.append(
        card, make_header("Content", make_translation(20, 20)), Group());
      transaction.append(group, make_header("Bar"),
        make_rectangle(60, 10, make_color(40, 50, 60)));
      label = transaction.append(group,
        make_header("Label", make_translation(0, 40)), make_label(u"Text"));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto repeat = [&] (const NodeId& node) {
      editor.get_context().enclose(std::vector{node});
      auto grid = static_cast<const RepeatGridCommand&>(*editor.execute(
        std::make_unique<RepeatGridCommand>(std::vector{node}))).get_grid();
      auto bounds = *get_world_bounds(document, grid);
      editor.execute(std::make_unique<ResizeRepeatGridCommand>(
        grid, Size(bounds.m_width, 2 * bounds.m_height + 20)));
      REQUIRE(document.get_children(grid).size() == 2);
    };
    auto depth = 3;
    SUBCASE("group") {}
    SUBCASE("grid_of_groups") {
      repeat(group);
    }
    SUBCASE("grid_in_group") {
      depth = 4;
      repeat(label);
    }
    SUBCASE("grid_in_nested_copy") {
      depth = 4;
      repeat(label);
      editor.get_context().enclose(std::vector{group});
      editor.execute(
        std::make_unique<MakeComponentCommand>(std::vector{group}));
    }
    editor.get_context().enclose(std::vector{card});
    auto& make = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{card})));
    auto component = make.get_component();
    card = make.get_main();
    auto instance = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(
        component, board, make_translation(20, 400)))).get_instance();
    auto get_texts = [] (const Document& document, const NodeId& root) {
      auto texts = std::vector<std::u16string>();
      auto nodes = std::vector{root};
      while(!nodes.empty()) {
        auto node = nodes.back();
        nodes.pop_back();
        if(auto text = find_rendered_node(document, node)->get_text()) {
          texts.push_back(*text->m_content);
        }
        auto& children = document.get_children(node);
        nodes.insert(nodes.end(), children.begin(), children.end());
      }
      return texts;
    };
    auto main_texts = get_texts(document, card);
    auto texts = get_texts(document, instance);
    auto text = instance;
    while(!document.get_children(text).empty()) {
      text = document.get_children(text).back();
    }
    REQUIRE(document.get(text).get_reference());
    auto position = get_world_bounds(document, text)->get_center();
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    for(auto i = 0; i != depth; ++i) {
      REQUIRE(tools.get_tool_name() == "select");
      auto container = editor.get_context().get_container();
      auto press =
        PointerEvent(position, Qt::LeftButton, Qt::LeftButton, {});
      auto release = PointerEvent(position, Qt::LeftButton, Qt::NoButton, {});
      tools.press(press);
      tools.release(release);
      tools.double_click(press);
      tools.release(release);
      REQUIRE((editor.get_context().get_container() != container) ==
        (i != depth - 1));
    }
    REQUIRE(tools.get_tool_name() == "text");
    REQUIRE(editor.get_selection().get_nodes() == std::vector{text});
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_A, {}, false, u"a")));
    tools.set_tool("select");
    REQUIRE(*document.get(text).get_text()->m_content == u"a");
    texts.front() = u"a";
    REQUIRE(get_texts(document, instance) == texts);
    REQUIRE(get_texts(document, card) == main_texts);
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    REQUIRE(get_texts(reopened, instance) == texts);
    REQUIRE(get_texts(reopened, card) == main_texts);
  }

  TEST_CASE("points_edited_in_copy") {
    auto document = Document();
    auto board = NodeId();
    auto card = NodeId();
    auto mark = NodeId();
    auto label = NodeId();
    auto is_path = false;
    auto is_nested = false;
    auto is_repeated = false;
    auto is_main = false;
    SUBCASE("primitive") {}
    SUBCASE("primitive_in_nested_copy") {
      is_nested = true;
    }
    SUBCASE("primitive_in_repeat_grid") {
      is_repeated = true;
    }
    SUBCASE("primitive_in_main") {
      is_nested = true;
      is_main = true;
    }
    SUBCASE("path") {
      is_path = true;
    }
    SUBCASE("path_in_nested_copy") {
      is_path = true;
      is_nested = true;
    }
    SUBCASE("path_in_repeat_grid") {
      is_path = true;
      is_repeated = true;
    }
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(0, 0, 900, 900);
      board = transaction.append(NodeId(), make_header("Board"), artboard);
      card = transaction.append(
        board, make_header("Card", make_translation(20, 20)), Group());
      label = transaction.append(card, make_header("Fill"),
        make_rectangle(300, 200, make_color(10, 20, 30)));
      auto shape = make_rectangle(60, 40, make_color(40, 50, 60));
      if(is_path) {
        auto path = Path();
        path.move_to(Point(0, 0));
        path.line_to(Point(60, 0));
        path.line_to(Point(30, 40));
        path.close();
        shape.m_geometry = PathShape(Shared(std::move(path)));
      }
      mark = transaction.append(
        card, make_header("Mark", make_translation(20, 20)), shape);
      transaction.commit();
    }
    auto editor = Editor(document);
    auto make = [&] (const NodeId& node) {
      editor.get_context().enclose(std::vector{node});
      auto& command = static_cast<const MakeComponentCommand&>(
        *editor.execute(
          std::make_unique<MakeComponentCommand>(std::vector{node})));
      return std::pair(command.get_component(), command.get_main());
    };
    auto insert = [&] (const ComponentId& component, Point position) {
      editor.get_context().enclose({});
      return static_cast<const InsertInstanceCommand&>(*editor.execute(
        std::make_unique<InsertInstanceCommand>(component, board,
          make_translation(position.m_x, position.m_y)))).get_instance();
    };
    if(is_repeated) {
      editor.get_context().enclose(std::vector{mark});
      auto grid = static_cast<const RepeatGridCommand&>(*editor.execute(
        std::make_unique<RepeatGridCommand>(std::vector{mark}))).get_grid();
      editor.execute(
        std::make_unique<ResizeRepeatGridCommand>(grid, Size(140, 40)));
      REQUIRE(document.get_children(grid).size() > 1);
    }
    auto [component, outer_main] = make(card);
    if(is_nested) {
      std::tie(component, outer_main) =
        make(insert(component, Point(450, 20)));
    }
    auto instance = insert(component, Point(20, 300));
    auto sibling = insert(component, Point(20, 600));
    if(is_main) {
      instance = outer_main;
    }
    auto collect = [] (const Document& document, const NodeId& root) {
      auto marks = std::vector<NodeId>();
      auto nodes = std::vector{root};
      while(!nodes.empty()) {
        auto node = nodes.back();
        nodes.pop_back();
        if(find_rendered_header(document, node)->m_name == "Mark" &&
            find_rendered_node(document, node)->get_shape()) {
          marks.push_back(node);
        }
        auto& children = document.get_children(node);
        nodes.insert(nodes.end(), children.begin(), children.end());
      }
      return marks;
    };
    auto get_geometries = [&] (const Document& document, const NodeId& root) {
      auto geometries = std::vector<ShapeGeometry>();
      for(auto& id : collect(document, root)) {
        geometries.push_back(
          find_rendered_node(document, id)->get_shape()->m_geometry);
      }
      return geometries;
    };
    auto kept = get_geometries(document, sibling);
    auto marks = collect(document, instance);
    REQUIRE(!marks.empty());
    auto copy = marks.front();
    REQUIRE(document.get(copy).get_reference());
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 900));
    auto start = get_world_transform(document, copy).map(Point(0, 0));
    auto reopen = [&] (Document& reopened) {
      import_xd(XdPackage(write_xd(document)), reopened);
    };
    auto before = Document();
    reopen(before);
    editor.get_context().enclose(std::vector{copy});
    editor.get_selection().select(copy);
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Return, {})));
    REQUIRE(tools.get_tool_name() == "path_edit");
    tools.press(PointerEvent(start, Qt::LeftButton, Qt::LeftButton, {}));
    for(auto i : {1, 2}) {
      tools.move(PointerEvent(start + Point(-5 * i, -5 * i), Qt::NoButton,
        Qt::LeftButton, Qt::ControlModifier));
    }
    tools.release(PointerEvent(start + Point(-10, -10), Qt::LeftButton,
      Qt::NoButton, Qt::ControlModifier));
    tools.set_tool("select");
    auto after = Document();
    reopen(after);
    REQUIRE(editor.undo());
    require_same_file(document, before);
    REQUIRE(editor.redo());
    require_same_file(document, after);
    auto edited = get_geometries(document, instance);
    for(auto& geometry : edited) {
      REQUIRE(geometry == edited.front());
      REQUIRE(geometry != kept.front());
    }
    if(is_main) {
      kept = edited;
    }
    REQUIRE(get_geometries(document, sibling) == kept);
    for(auto& id : marks) {
      REQUIRE(find_mirrored_node(document, id).is_nil() ==
        (!is_path && !is_main));
    }
    auto reopened = Document();
    reopen(reopened);
    REQUIRE(join(filter(find_differences(document, reopened))) == "");
    REQUIRE(get_geometries(reopened, instance) == edited);
    REQUIRE(get_geometries(reopened, sibling) == kept);
    for(auto target : {&document, &reopened}) {
      auto next = Editor(*target);
      next.execute(std::make_unique<SetOpacityCommand>(
        std::vector{mark, label}, 0.5));
      for(auto& id : collect(*target, sibling)) {
        REQUIRE(find_rendered_header(*target, id)->m_opacity == 0.5);
      }
      for(auto& id : marks) {
        REQUIRE(find_rendered_header(*target, id)->m_opacity ==
          (is_path || is_main ? 0.5 : 1));
      }
      REQUIRE(get_geometries(*target, instance) == edited);
    }
  }

  TEST_CASE("ungrouped") {
    auto document = Document();
    auto group = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(NodeId(), make_header("Card"), Group());
      transaction.append(group, make_header("Fill"),
        make_rectangle(40, 40, make_color(10, 20, 30)));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto make = editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{group}));
    auto component =
      static_cast<const MakeComponentCommand&>(*make).get_component();
    group = static_cast<const MakeComponentCommand&>(*make).get_main();
    auto instance = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(component, NodeId(),
        make_translation(100, 0)))).get_instance();
    editor.execute(std::make_unique<UngroupComponentCommand>(
      std::vector{instance}));
    REQUIRE(!document.find(instance));
    require_round_trip(document);
  }
}

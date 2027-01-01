#include <algorithm>
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/ArtboardCommands.hpp"
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/HeaderCommands.hpp"
#include "Rellu/Commands/PathCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  void set_opacity(Document& document, const NodeId& id, double opacity) {
    auto transaction = Transaction(document);
    auto header = document.get(id).m_header;
    header.m_opacity = opacity;
    transaction.replace_header(header);
    transaction.commit();
  }

  void rename(Document& document, const NodeId& id, std::string name) {
    auto transaction = Transaction(document);
    auto header = document.get(id).m_header;
    header.m_name = std::move(name);
    header.m_has_custom_name = false;
    transaction.replace_header(header);
    transaction.commit();
  }
}

TEST_SUITE("StructureCommands") {
  TEST_CASE("arrange") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto& rectangle = scene.m_rectangle;
    auto& group = scene.m_group;
    auto& mask = scene.m_mask;
    auto& instance = scene.m_instance;
    auto arrange = [&] (std::vector<NodeId> nodes, Arrangement arrangement) {
      return std::make_unique<ArrangeCommand>(std::move(nodes), arrangement);
    };
    auto require_order = [&] (const std::vector<NodeId>& order) {
      REQUIRE(document.get_children(scene.m_artboard) == order);
    };
    require_undoable(history, arrange({rectangle}, Arrangement::BRING_FORWARD));
    REQUIRE(history.get_undo_label() == "Bring Forward");
    require_order({group, rectangle, mask, instance});
    require_undoable(history, arrange({instance}, Arrangement::SEND_BACKWARD));
    REQUIRE(history.get_undo_label() == "Send Backward");
    require_order({group, rectangle, instance, mask});
    require_undoable(
      history, arrange({group, rectangle}, Arrangement::BRING_TO_FRONT));
    REQUIRE(history.get_undo_label() == "Bring to Front");
    require_order({instance, mask, group, rectangle});
    require_undoable(
      history, arrange({mask, rectangle}, Arrangement::SEND_TO_BACK));
    REQUIRE(history.get_undo_label() == "Send to Back");
    require_order({mask, rectangle, instance, group});
    require_undoable(
      history, arrange({rectangle, instance}, Arrangement::BRING_FORWARD));
    require_order({mask, group, rectangle, instance});
    REQUIRE(!history.execute(arrange({mask}, Arrangement::SEND_TO_BACK)));
    REQUIRE(!history.execute(arrange({instance}, Arrangement::BRING_FORWARD)));
  }

  TEST_CASE("arrange_canvas") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    REQUIRE(!history.execute(std::make_unique<ArrangeCommand>(
      std::vector{scene.m_loose}, Arrangement::SEND_TO_BACK)));
    auto transaction = Transaction(document);
    auto loose = transaction.append(
      NodeId(), make_header("Loose"), make_rectangle_shape(5, 5));
    transaction.commit();
    require_undoable(history, std::make_unique<ArrangeCommand>(
      std::vector{loose, scene.m_ellipse}, Arrangement::SEND_TO_BACK));
    REQUIRE(document.get_canvas() ==
      std::vector{scene.m_artboard, loose, scene.m_loose});
    REQUIRE(document.get_children(scene.m_group) ==
      std::vector{scene.m_ellipse, scene.m_text});
    REQUIRE(!history.execute(std::make_unique<ArrangeCommand>(
      std::vector{scene.m_artboard}, Arrangement::BRING_TO_FRONT)));
    auto board_transaction = Transaction(document);
    auto board = Artboard();
    board.m_frame = Rect(500, 0, 100, 100);
    auto second = board_transaction.insert(
      NodeId(), 1, make_header("Second"), board);
    board_transaction.commit();
    require_undoable(history, std::make_unique<ArrangeCommand>(
      std::vector{second, scene.m_loose}, Arrangement::SEND_TO_BACK));
    REQUIRE(document.get_canvas() ==
      std::vector{second, scene.m_artboard, scene.m_loose, loose});
  }

  TEST_CASE("reparent") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto rectangle = get_world_transform(document, scene.m_rectangle);
    auto loose = get_world_transform(document, scene.m_loose);
    require_undoable(history, std::make_unique<ReparentCommand>(
      std::vector{scene.m_loose, scene.m_rectangle}, scene.m_group, 1));
    REQUIRE(history.get_undo_label() == "Move");
    REQUIRE(document.get_children(scene.m_group) == std::vector{scene.m_ellipse,
      scene.m_rectangle, scene.m_loose, scene.m_text});
    require_near(get_world_transform(document, scene.m_rectangle), rectangle);
    require_near(get_world_transform(document, scene.m_loose), loose);
    REQUIRE_THROWS_AS(history.execute(std::make_unique<ReparentCommand>(
      std::vector{scene.m_group}, scene.m_ellipse, 0)),
      std::invalid_argument);
    REQUIRE_THROWS_AS(history.execute(std::make_unique<ReparentCommand>(
      std::vector{scene.m_group}, generate_node_id(), 0)),
      std::invalid_argument);
  }

  TEST_CASE("reparent_to_canvas") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto transaction = Transaction(document);
    auto loose = transaction.append(NodeId(),
      make_header("Loose", make_translation(-500, -500)),
      make_rectangle_shape(5, 5));
    transaction.commit();
    require_undoable(history,
      std::make_unique<ReparentCommand>(std::vector{loose}, NodeId(), 0));
    REQUIRE(document.get_canvas() ==
      std::vector{scene.m_artboard, loose, scene.m_loose});
    require_undoable(history, std::make_unique<ReparentCommand>(
      std::vector{scene.m_loose, scene.m_artboard}, NodeId(), 0));
    REQUIRE(document.get_canvas() ==
      std::vector{scene.m_artboard, scene.m_loose, loose});
  }

  TEST_CASE("group") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto rectangle = get_world_transform(document, scene.m_rectangle);
    auto mask = get_world_transform(document, scene.m_mask);
    auto transform = get_transform(document, scene.m_rectangle);
    auto command = require_undoable(history, std::make_unique<GroupCommand>(
      std::vector{scene.m_mask, scene.m_rectangle}));
    REQUIRE(history.get_undo_label() == "Group");
    auto& group = static_cast<const GroupCommand&>(*command).get_group();
    REQUIRE(command->get_selection() == std::vector{group});
    REQUIRE(document.get_children(scene.m_artboard) ==
      std::vector{scene.m_group, group, scene.m_instance});
    REQUIRE(document.get_children(group) ==
      std::vector{scene.m_rectangle, scene.m_mask});
    REQUIRE(document.get(group).m_header.m_name == "Group 1");
    REQUIRE(document.get(group).m_header.m_transform == Matrix());
    REQUIRE(get_transform(document, scene.m_rectangle) == transform);
    require_near(get_world_transform(document, scene.m_rectangle), rectangle);
    require_near(get_world_transform(document, scene.m_mask), mask);
  }

  TEST_CASE("group_across_parents") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto ellipse = get_world_transform(document, scene.m_ellipse);
    auto reference = get_world_transform(document, scene.m_reference);
    auto command = require_undoable(history, std::make_unique<GroupCommand>(
      std::vector{scene.m_loose, scene.m_ellipse, scene.m_reference},
      "Mixed"));
    auto& group = static_cast<const GroupCommand&>(*command).get_group();
    REQUIRE(document.get_canvas() == std::vector{scene.m_artboard});
    REQUIRE(document.get_children(scene.m_artboard).back() == group);
    REQUIRE(document.get_children(group) ==
      std::vector{scene.m_ellipse, scene.m_reference, scene.m_loose});
    REQUIRE(document.get(group).m_header.m_name == "Mixed");
    require_near(get_world_transform(document, scene.m_ellipse), ellipse);
    require_near(get_world_transform(document, scene.m_reference), reference);
  }

  TEST_CASE("group_artboard") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto before = take_snapshot(document);
    REQUIRE_THROWS_AS(history.execute(std::make_unique<GroupCommand>(
      std::vector{scene.m_artboard})), std::invalid_argument);
    REQUIRE_THROWS_AS(history.execute(std::make_unique<GroupCommand>(
      std::vector<NodeId>())), std::invalid_argument);
    REQUIRE(take_snapshot(document) == before);
    REQUIRE(!history.can_undo());
  }

  TEST_CASE("ungroup") {
    auto document = Document();
    auto scene = build_scene(document);
    set_opacity(document, scene.m_group, 0.5);
    auto history = History(document);
    auto ellipse = get_world_transform(document, scene.m_ellipse);
    auto text = get_world_transform(document, scene.m_text);
    auto command = require_undoable(history, std::make_unique<UngroupCommand>(
      std::vector{scene.m_group, scene.m_loose}));
    REQUIRE(history.get_undo_label() == "Ungroup");
    REQUIRE(!document.find(scene.m_group));
    REQUIRE(document.get_children(scene.m_artboard) ==
      std::vector{scene.m_rectangle, scene.m_ellipse, scene.m_text,
        scene.m_mask, scene.m_instance});
    require_near(get_world_transform(document, scene.m_ellipse), ellipse);
    require_near(get_world_transform(document, scene.m_text), text);
    REQUIRE(document.get(scene.m_ellipse).m_header.m_opacity == 1);
    REQUIRE(command->get_selection() ==
      std::vector{scene.m_ellipse, scene.m_text, scene.m_loose});
  }

  TEST_CASE("ungroup_rotation") {
    auto document = Document();
    auto group = NodeId();
    auto turned = NodeId();
    auto other = NodeId();
    {
      auto transaction = Transaction(document);
      auto header = make_header("Group",
        make_translation(50, 50) * make_rotation(std::numbers::pi / 6));
      header.m_rotation = 30;
      group = transaction.append(NodeId(), header, Group());
      header = make_header("Turned", make_rotation(-std::numbers::pi / 2));
      header.m_rotation = -90;
      turned = transaction.append(group, header, make_rectangle_shape(40, 20));
      header = make_header("Other", make_rotation(-std::numbers::pi / 2));
      header.m_rotation = -90;
      other = transaction.append(group, header, make_rectangle_shape(40, 20));
      transaction.commit();
    }
    auto history = History(document);
    require_undoable(history, std::make_unique<ReparentCommand>(
      std::vector{other}, group, 0));
    REQUIRE(document.get(other).m_header.m_rotation == -90);
    require_undoable(history, std::make_unique<ReparentCommand>(
      std::vector{other}, NodeId(), 0));
    REQUIRE(document.get(other).m_header.m_rotation == doctest::Approx(-60));
    require_undoable(
      history, std::make_unique<UngroupCommand>(std::vector{group}));
    REQUIRE(document.get(turned).m_header.m_rotation == doctest::Approx(-60));
    REQUIRE(is_congruent(-60, document.get(turned).m_header.m_transform));
  }

  TEST_CASE("mask_with_shape_below_image") {
    auto document = Document();
    auto scene = build_scene(document);
    auto window = NodeId();
    auto photo = NodeId();
    auto above = NodeId();
    {
      auto transaction = Transaction(document);
      window = transaction.append(
        scene.m_group, make_header("Window"), make_rectangle_shape(20, 20));
      auto image = ImageFill();
      image.m_image = generate_node_id();
      image.m_size = Size(40, 40);
      auto shape = make_rectangle_shape(40, 40);
      shape.m_style.m_fill = image;
      photo =
        transaction.append(scene.m_group, make_header("Photo"), shape);
      above = transaction.append(
        scene.m_group, make_header("Above"), make_rectangle_shape(10, 10));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto before = get_world_transform(document, photo);
    auto recorded = require_undoable(
      history, make_mask_command(document, {window, photo}));
    auto group = static_cast<const MaskCommand*>(recorded)->get_group();
    REQUIRE(document.get_children(scene.m_group) ==
      std::vector{scene.m_ellipse, scene.m_text, above, group});
    REQUIRE(document.get_children(group) == std::vector{photo});
    REQUIRE(document.get(group).get_group()->m_mask->m_shapes.front().m_id ==
      window);
    require_near(get_world_transform(document, photo), before);
  }

  TEST_CASE("mask_with_shape") {
    auto document = Document();
    auto scene = build_scene(document);
    auto constraints = Constraints();
    constraints.m_is_custom = true;
    constraints.m_left = true;
    constraints.m_top = true;
    auto top = NodeId();
    auto far = NodeId();
    {
      auto transaction = Transaction(document);
      auto shape = make_rectangle_shape(30, 30);
      shape.m_style.m_fill = SolidFill(make_color(0, 0, 255));
      auto header = make_header("Top", make_translation(20, 15));
      header.m_constraints = constraints;
      header.m_aspect_lock = Size(4, 3);
      top = transaction.append(scene.m_artboard, std::move(header), shape);
      far = transaction.append(scene.m_artboard,
        make_header("Far", make_translation(300, 200)),
        make_rectangle_shape(10, 10));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    REQUIRE(!make_mask_command(document, {scene.m_rectangle}));
    REQUIRE(!make_mask_command(document, {scene.m_rectangle, far}));
    auto before = get_world_transform(document, scene.m_rectangle);
    auto mask_world = get_world_transform(document, top);
    auto command = make_mask_command(document, {top, scene.m_rectangle});
    REQUIRE(command);
    auto recorded = require_undoable(history, std::move(command));
    REQUIRE(history.get_undo_label() == "Mask with Shape");
    auto group = static_cast<const MaskCommand*>(recorded)->get_group();
    REQUIRE(recorded->get_selection() == std::vector{group});
    REQUIRE(!document.find(top));
    auto& node = document.get(group);
    REQUIRE(node.m_header.m_name == "Mask Group 1");
    REQUIRE(node.m_children == std::vector{scene.m_rectangle});
    auto& mask = *node.get_group()->m_mask;
    REQUIRE(mask.m_shapes.size() == 1);
    auto& shape = mask.m_shapes.front();
    REQUIRE(shape.m_id == top);
    REQUIRE(shape.m_name == "Top");
    REQUIRE(shape.m_constraints == constraints);
    REQUIRE(shape.m_aspect_lock == Size(4, 3));
    REQUIRE(shape.m_style->m_fill == Fill(SolidFill(make_color(0, 0, 255))));
    REQUIRE(shape.m_geometry ==
      ShapeGeometry(RectangleShape(Rect(0, 0, 30, 30))));
    require_near(get_world_transform(document, group) * shape.m_transform,
      mask_world);
    require_near(get_world_transform(document, scene.m_rectangle), before);
    auto registry = CommandRegistry();
    add_standard_commands(registry);
    auto ungroup = registry.make("object.ungroup", document, {group});
    REQUIRE(ungroup->get_label() == "Ungroup Mask");
    REQUIRE(registry.make("object.mask", document,
      {scene.m_mask, scene.m_rectangle}) == nullptr);
    require_undoable(history, std::move(ungroup));
    REQUIRE(!document.find(group));
    auto& restored = document.get(top);
    REQUIRE(restored.m_header.m_name == "Top");
    REQUIRE(restored.m_header.m_constraints == constraints);
    REQUIRE(restored.m_header.m_aspect_lock == Size(4, 3));
    REQUIRE(restored.get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(0, 0, 255))));
    require_near(get_world_transform(document, top), mask_world);
    auto children = document.get_children(scene.m_artboard);
    REQUIRE(std::find(children.begin(), children.end(), top) ==
      std::find(children.begin(), children.end(), scene.m_rectangle) + 1);
  }

  TEST_CASE("ungroup_mask_with_several_shapes") {
    auto document = Document();
    auto scene = build_scene(document);
    auto shapes = std::vector<MaskShape>();
    {
      auto transaction = Transaction(document);
      auto group = *document.get(scene.m_mask).get_group();
      shapes.assign(2, group.m_mask->m_shapes.front());
      shapes.front().m_id = generate_node_id();
      shapes.front().m_constraints.m_is_enabled = false;
      shapes.back().m_id = generate_node_id();
      shapes.back().m_constraints.m_is_custom = true;
      shapes.back().m_constraints.m_width = true;
      shapes.back().m_aspect_lock = Size(2, 5);
      group.m_mask->m_shapes = shapes;
      transaction.replace_payload(scene.m_mask, std::move(group));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    require_undoable(
      history, std::make_unique<UngroupCommand>(std::vector{scene.m_mask}));
    for(auto& shape : shapes) {
      auto& header = document.get(shape.m_id).m_header;
      REQUIRE(header.m_constraints == shape.m_constraints);
      REQUIRE(header.m_aspect_lock == shape.m_aspect_lock);
    }
  }

  TEST_CASE("mask_with_boolean") {
    auto document = Document();
    auto scene = build_scene(document);
    auto left = NodeId();
    auto right = NodeId();
    {
      auto transaction = Transaction(document);
      left = transaction.append(scene.m_artboard,
        make_header("Left", make_translation(20, 15)),
        make_rectangle_shape(10, 30));
      right = transaction.append(scene.m_artboard,
        make_header("Right", make_translation(35, 15)),
        make_rectangle_shape(10, 20));
      transaction.commit();
    }
    auto history = History(document);
    auto compound = static_cast<const BooleanCommand*>(
      history.execute(std::make_unique<BooleanCommand>(
        std::vector{left, right}, CompoundOperation::UNION)))->get_compound();
    auto original = document.get(compound);
    auto places = std::vector{get_world_transform(document, compound),
      get_world_transform(document, left),
      get_world_transform(document, right)};
    auto require_restored = [&] (const NodeId& id) {
      auto& restored = document.get(id);
      REQUIRE(restored.m_payload == original.m_payload);
      REQUIRE(restored.m_header.m_name == original.m_header.m_name);
      REQUIRE(restored.m_children.size() == 2);
      auto ids = std::vector{
        id, restored.m_children.front(), restored.m_children.back()};
      for(auto i = std::size_t(0); i != ids.size(); ++i) {
        require_near(get_world_transform(document, ids[i]), places[i]);
      }
      REQUIRE(document.get(ids[1]).m_header.m_name == "Left");
      REQUIRE(document.get(ids[2]).m_header.m_name == "Right");
    };
    auto command = make_mask_command(document, {compound, scene.m_rectangle});
    REQUIRE(command);
    auto group = static_cast<const MaskCommand*>(
      require_undoable(history, std::move(command)))->get_group();
    REQUIRE(!document.find(compound));
    REQUIRE(!document.find(left));
    auto get_mask = [&] (const NodeId& id) {
      return document.get(id).get_group()->m_mask->m_shapes.front();
    };
    auto mask = get_mask(group);
    REQUIRE(get_ids(mask.m_layers) == std::vector{left, right});
    REQUIRE(mask.m_geometry == original.get_shape()->m_geometry);
    auto duplicate = static_cast<const DuplicateCommand*>(
      require_undoable(history, std::make_unique<DuplicateCommand>(
        std::vector{group})))->get_copies().front();
    auto ids = get_ids(get_mask(duplicate).m_layers);
    REQUIRE(ids.size() == 2);
    REQUIRE(ids != std::vector{left, right});
    require_undoable(history, std::make_unique<UngroupCommand>(
      std::vector{duplicate}));
    require_restored(document.get(ids.front()).m_parent);
    auto flip = [&] {
      require_undoable(
        history, make_flip_command(document, std::vector{group}, true));
    };
    flip();
    REQUIRE(get_ids(get_mask(group).m_layers) == std::vector{left, right});
    flip();
    require_undoable(
      history, std::make_unique<UngroupCommand>(std::vector{group}));
    require_restored(compound);
    REQUIRE(document.get(compound).m_children == std::vector{left, right});
  }

  TEST_CASE("ungroupable") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    REQUIRE(is_ungroupable(document, scene.m_group));
    REQUIRE(is_ungroupable(document, scene.m_mask));
    REQUIRE(!is_ungroupable(document, scene.m_instance));
    REQUIRE(!is_ungroupable(document, scene.m_master));
    REQUIRE(!is_ungroupable(document, scene.m_rectangle));
    REQUIRE(!history.execute(std::make_unique<UngroupCommand>(
      std::vector{scene.m_instance})));
  }

  TEST_CASE("group_ungroup") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto nodes = std::vector{scene.m_rectangle, scene.m_group, scene.m_mask};
    auto transforms = std::vector<Matrix>();
    for(auto& id : std::vector{scene.m_rectangle, scene.m_ellipse,
        scene.m_text, scene.m_path}) {
      transforms.push_back(get_world_transform(document, id));
    }
    auto group = history.execute(std::make_unique<GroupCommand>(nodes));
    REQUIRE(group);
    REQUIRE(document.get(group->get_selection()->front()).m_header.m_name ==
      "Group 1");
    REQUIRE(history.execute(std::make_unique<GroupCommand>(
      std::vector{scene.m_instance})));
    REQUIRE(document.get(document.get_children(scene.m_artboard).back()).
      m_header.m_name == "Group 2");
    history.undo();
    REQUIRE(history.execute(std::make_unique<UngroupCommand>(
      *group->get_selection())));
    REQUIRE(document.get_children(scene.m_artboard) == std::vector{
      scene.m_rectangle, scene.m_group, scene.m_mask, scene.m_instance});
    auto i = std::size_t(0);
    for(auto& id : std::vector{scene.m_rectangle, scene.m_ellipse,
        scene.m_text, scene.m_path}) {
      require_near(get_world_transform(document, id), transforms[i]);
      ++i;
    }
  }

  TEST_CASE("delete") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto command = require_undoable(history, std::make_unique<DeleteCommand>(
      std::vector{scene.m_ellipse, scene.m_rectangle, scene.m_group}));
    REQUIRE(history.get_undo_label() == "Delete");
    REQUIRE(!document.find(scene.m_rectangle));
    REQUIRE(!document.find(scene.m_ellipse));
    REQUIRE(document.get_prototype().m_interactions.empty());
    REQUIRE(command->get_selection() == std::vector<NodeId>());
  }

  TEST_CASE("delete_emptied_parents") {
    auto document = Document();
    auto scene = build_scene(document);
    auto inner = NodeId();
    auto dot = NodeId();
    {
      auto transaction = Transaction(document);
      inner = transaction.append(scene.m_group, make_header("Inner"), Group());
      dot = transaction.append(inner, make_header("Dot"),
        make_rectangle_shape(5, 5));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    require_undoable(history,
      std::make_unique<DeleteCommand>(std::vector{dot}, true));
    REQUIRE(!document.find(inner));
    REQUIRE(document.find(scene.m_group));
    history.undo();
    require_undoable(history, std::make_unique<DeleteCommand>(
      std::vector{scene.m_ellipse, dot, scene.m_text}, true));
    REQUIRE(!document.find(scene.m_group));
    REQUIRE(document.find(scene.m_artboard));
    history.undo();
    history.execute(std::make_unique<DeleteCommand>(std::vector{dot}));
    REQUIRE(document.get(inner).m_children.empty());
    history.undo();
    require_undoable(history,
      std::make_unique<DeleteCommand>(std::vector{scene.m_path}, true));
    REQUIRE(document.find(scene.m_mask));
    auto commands = CommandRegistry();
    add_standard_commands(commands);
    REQUIRE(history.execute(
      commands.make("edit.delete", document, std::vector{dot})));
    REQUIRE(!document.find(inner));
  }

  TEST_CASE("delete_emptied_cell") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto grid = history.execute(std::make_unique<RepeatGridCommand>(
      std::vector{scene.m_rectangle}))->get_selection()->front();
    auto cell = document.get(grid).m_children.front();
    auto layer = document.get(cell).m_children.front();
    require_undoable(history,
      std::make_unique<DeleteCommand>(std::vector{layer}, true));
    REQUIRE(!document.find(grid));
  }

  TEST_CASE("move_emptying_parents") {
    auto document = Document();
    auto scene = build_scene(document);
    auto board = NodeId();
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(600, 50, 100, 100);
      board = transaction.append(NodeId(), make_header("Board"), artboard);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    require_undoable(history, std::make_unique<ReparentCommand>(
      std::vector{scene.m_ellipse, scene.m_text}, scene.m_artboard, 0,
      EmptiedParents::ALL));
    REQUIRE(!document.find(scene.m_group));
    history.undo();
    history.execute(std::make_unique<ReparentCommand>(
      std::vector{scene.m_ellipse, scene.m_text}, scene.m_artboard, 0));
    REQUIRE(document.get(scene.m_group).m_children.empty());
    history.undo();
    auto children = document.get(scene.m_artboard).m_children;
    require_undoable(history, std::make_unique<ReparentCommand>(
      children, board, 0, EmptiedParents::ALL));
    REQUIRE(!document.find(scene.m_artboard));
  }

  TEST_CASE("group_emptying_parents") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    require_undoable(history, std::make_unique<GroupCommand>(
      std::vector{scene.m_ellipse, scene.m_text, scene.m_mask}));
    REQUIRE(!document.find(scene.m_group));
    history.undo();
    require_undoable(history, std::make_unique<RepeatGridCommand>(
      std::vector{scene.m_ellipse, scene.m_text, scene.m_mask}));
    REQUIRE(!document.find(scene.m_group));
    history.undo();
    auto group = history.execute(std::make_unique<GroupCommand>(
      std::vector{scene.m_ellipse, scene.m_text}))->get_selection()->front();
    REQUIRE(document.get(group).m_parent == scene.m_group);
    history.undo();
    auto board = NodeId();
    auto dot = NodeId();
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(600, 50, 100, 100);
      board = transaction.append(NodeId(), make_header("Board"), artboard);
      dot = transaction.append(board, make_header("Dot"),
        make_rectangle_shape(5, 5));
      transaction.commit();
    }
    auto nodes = document.get(scene.m_artboard).m_children;
    nodes.push_back(dot);
    require_undoable(history, std::make_unique<GroupCommand>(nodes));
    REQUIRE(document.get(scene.m_artboard).m_children.empty());
  }

  TEST_CASE("duplicate") {
    auto document = Document();
    auto scene = build_scene(document);
    auto state_child = document.get_children(scene.m_state_tree).front();
    {
      auto transaction = Transaction(document);
      auto group = *document.get(scene.m_instance).get_group();
      auto& overrides = group.m_component_instance->m_states.front().
        m_overrides;
      overrides.m_added.push_back(state_child);
      overrides.m_owners.emplace(state_child, scene.m_state_tree);
      transaction.replace_payload(scene.m_instance, std::move(group));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto command = require_undoable(history,
      std::make_unique<DuplicateCommand>(
        std::vector{scene.m_instance, scene.m_rectangle}, Point(0, 0),
        DuplicateMode::PROTOTYPE));
    REQUIRE(history.get_undo_label() == "Duplicate");
    auto& duplicate = static_cast<const DuplicateCommand&>(*command);
    auto& mapping = duplicate.get_mapping();
    REQUIRE(mapping.size() == 5);
    auto rectangle = mapping.at(scene.m_rectangle);
    auto instance = mapping.at(scene.m_instance);
    auto reference = mapping.at(scene.m_reference);
    auto tree = mapping.at(scene.m_state_tree);
    REQUIRE(duplicate.get_copies() == std::vector{rectangle, instance});
    REQUIRE(command->get_selection() == duplicate.get_copies());
    REQUIRE(document.get_children(scene.m_artboard) == std::vector{
      scene.m_rectangle, rectangle, scene.m_group, scene.m_mask,
      scene.m_instance, instance});
    REQUIRE(document.get(rectangle).m_header.m_name == "Rectangle");
    REQUIRE(document.get(rectangle).m_header.m_transform ==
      make_translation(10, 10));
    REQUIRE(document.get_children(instance) == std::vector{reference});
    REQUIRE(document.get(reference).get_reference()->m_source ==
      scene.m_background);
    auto& copy =
      *document.get(instance).get_group()->m_component_instance;
    REQUIRE(copy.m_sync_map == std::map<NodeId, NodeId>{
      {instance, scene.m_master}, {reference, scene.m_background}});
    REQUIRE(copy.m_states.front().m_tree == tree);
    REQUIRE(copy.m_states.front().m_overrides.m_owners ==
      std::map<NodeId, NodeId>{{mapping.at(state_child), tree}});
    REQUIRE(document.find(tree));
    REQUIRE(document.get(tree).m_parent.is_nil());
    REQUIRE(document.get_children(tree).size() == 1);
    auto& interactions = document.get_prototype().m_interactions;
    REQUIRE(interactions.size() == 2);
    REQUIRE(interactions.back().m_owner == rectangle);
    REQUIRE(interactions.back().m_id != scene.m_interaction);
    REQUIRE(interactions.back().m_action ==
      Action(ArtboardTransition(scene.m_artboard)));
    history.execute(
      std::make_unique<DuplicateCommand>(std::vector{scene.m_rectangle}));
    REQUIRE(document.get_prototype().m_interactions.size() == 2);
  }

  TEST_CASE("duplicate_kept_interior") {
    auto document = Document();
    auto scene = build_scene(document);
    auto outline = make_rectangle(Rect(0, 0, 1, 1));
    auto badge = NodeId();
    {
      auto transaction = Transaction(document);
      badge = transaction.append(
        scene.m_artboard, make_header("Badge"), Group());
      auto compound = Shape();
      compound.m_geometry =
        CompoundShape(CompoundOperation::UNION, Shared(outline));
      auto shape =
        transaction.append(badge, make_header("Union"), compound);
      transaction.append(
        shape, make_header("Left"), make_rectangle_shape(20, 20));
      transaction.append(shape, make_header("Right", make_translation(10, 0)),
        make_rectangle_shape(20, 20));
      transaction.commit();
      document.clear_history();
    }
    auto get_outline = [&] (const NodeId& id) {
      auto& shape = *find_rendered_node(document, id)->get_shape();
      return *std::get<CompoundShape>(shape.m_geometry).m_path;
    };
    auto history = History(document);
    auto command = require_undoable(
      history, std::make_unique<DuplicateCommand>(std::vector{badge}));
    auto copies =
      static_cast<const DuplicateCommand&>(*command).get_copies();
    REQUIRE(copies.size() == 1);
    REQUIRE(command->get_kept_interiors() == copies);
    REQUIRE(get_outline(document.get(copies.front()).m_children.front()) ==
      outline);
    command = history.execute(std::make_unique<RepeatGridCommand>(
      std::vector{badge}));
    auto grid = command->get_selection()->front();
    auto cell = document.get(document.get(grid).m_children.front()).
      m_children.front();
    auto duplicate = [&] (const NodeId& id) {
      auto command = require_undoable(
        history, std::make_unique<DuplicateCommand>(std::vector{id}));
      auto copies =
        static_cast<const DuplicateCommand&>(*command).get_copies();
      REQUIRE(copies.size() == 1);
      REQUIRE(command->get_kept_interiors() == copies);
      REQUIRE(get_outline(copies.front()) == outline);
    };
    duplicate(cell);
    auto main = static_cast<const MakeComponentCommand&>(*history.execute(
      std::make_unique<MakeComponentCommand>(std::vector{grid}))).get_main();
    command = history.execute(
      std::make_unique<DuplicateCommand>(std::vector{main}));
    auto instance =
      static_cast<const DuplicateCommand&>(*command).get_copies().front();
    auto repeated = document.get(instance).m_children.front();
    duplicate(document.get(document.get(repeated).m_children.front()).
      m_children.front());
  }

  TEST_CASE("duplicate_names") {
    auto document = Document();
    auto scene = build_scene(document);
    rename(document, scene.m_rectangle, "Rectangle 1");
    rename(document, scene.m_group, "Group 4");
    rename(document, scene.m_ellipse, "Ellipse 1");
    rename(document, scene.m_mask, "Mask Group 2");
    rename(document, scene.m_path, "Path 1");
    auto history = History(document);
    auto command = history.execute(std::make_unique<DuplicateCommand>(
      std::vector{scene.m_rectangle, scene.m_group, scene.m_mask,
        scene.m_instance, scene.m_loose}));
    auto& mapping = static_cast<const DuplicateCommand&>(*command).
      get_mapping();
    auto get_name = [&] (const NodeId& id) {
      return document.get(mapping.at(id)).m_header.m_name;
    };
    REQUIRE(get_name(scene.m_rectangle) == "Rectangle 2");
    REQUIRE(get_name(scene.m_group) == "Group 5");
    REQUIRE(get_name(scene.m_ellipse) == "Ellipse 1");
    REQUIRE(get_name(scene.m_text) == "Text");
    REQUIRE(get_name(scene.m_mask) == "Mask Group 3");
    REQUIRE(get_name(scene.m_path) == "Path 2");
    REQUIRE(get_name(scene.m_instance) == "Button \xE2\x80\x93 1");
    REQUIRE(get_name(scene.m_loose) == "Loose");
    auto unnamed = history.execute(std::make_unique<DuplicateCommand>(
      std::vector{scene.m_rectangle}, Point(0, 0), DuplicateMode::CLONE));
    REQUIRE(document.get(unnamed->get_selection()->front()).m_header.
      m_name == "Rectangle 1");
  }

  TEST_CASE("duplicate_disabled_naming") {
    auto document = Document();
    auto scene = build_scene(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(scene.m_rectangle).m_header;
      header.m_name = "Rectangle 1";
      header.m_has_custom_name = false;
      header.m_is_naming_disabled = true;
      transaction.replace_header(header);
      transaction.commit();
    }
    auto history = History(document);
    auto command = history.execute(
      std::make_unique<DuplicateCommand>(std::vector{scene.m_rectangle}));
    auto& copy = document.get(command->get_selection()->front()).m_header;
    REQUIRE(copy.m_name == "Rectangle 1");
    REQUIRE(copy.m_is_naming_disabled);
  }

  TEST_CASE("duplicate_mask_names") {
    auto document = Document();
    auto scene = build_scene(document);
    rename(document, scene.m_mask, "Group 7");
    auto history = History(document);
    auto command = history.execute(
      std::make_unique<DuplicateCommand>(std::vector{scene.m_mask}));
    REQUIRE(document.get(command->get_selection()->front()).m_header.
      m_name == "Group 8");
    rename(document, scene.m_mask, "Mask Group");
    command = history.execute(
      std::make_unique<DuplicateCommand>(std::vector{scene.m_mask}));
    REQUIRE(document.get(command->get_selection()->front()).m_header.
      m_name == "Mask Group 1");
  }

  TEST_CASE("duplicate_mask_overrides") {
    auto document = Document();
    auto scene = build_scene(document);
    {
      auto transaction = Transaction(document);
      auto group = *document.get(scene.m_mask).get_group();
      group.m_mask->m_shapes.front().m_id = generate_node_id();
      transaction.replace_payload(scene.m_mask, std::move(group));
      transaction.commit();
      document.clear_history();
    }
    auto editor = History(document);
    editor.execute(
      std::make_unique<GroupCommand>(std::vector{scene.m_mask}));
    auto main = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{
        document.get(scene.m_mask).m_parent}))).get_main();
    auto command = editor.execute(
      std::make_unique<DuplicateCommand>(std::vector{main}));
    auto instance =
      static_cast<const DuplicateCommand&>(*command).get_copies().front();
    auto mask = document.get(instance).m_children.front();
    auto get_shape = [&] (const NodeId& id) {
      return document.get(id).get_group()->m_mask->m_shapes.front().m_id;
    };
    auto get_overrides = [&] () -> auto& {
      return document.get(instance).get_group()->m_component_instance->
        m_overrides;
    };
    {
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, mask);
      auto group = *document.get(instance).get_group();
      group.m_component_instance->m_overrides.m_properties[get_shape(mask)] =
        std::vector<std::string>{"fill"};
      transaction.replace_payload(instance, std::move(group));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    command = require_undoable(
      history, std::make_unique<DuplicateCommand>(std::vector{mask}));
    auto copy =
      static_cast<const DuplicateCommand&>(*command).get_copies().front();
    REQUIRE(get_shape(copy) != get_shape(mask));
    REQUIRE(get_overrides().m_properties.at(get_shape(mask)) ==
      std::vector<std::string>{"fill"});
    REQUIRE(get_overrides().m_properties.at(get_shape(copy)) ==
      std::vector<std::string>{"fill"});
  }

  TEST_CASE("duplicate_artboards") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto command = require_undoable(history, std::make_unique<DuplicateCommand>(
      std::vector{scene.m_artboard}, Rect(0, 0, 2000, 1000),
      DuplicateMode::DESIGN));
    auto copy = command->get_selection()->front();
    auto& node = document.get(copy);
    REQUIRE(node.m_header.m_name == "Artboard \xE2\x80\x93 1");
    REQUIRE(node.get_artboard()->m_frame == Rect(570, 50, 400, 300));
    REQUIRE(node.get_artboard()->m_layout_grid ==
      make_initial_grid(*node.get_artboard()));
    REQUIRE(!document.get(scene.m_artboard).get_artboard()->m_layout_grid);
    REQUIRE(document.get_canvas() ==
      std::vector{scene.m_artboard, copy, scene.m_loose});
    REQUIRE(document.get(node.m_children.front()).m_header.m_name ==
      "Rectangle");
    REQUIRE(get_world_transform(document, node.m_children.front()) ==
      make_translation(580, 60));
    auto over = history.execute(
      std::make_unique<DuplicateCommand>(std::vector{scene.m_artboard}));
    auto& overlapping = document.get(over->get_selection()->front());
    REQUIRE(overlapping.m_header.m_name == "Artboard \xE2\x80\x93 2");
    REQUIRE(overlapping.get_artboard()->m_frame == Rect(100, 50, 400, 300));
    auto prototype = history.execute(std::make_unique<DuplicateCommand>(
      std::vector{scene.m_artboard}, Point(0, 0), DuplicateMode::PROTOTYPE));
    REQUIRE(!document.get(prototype->get_selection()->front()).
      get_artboard()->m_layout_grid);
  }

  TEST_CASE("duplicate_references") {
    auto document = Document();
    auto group = NodeId();
    auto shape = NodeId();
    auto reference = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(NodeId(), make_header("Group"), Group());
      shape = transaction.append(
        group, make_header("Shape"), make_rectangle_shape(5, 5));
      reference = transaction.append(group, make_header("Reference",
        make_translation(10, 0)), Reference(shape, make_translation(10, 0)));
      transaction.commit();
    }
    auto history = History(document);
    auto command = require_undoable(history,
      std::make_unique<DuplicateCommand>(std::vector{group}, Point(0, 20)));
    auto& duplicate = static_cast<const DuplicateCommand&>(*command);
    auto& mapping = duplicate.get_mapping();
    auto copy = mapping.at(group);
    REQUIRE(document.get_canvas() == std::vector{group, copy});
    REQUIRE(document.get(mapping.at(reference)).get_reference()->m_source ==
      mapping.at(shape));
    REQUIRE(document.get(reference).get_reference()->m_source == shape);
    REQUIRE(get_world_transform(document, copy) == make_translation(0, 20));
    REQUIRE(get_world_bounds(document, mapping.at(reference)) ==
      Rect(10, 20, 5, 5));
  }
}

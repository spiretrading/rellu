#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Io/XdValues.hpp"
#include "Rellu/Prototype/InteractionCommands.hpp"
#include "../CommandsTests/Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  NodeId add_artboard(Document& document, const char* name) {
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(600, 0, 100, 100);
    auto id = transaction.append(NodeId(), make_header(name), artboard);
    transaction.commit();
    document.clear_history();
    return id;
  }
}

TEST_SUITE("InteractionCommands") {
  TEST_CASE("default_interaction") {
    auto owner = generate_node_id();
    auto destination = generate_node_id();
    auto interaction = make_default_interaction(owner, destination);
    REQUIRE(interaction.m_id.is_nil());
    REQUIRE(interaction.m_owner == owner);
    REQUIRE(std::holds_alternative<TapTrigger>(interaction.m_trigger));
    REQUIRE(interaction.m_is_enabled);
    REQUIRE(interaction.m_action == Action(ArtboardTransition(destination,
      Animation(Transition::DISSOLVE, Easing::EASE_OUT, 0.30000001192092896))));
  }

  TEST_CASE("add") {
    auto document = Document();
    auto scene = build_scene(document);
    auto second = add_artboard(document, "Second");
    auto history = History(document);
    auto command = std::make_unique<AddInteractionCommand>(
      make_default_interaction(scene.m_ellipse, second));
    auto id = command->get_interaction().m_id;
    REQUIRE(!id.is_nil());
    require_undoable(history, std::move(command));
    auto interactions = get_interactions(document, scene.m_ellipse);
    REQUIRE(interactions.size() == 1);
    REQUIRE(interactions.front()->m_id == id);
    REQUIRE(get_interactions(document, scene.m_rectangle).size() == 1);
  }

  TEST_CASE("paste_interactions") {
    auto document = Document();
    auto scene = build_scene(document);
    auto second = add_artboard(document, "Second");
    auto history = History(document);
    auto tap = make_default_interaction(scene.m_ellipse, second);
    tap.m_id = generate_node_id();
    auto keys = tap;
    auto key = KeyTrigger();
    key.m_keys = "A";
    keys.m_trigger = key;
    auto own = tap;
    own.m_action = ArtboardTransition(scene.m_artboard);
    REQUIRE(!make_paste_interactions_command(
      document, {own}, {scene.m_ellipse}));
    auto command = make_paste_interactions_command(
      document, {tap, keys}, {scene.m_rectangle, scene.m_path});
    REQUIRE(command);
    REQUIRE(command->get_label() == "Paste Interaction");
    require_undoable(history, std::move(command));
    auto rectangle = get_interactions(document, scene.m_rectangle);
    REQUIRE(rectangle.size() == 2);
    REQUIRE(std::holds_alternative<KeyTrigger>(rectangle.back()->m_trigger));
    auto path = get_interactions(document, scene.m_path);
    REQUIRE(path.size() == 2);
    REQUIRE(path.front()->m_id != tap.m_id);
    REQUIRE(path.front()->m_action == tap.m_action);
  }

  TEST_CASE("add_without_artboard") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    REQUIRE_THROWS_AS(history.execute(std::make_unique<AddInteractionCommand>(
      make_default_interaction(scene.m_ellipse, scene.m_rectangle))),
      std::invalid_argument);
    REQUIRE(history.get_undo_count() == 0);
  }

  TEST_CASE("multiple") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto hover = Interaction(NodeId(), scene.m_rectangle, HoverTrigger(),
      StateTransition(generate_node_id(),
        Animation(Transition::AUTO_ANIMATE, Easing::SNAP, 0.2)));
    require_undoable(
      history, std::make_unique<AddInteractionCommand>(hover));
    auto interactions = get_interactions(document, scene.m_rectangle);
    REQUIRE(interactions.size() == 2);
    REQUIRE(interactions[0]->m_id == scene.m_interaction);
    REQUIRE(std::holds_alternative<HoverTrigger>(interactions[1]->m_trigger));
  }

  TEST_CASE("set") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto interaction = *get_interactions(document, scene.m_rectangle).front();
    interaction.m_trigger = TimeTrigger(2);
    auto& transition = std::get<ArtboardTransition>(interaction.m_action);
    transition.m_animation =
      Animation(Transition::SLIDE_LEFT, Easing::EASE_IN_OUT, 0.6);
    require_undoable(
      history, std::make_unique<SetInteractionCommand>(interaction));
    REQUIRE(*get_interactions(document, scene.m_rectangle).front() ==
      interaction);
    REQUIRE(!history.execute(
      std::make_unique<SetInteractionCommand>(interaction)));
    interaction.m_id = generate_node_id();
    REQUIRE_THROWS_AS(history.execute(
      std::make_unique<SetInteractionCommand>(interaction)),
      std::invalid_argument);
  }

  TEST_CASE("change_trigger") {
    auto owner = generate_node_id();
    auto layer = generate_node_id();
    auto scroll = Interaction(NodeId(), owner, TapTrigger(), ScrollTransition(
      layer, -20, Animation(Transition::DISSOLVE, Easing::EASE_IN, 0.6)));
    auto dragged = change_trigger(scroll, DragTrigger());
    REQUIRE(dragged.m_trigger == Trigger(DragTrigger()));
    REQUIRE(dragged.m_action == Action(ArtboardTransition(NodeId(),
      Animation(Transition::AUTO_ANIMATE, Easing::LINEAR, 0.6))));
    auto hovered = change_trigger(scroll, HoverTrigger());
    REQUIRE(hovered.m_trigger == Trigger(HoverTrigger()));
    REQUIRE(hovered.m_action == Action(StateTransition(StateId(),
      Animation(Transition::AUTO_ANIMATE, Easing::EASE_IN, 0.6))));
    auto timed = change_trigger(scroll, TimeTrigger(1));
    REQUIRE(timed.m_trigger == Trigger(TapTrigger()));
    REQUIRE(timed.m_action == scroll.m_action);
    auto keyed = change_trigger(scroll, KeyTrigger());
    REQUIRE(keyed.m_trigger == Trigger(KeyTrigger()));
    REQUIRE(keyed.m_action == scroll.m_action);
    auto artboard = generate_node_id();
    auto transition = Interaction(NodeId(), owner, TapTrigger(),
      ArtboardTransition(artboard,
        Animation(Transition::SLIDE_LEFT, Easing::EASE_IN, 0.6), true));
    REQUIRE(change_trigger(transition, DragTrigger()).m_action ==
      Action(ArtboardTransition(artboard,
        Animation(Transition::AUTO_ANIMATE, Easing::LINEAR, 0.6), true)));
    REQUIRE(change_trigger(transition, HoverTrigger()).m_action ==
      Action(StateTransition(StateId(),
        Animation(Transition::AUTO_ANIMATE, Easing::EASE_IN, 0.6))));
    REQUIRE(change_trigger(transition, KeyTrigger()).m_action ==
      transition.m_action);
    auto overlay = Interaction(NodeId(), owner, TapTrigger(), Overlay(artboard,
      Point(10, 20), Animation(Transition::DISSOLVE, Easing::EASE_OUT, 0.4)));
    REQUIRE(change_trigger(overlay, DragTrigger()).m_action ==
      Action(ArtboardTransition(artboard,
        Animation(Transition::AUTO_ANIMATE, Easing::LINEAR, 0.4))));
    auto link = Interaction(NodeId(), owner, TapTrigger(), Hyperlink("x"));
    REQUIRE(change_trigger(link, DragTrigger()).m_action ==
      Action(ArtboardTransition(NodeId(), Animation(Transition::AUTO_ANIMATE,
        Easing::LINEAR, DEFAULT_DURATION))));
    auto state = Interaction(NodeId(), owner, TapTrigger(), StateTransition(
      generate_node_id(), Animation(Transition::DISSOLVE, Easing::SNAP, 1)));
    REQUIRE(change_trigger(state, HoverTrigger()).m_action == state.m_action);
    REQUIRE(change_trigger(state, TimeTrigger(2)).m_action ==
      Action(ArtboardTransition(NodeId(),
        Animation(Transition::DISSOLVE, Easing::SNAP, 1))));
  }

  TEST_CASE("default_interaction_selection") {
    auto document = Document();
    auto scene = build_scene(document);
    auto second = add_artboard(document, "Second");
    REQUIRE(find_default_interaction(document, scene.m_rectangle) ==
      scene.m_interaction);
    REQUIRE(find_default_interaction(document, scene.m_ellipse).is_nil());
    auto history = History(document);
    auto destination = std::get<ArtboardTransition>(get_interactions(
      document, scene.m_rectangle).front()->m_action).m_destination;
    auto keys = Interaction(NodeId(), scene.m_rectangle, KeyTrigger("B"),
      ArtboardTransition(destination, make_default_animation()));
    auto drag = Interaction(NodeId(), scene.m_rectangle, DragTrigger(),
      ArtboardTransition(destination, make_default_animation()));
    auto add = [&] (Interaction interaction) {
      auto command = std::make_unique<AddInteractionCommand>(
        std::move(interaction));
      auto id = command->get_interaction().m_id;
      REQUIRE(history.execute(std::move(command)));
      return id;
    };
    add(keys);
    auto dragged = add(drag);
    REQUIRE(find_default_interaction(document, scene.m_rectangle) ==
      scene.m_interaction);
    REQUIRE(history.execute(
      std::make_unique<RemoveInteractionCommand>(scene.m_interaction)));
    REQUIRE(find_default_interaction(document, scene.m_rectangle) == dragged);
    add(Interaction(NodeId(), scene.m_rectangle, TapTrigger(),
      ArtboardTransition(second, make_default_animation())));
    REQUIRE(find_default_interaction(document, scene.m_rectangle).is_nil());
  }

  TEST_CASE("wired_interactions") {
    auto document = Document();
    auto scene = build_scene(document);
    auto second = add_artboard(document, "Second");
    auto drawn = make_wired_interaction(
      document, scene.m_rectangle, second, false, nullptr);
    REQUIRE(drawn.m_owner == scene.m_rectangle);
    REQUIRE(std::holds_alternative<DragTrigger>(drawn.m_trigger));
    REQUIRE(drawn.m_action == Action(ArtboardTransition(second, Animation(
      Transition::AUTO_ANIMATE, Easing::EASE_OUT, DEFAULT_DURATION))));
    auto first = make_wired_interaction(
      document, scene.m_ellipse, second, false, nullptr);
    REQUIRE(std::holds_alternative<TapTrigger>(first.m_trigger));
    REQUIRE(first.m_action ==
      Action(ArtboardTransition(second, make_empty_animation())));
    auto last = Interaction(NodeId(), scene.m_rectangle, TapTrigger(),
      Overlay(NodeId(), Point(5, 5), make_default_animation()));
    auto overlaid = make_wired_interaction(
      document, scene.m_rectangle, second, false, &last);
    REQUIRE(std::holds_alternative<KeyTrigger>(overlaid.m_trigger));
    REQUIRE(overlaid.m_action == Action(
      Overlay(second, Point(0, 0), make_default_animation())));
    auto scrolled = retarget_interaction(document, drawn, scene.m_ellipse);
    REQUIRE(std::holds_alternative<TapTrigger>(scrolled.m_trigger));
    auto scroll = std::get_if<ScrollTransition>(&scrolled.m_action);
    REQUIRE(scroll);
    REQUIRE(scroll->m_destination == scene.m_group);
    REQUIRE(scroll->m_animation.m_transition == Transition::DISSOLVE);
    auto previous = Interaction(NodeId(), scene.m_rectangle, KeyTrigger("A"),
      PreviousArtboard());
    REQUIRE(retarget_interaction(document, previous, second).m_action ==
      Action(ArtboardTransition(second, make_empty_animation())));
  }

  TEST_CASE("wire_labels") {
    auto owner = generate_node_id();
    auto transition = Action(
      ArtboardTransition(generate_node_id(), make_default_animation()));
    auto make = [&] (Trigger trigger) {
      return Interaction(generate_node_id(), owner, std::move(trigger),
        transition);
    };
    auto keys = make(KeyTrigger("Ctrl+K"));
    auto late = make(TimeTrigger(2));
    auto early = make(TimeTrigger(1));
    auto tap = make(TapTrigger());
    auto pad =
      make(KeyTrigger("\xF0\x9F\x8E\xAE A", KeyDevice::DUALSHOCK_4));
    auto blank = make(KeyTrigger());
    auto other = make(KeyTrigger());
    auto wire = std::vector<const Interaction*>({&keys, &late, &early, &tap});
    REQUIRE(label_interactions(wire) == std::vector<std::string>({"Tap",
      "Time - 1", "Time - 2", "Keys \xE2\x80\x94 Ctrl+K"}));
    REQUIRE(summarize_wire(wire) ==
      "Tap, Time (2), Keys \xE2\x80\x94 Ctrl+K");
    REQUIRE(summarize_wire({&keys, &keys}) ==
      "Keys \xE2\x80\x94 Ctrl+K (2)");
    wire.push_back(&pad);
    REQUIRE(label_interactions(wire).back() == "PlayStation \xE2\x80\x94 A");
    REQUIRE(summarize_wire(wire) == "Tap, Time (2), "
      "Keys \xE2\x80\x94 Ctrl+K, PlayStation \xE2\x80\x94 A");
    REQUIRE(label_interactions({&blank, &other}) ==
      std::vector<std::string>({"Keys & Gamepad - 1", "Keys & Gamepad - 2"}));
    REQUIRE(summarize_wire({&blank}) == "Keys & Gamepad");
    REQUIRE(summarize_wire({&blank, &other}) == "Keys & Gamepad (2)");
  }

  TEST_CASE("wires") {
    auto document = Document();
    auto scene = build_scene(document);
    auto second = add_artboard(document, "Second");
    auto destination = std::get<ArtboardTransition>(get_interactions(
      document, scene.m_rectangle).front()->m_action).m_destination;
    auto history = History(document);
    auto add = [&] (Trigger trigger, Action action) {
      auto command = std::make_unique<AddInteractionCommand>(Interaction(
        NodeId(), scene.m_rectangle, std::move(trigger), std::move(action)));
      auto id = command->get_interaction().m_id;
      REQUIRE(history.execute(std::move(command)));
      return id;
    };
    auto keys = add(KeyTrigger("B"),
      ArtboardTransition(destination, make_default_animation()));
    auto back = add(DragTrigger(), PreviousArtboard());
    auto link = add(HoverTrigger(), Hyperlink("https://example.com"));
    auto other = add(TimeTrigger(1),
      ArtboardTransition(second, make_default_animation()));
    auto ids = [&] (const InteractionId& id) {
      auto result = std::vector<InteractionId>();
      for(auto& interaction : document.get_prototype().m_interactions) {
        if(interaction.m_id == id) {
          for(auto member : get_wire(document, interaction)) {
            result.push_back(member->m_id);
          }
        }
      }
      return result;
    };
    REQUIRE(ids(keys) == std::vector({scene.m_interaction, keys}));
    REQUIRE(ids(link) == std::vector({back, link}));
    REQUIRE(ids(other) == std::vector({other}));
    REQUIRE(get_wire_destination(
      *get_interactions(document, scene.m_rectangle)[2]).is_nil());
    REQUIRE(find_default_interaction(document, scene.m_rectangle).is_nil());
    REQUIRE(find_next_interaction(document, {keys}) == scene.m_interaction);
    REQUIRE(find_next_interaction(document, {scene.m_interaction}) == keys);
    REQUIRE(find_next_interaction(
      document, {scene.m_interaction, keys}).is_nil());
    REQUIRE(find_next_interaction(document, {back}) == link);
    REQUIRE(find_next_interaction(document, {keys, back}).is_nil());
    REQUIRE(find_next_interaction(document, {other}).is_nil());
  }

  TEST_CASE("scroll_offset") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto interaction = *get_interactions(document, scene.m_rectangle).front();
    interaction.m_action =
      ScrollTransition(scene.m_ellipse, 0, make_default_animation());
    REQUIRE(history.execute(
      std::make_unique<SetInteractionCommand>(interaction)));
    auto get_offset = [&] {
      return std::get<ScrollTransition>(
        get_interactions(document, scene.m_rectangle).front()->m_action).
          m_offset;
    };
    require_undoable(history,
      std::make_unique<SetScrollOffsetCommand>(interaction.m_id, -10));
    REQUIRE(get_offset() == -10);
    REQUIRE(history.get_undo_label() == "Y-Offset");
    history.seal();
    REQUIRE(history.execute(
      std::make_unique<SetScrollOffsetCommand>(interaction.m_id, -15)));
    REQUIRE(history.merge(
      std::make_unique<SetScrollOffsetCommand>(interaction.m_id, -20)));
    REQUIRE(get_offset() == -20);
    REQUIRE(history.get_undo_count() == 3);
    REQUIRE(history.undo());
    REQUIRE(get_offset() == -10);
    REQUIRE(!history.execute(
      std::make_unique<SetScrollOffsetCommand>(interaction.m_id, -10)));
    REQUIRE_THROWS_AS(history.execute(std::make_unique<SetScrollOffsetCommand>(
      generate_node_id(), 5)), std::invalid_argument);
  }

  TEST_CASE("remove") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    require_undoable(history,
      std::make_unique<RemoveInteractionCommand>(scene.m_interaction));
    REQUIRE(document.get_prototype().m_interactions.empty());
    REQUIRE_THROWS_AS(history.execute(
      std::make_unique<RemoveInteractionCommand>(scene.m_interaction)),
      std::invalid_argument);
  }

  TEST_CASE("flow_name") {
    auto prototype = Prototype();
    REQUIRE(make_flow_name(prototype) == "Flow 1");
    prototype.m_flows.push_back(Flow(generate_node_id(), "Flow 1"));
    prototype.m_flows.push_back(Flow(generate_node_id(), "Flow 3"));
    prototype.m_flows.push_back(Flow(generate_node_id(), "Flow 2x"));
    REQUIRE(make_flow_name(prototype) == "Flow 2");
  }

  TEST_CASE("flows") {
    auto document = Document();
    auto scene = build_scene(document);
    auto second = add_artboard(document, "Second");
    auto history = History(document);
    require_undoable(history,
      std::make_unique<AddFlowCommand>(scene.m_artboard, std::string()));
    require_undoable(
      history, std::make_unique<AddFlowCommand>(second, "Checkout"));
    REQUIRE(document.get_prototype().m_flows == std::vector<Flow>(
      {Flow(scene.m_artboard, "Flow 1"), Flow(second, "Checkout")}));
    REQUIRE(find_flow(document, second)->m_name == "Checkout");
    REQUIRE(!history.execute(
      std::make_unique<AddFlowCommand>(second, "Other")));
    require_undoable(
      history, std::make_unique<RenameFlowCommand>(second, "Pay"));
    REQUIRE(find_flow(document, second)->m_name == "Pay");
    require_undoable(
      history, std::make_unique<RemoveFlowCommand>(scene.m_artboard));
    REQUIRE(!find_flow(document, scene.m_artboard));
    REQUIRE_THROWS_AS(history.execute(std::make_unique<RenameFlowCommand>(
      scene.m_artboard, "Gone")), std::invalid_argument);
    REQUIRE_THROWS_AS(history.execute(std::make_unique<AddFlowCommand>(
      scene.m_rectangle, "Shape")), std::invalid_argument);
  }

  TEST_CASE("home_artboard") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    require_undoable(history,
      std::make_unique<SetHomeArtboardCommand>(scene.m_artboard));
    REQUIRE(document.get_prototype().m_home_artboard == scene.m_artboard);
    require_undoable(history, std::make_unique<AddFlowCommand>(
      scene.m_artboard, std::string()));
    require_undoable(history,
      std::make_unique<RemoveFlowCommand>(scene.m_artboard));
    REQUIRE(document.get_prototype().m_home_artboard.is_nil());
  }

  TEST_CASE("wire_with_flow") {
    auto document = Document();
    auto scene = build_scene(document);
    auto second = add_artboard(document, "Second");
    auto history = History(document);
    auto commands = std::vector<std::unique_ptr<Command>>();
    commands.push_back(std::make_unique<AddInteractionCommand>(
      make_default_interaction(scene.m_ellipse, second)));
    commands.push_back(
      std::make_unique<AddFlowCommand>(scene.m_artboard, std::string()));
    require_undoable(history, std::make_unique<CompositeCommand>(
      "Add Interaction", std::move(commands)));
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(document.get_prototype().m_flows.size() == 1);
    REQUIRE(get_interactions(document, scene.m_ellipse).size() == 1);
  }

  TEST_CASE("empty_interaction") {
    auto owner = generate_node_id();
    auto interaction = make_empty_interaction(owner);
    REQUIRE(interaction.m_owner == owner);
    REQUIRE(std::holds_alternative<TapTrigger>(interaction.m_trigger));
    REQUIRE(interaction.m_action == Action(ArtboardTransition(NodeId(),
      Animation(Transition::NONE, Easing::EASE_OUT, 0.30000001192092896))));
    REQUIRE(to_stored_seconds(0.2) == 0.20000000298023224);
    REQUIRE(to_stored_seconds(0.5) == 0.5);
  }

  TEST_CASE("new_interaction") {
    auto document = Document();
    auto scene = build_scene(document);
    auto animation = Animation(Transition::SLIDE_UP, Easing::EASE_IN, 0.6);
    REQUIRE(make_new_interaction(document, scene.m_artboard, false, nullptr) ==
      make_empty_interaction(scene.m_artboard));
    auto last = Interaction(NodeId(), scene.m_ellipse, TimeTrigger(2),
      Overlay(scene.m_artboard, Point(5, 5), animation));
    auto made = make_new_interaction(document, scene.m_artboard, false, &last);
    REQUIRE(made.m_trigger == Trigger(TimeTrigger(2)));
    REQUIRE(made.m_action == Action(Overlay(NodeId(), Point(0, 0), animation)));
    made = make_new_interaction(document, scene.m_ellipse, false, &last);
    REQUIRE(made.m_trigger == Trigger(TapTrigger()));
    {
      auto transaction = Transaction(document);
      auto shape = *document.get(scene.m_ellipse).get_shape();
      shape.m_video = Video();
      transaction.replace_payload(scene.m_ellipse, shape);
      transaction.commit();
    }
    made = make_new_interaction(document, scene.m_ellipse, false, &last);
    REQUIRE(made.m_trigger == Trigger(TimeTrigger(2)));
    made = make_new_interaction(document, scene.m_rectangle, false, &last);
    REQUIRE(made.m_trigger == Trigger(KeyTrigger()));
    last.m_trigger = DragTrigger();
    last.m_action = ArtboardTransition(scene.m_artboard, animation, true);
    made = make_new_interaction(document, scene.m_ellipse, false, &last);
    REQUIRE(made.m_trigger == Trigger(DragTrigger()));
    REQUIRE(made.m_action == Action(ArtboardTransition(NodeId(), Animation(
      Transition::AUTO_ANIMATE, Easing::EASE_IN, 0.6), true)));
    last.m_trigger = HoverTrigger();
    made = make_new_interaction(document, scene.m_ellipse, false, &last);
    REQUIRE(made.m_trigger == Trigger(TapTrigger()));
    REQUIRE(made.m_action ==
      Action(ArtboardTransition(NodeId(), animation, true)));
    made = make_new_interaction(document, scene.m_ellipse, true, &last);
    REQUIRE(made.m_trigger == Trigger(HoverTrigger()));
    REQUIRE(made.m_action == Action(StateTransition(StateId(), Animation(
      Transition::AUTO_ANIMATE, Easing::EASE_IN, 0.6))));
  }

  TEST_CASE("instance_layer_interactions") {
    auto document = Document();
    auto scene = build_scene(document);
    auto second = add_artboard(document, "Second");
    auto instance = NodeId();
    {
      auto transaction = Transaction(document);
      auto master = transaction.insert_root(make_header("Button"), Group());
      transaction.append(
        master, make_header("Fill"), make_rectangle_shape(20, 10));
      auto component = Component();
      component.m_name = "Button";
      component.m_master = master;
      auto id = transaction.add_component(component);
      instance = insert_instance(
        document, transaction, id, scene.m_artboard, 0, Matrix());
      transaction.commit();
      document.clear_history();
    }
    auto reference = document.get(instance).m_children.front();
    auto targets = std::vector{reference};
    auto history = History(document);
    auto add = std::make_unique<AddInteractionCommand>(
      make_default_interaction(reference, second));
    auto id = add->get_interaction().m_id;
    REQUIRE(history.execute(
      make_instance_edit(document, targets, std::move(add))));
    REQUIRE(document.get(reference).get_reference());
    REQUIRE(history.undo());
    REQUIRE(document.get(reference).get_reference());
    auto require_unwrapped = [&] (std::unique_ptr<Command> command) {
      auto address = command.get();
      REQUIRE(make_instance_edit(
        document, targets, std::move(command)).get() == address);
    };
    auto interaction = make_default_interaction(reference, second);
    interaction.m_id = id;
    require_unwrapped(std::make_unique<SetInteractionCommand>(interaction));
    require_unwrapped(std::make_unique<SetScrollOffsetCommand>(id, 5));
    require_unwrapped(std::make_unique<RemoveInteractionCommand>(id));
    require_unwrapped(std::make_unique<AddFlowCommand>(second, "Flow"));
    require_unwrapped(std::make_unique<RenameFlowCommand>(second, "Pay"));
    require_unwrapped(std::make_unique<RemoveFlowCommand>(second));
    require_unwrapped(std::make_unique<SetHomeArtboardCommand>(second));
  }

  TEST_CASE("inherited_id") {
    auto source = generate_node_id();
    auto owner = generate_node_id();
    REQUIRE(derive_inherited_id(source, owner) == derive_node_id(
      QString::fromStdString(to_string(source)),
      QString::fromStdString(to_string(owner))));
  }

  TEST_CASE("main_component_interactions") {
    auto document = Document();
    auto scene = build_scene(document);
    auto second = add_artboard(document, "Second");
    auto history = History(document);
    auto command = history.execute(
      std::make_unique<MakeComponentCommand>(std::vector{scene.m_group}));
    auto& made = static_cast<const MakeComponentCommand&>(*command);
    auto main = made.get_main();
    auto master =
      document.get_resources().m_components.at(made.get_component()).m_master;
    history.execute(std::make_unique<AddInteractionCommand>(
      make_default_interaction(main, second)));
    auto sources = get_interactions(document, master);
    REQUIRE(sources.size() == 1);
    auto source = sources.front()->m_id;
    auto copies = get_interactions(document, main);
    REQUIRE(copies.size() == 1);
    REQUIRE(copies.front()->m_id == derive_inherited_id(source, main));
    auto changed = *copies.front();
    auto instance = static_cast<const InsertInstanceCommand&>(
      *history.execute(std::make_unique<InsertInstanceCommand>(
        made.get_component(), scene.m_artboard, make_translation(0, 0)))).
      get_instance();
    REQUIRE(get_interactions(document, instance).size() == 1);
    changed.m_trigger = DragTrigger();
    history.execute(std::make_unique<SetInteractionCommand>(changed));
    REQUIRE(get_interactions(document, master).front()->m_trigger ==
      Trigger(DragTrigger()));
    REQUIRE(get_interactions(document, instance).front()->m_trigger ==
      Trigger(DragTrigger()));
    history.execute(std::make_unique<RemoveInteractionCommand>(
      derive_inherited_id(source, main)));
    REQUIRE(get_interactions(document, master).empty());
    REQUIRE(get_interactions(document, instance).empty());
  }
}

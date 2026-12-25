#include <algorithm>
#include <cctype>
#include <memory>
#include <doctest/doctest.h>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/History.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Io/XdImporters.hpp"
#include "Rellu/Io/XdPackage.hpp"
#include "Rellu/Io/XdWriter.hpp"
#include "Rellu/Model/DocumentComparison.hpp"
#include "Rellu/Prototype/InteractionCommands.hpp"
#include "Stage.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  std::vector<Interaction> get_sorted(const Document& document) {
    auto interactions = document.get_prototype().m_interactions;
    std::ranges::sort(interactions, [] (const auto& left, const auto& right) {
      return left.m_id < right.m_id;
    });
    return interactions;
  }

  void reload(const Document& document, Document& reloaded) {
    import_xd(XdPackage(write_xd(document)), reloaded);
  }
}

TEST_SUITE("RoundTrip") {
  TEST_CASE("interactions") {
    auto document = Document();
    auto scene = build_prototype_scene(document);
    auto history = History(document);
    auto add = [&] (Interaction interaction) {
      auto command = std::make_unique<AddInteractionCommand>(
        std::move(interaction));
      auto id = command->get_interaction().m_id;
      REQUIRE(history.execute(std::move(command)));
      return id;
    };
    add(make_default_interaction(scene.m_button, scene.m_second));
    add(Interaction(NodeId(), scene.m_box, KeyTrigger("Ctrl+Shift+K"),
      ArtboardTransition(scene.m_long, Animation(
        Transition::PUSH_UP, Easing::EASE_IN_OUT, 0.6), true)));
    add(Interaction(NodeId(), scene.m_home, TimeTrigger(1.5),
      ArtboardTransition(scene.m_second, Animation(
        Transition::AUTO_ANIMATE, Easing::SNAP, 0.8))));
    add(Interaction(NodeId(), scene.m_second_box, DragTrigger(),
      Overlay(scene.m_menu, Point(20, 30), Animation(
        Transition::SLIDE_DOWN, Easing::LINEAR, 0.2))));
    add(Interaction(NodeId(), scene.m_back, TapTrigger(),
      PreviousArtboard()));
    add(Interaction(NodeId(), scene.m_instance, HoverTrigger(),
      StateTransition(scene.m_hover, Animation(
        Transition::AUTO_ANIMATE, Easing::WIND_UP, 0.4))));
    add(Interaction(NodeId(), scene.m_header,
      KeyTrigger("B", KeyDevice::XBOX_ONE), ArtboardTransition(scene.m_home,
        Animation(Transition::NONE, Easing::BOUNCE, 1))));
    add(Interaction(NodeId(), scene.m_footer, TapTrigger(),
      VideoPlayback(scene.m_footer, VideoCommand::TOGGLE)));
    auto disabled = make_default_interaction(scene.m_menu, scene.m_home);
    disabled.m_is_enabled = false;
    add(disabled);
    REQUIRE(history.execute(
      std::make_unique<AddFlowCommand>(scene.m_home, std::string())));
    REQUIRE(history.execute(
      std::make_unique<AddFlowCommand>(scene.m_second, "Checkout")));
    REQUIRE(history.execute(
      std::make_unique<SetHomeArtboardCommand>(scene.m_home)));
    auto edited = get_interactions(document, scene.m_button).front();
    auto changed = *edited;
    changed.m_trigger = TimeTrigger(3);
    REQUIRE(history.execute(
      std::make_unique<SetInteractionCommand>(changed)));
    auto reloaded = Document();
    reload(document, reloaded);
    REQUIRE(get_sorted(reloaded) == get_sorted(document));
    REQUIRE(reloaded.get_prototype().m_flows ==
      document.get_prototype().m_flows);
    REQUIRE(reloaded.get_prototype().m_home_artboard == scene.m_home);
    auto again = Document();
    reload(reloaded, again);
    REQUIRE(find_differences(reloaded, again).empty());
  }

  TEST_CASE("scroll_to") {
    auto document = Document();
    auto scene = build_prototype_scene(document);
    auto add_header = [&] {
      add_interaction(document, scene.m_header, TapTrigger(),
        ScrollTransition(scene.m_footer, -40, Animation(
          Transition::DISSOLVE, Easing::EASE_IN_OUT, DEFAULT_DURATION)));
    };
    auto add_footer = [&] {
      add_interaction(document, scene.m_footer, TapTrigger(),
        ScrollTransition(NodeId(), 0, make_empty_animation()));
    };
    auto is_header_first =
      to_string(scene.m_footer) < to_string(scene.m_header);
    if(is_header_first) {
      add_header();
      add_footer();
    } else {
      add_footer();
      add_header();
    }
    auto data = write_xd(document);
    auto raw = XdPackage(data).read(XdPackage::INTERACTIONS);
    auto json = QByteArray();
    for(auto c : raw) {
      if(!std::isspace(static_cast<unsigned char>(c))) {
        json.append(c);
      }
    }
    auto find_entry = [&] (const NodeId& owner) {
      auto index = json.indexOf(
        QByteArray::fromStdString("\"" + to_string(owner) + "\":["));
      REQUIRE(index >= 0);
      return index;
    };
    auto header = find_entry(scene.m_header);
    auto footer = find_entry(scene.m_footer);
    REQUIRE((header < footer) == is_header_first);
    auto find = [&] (const char* key, qsizetype from) {
      auto index = json.indexOf(key, from);
      REQUIRE(index > from);
      return index;
    };
    auto properties = find("\"properties\"", header);
    auto transition = find("\"transition\":\"dissolve\"", properties);
    auto duration = find("\"duration\"", transition);
    auto easing = find("\"easing\":\"ease-in-out\"", duration);
    auto destination = find("\"destination\"", easing);
    auto offset = find("\"yOffset\":-40", destination);
    auto locale = find("\"voiceLocale\":\"en-us\"", offset);
    auto trigger = find("\"triggerEvent\":\"tap\"", locale);
    find("\"action\":\"scroll-transition\"", trigger);
    auto footer_properties = find("\"properties\"", footer);
    auto end = find("\"triggerEvent\"", footer_properties);
    auto body = json.mid(footer_properties, end - footer_properties);
    REQUIRE(!body.contains("destination"));
    REQUIRE(!body.contains("yOffset"));
    auto reloaded = Document();
    import_xd(XdPackage(data), reloaded);
    REQUIRE(get_sorted(reloaded) == get_sorted(document));
    REQUIRE(XdPackage(write_xd(reloaded)).read(XdPackage::INTERACTIONS) ==
      raw);
  }

  TEST_CASE("instance_layer_interaction") {
    auto document = Document();
    auto scene = build_prototype_scene(document);
    auto history = History(document);
    auto make =
      std::make_unique<MakeComponentCommand>(std::vector{scene.m_box});
    auto& made = *make;
    REQUIRE(history.execute(std::move(make)));
    auto component = made.get_component();
    auto main = made.get_main();
    auto first = NodeId();
    auto second = NodeId();
    {
      auto transaction = Transaction(document);
      first = insert_instance(document, transaction, component, scene.m_home,
        0, make_translation(0, 150));
      second = insert_instance(document, transaction, component,
        scene.m_home, 0, make_translation(100, 150));
      transaction.commit();
    }
    auto layer = document.get(first).m_children.front();
    REQUIRE(document.get(layer).get_reference());
    auto edit = [&] (const NodeId& target, std::unique_ptr<Command> command) {
      REQUIRE(history.execute(
        make_instance_edit(document, std::vector{target}, std::move(command))));
    };
    auto add = std::make_unique<AddInteractionCommand>(
      make_default_interaction(layer, scene.m_second));
    auto id = add->get_interaction().m_id;
    edit(layer, std::move(add));
    REQUIRE(document.get(layer).get_reference());
    auto require_saved = [&] (bool is_present) {
      auto reloaded = Document();
      reload(document, reloaded);
      REQUIRE(get_sorted(reloaded) == get_sorted(document));
      REQUIRE(reloaded.get(layer).get_reference());
      auto owned = get_interactions(reloaded, layer);
      REQUIRE(owned.size() == (is_present ? 1 : 0));
      if(!is_present) {
        return;
      }
      REQUIRE(owned.front()->m_id == id);
      for(auto& root : {main, second}) {
        auto nodes = std::vector<NodeId>({root});
        for(auto i = std::size_t(0); i != nodes.size(); ++i) {
          for(auto interaction : get_interactions(reloaded, nodes[i])) {
            REQUIRE(interaction->m_action != owned.front()->m_action);
          }
          auto& children = reloaded.get(nodes[i]).m_children;
          nodes.insert(nodes.end(), children.begin(), children.end());
        }
      }
    };
    require_saved(true);
    auto written = XdPackage(write_xd(document)).read_interactions().value(
      "interactions").toObject().value(
        QString::fromStdString(to_string(layer))).toArray();
    REQUIRE(written.size() == 1);
    auto entry = written.first().toObject();
    REQUIRE(entry.value("action") == "artboard-transition");
    REQUIRE(entry.value("triggerEvent") == "tap");
    REQUIRE(entry.value("properties").toObject().keys() ==
      QStringList({"destination", "duration", "easing",
        "preserveScrollPosition", "transition", "voiceLocale"}));
    edit(document.get(main).m_children.front(),
      std::make_unique<SetOpacityCommand>(
        std::vector{document.get(main).m_children.front()}, 0.5));
    REQUIRE(document.get(layer).get_reference());
    REQUIRE(find_rendered_header(document, layer)->m_opacity == 0.5);
    require_saved(true);
    auto state = std::make_unique<AddStateCommand>(
      component, "Hover", StateKind::HOVER);
    auto& added = *state;
    REQUIRE(history.execute(std::move(state)));
    edit(first, std::make_unique<SetInstanceStateCommand>(
      std::vector{first}, added.get_state()));
    edit(first,
      std::make_unique<SetInstanceStateCommand>(std::vector{first}, StateId()));
    REQUIRE(document.get(first).m_children == std::vector{layer});
    require_saved(true);
    auto interaction = *get_interactions(document, layer).front();
    interaction.m_action =
      ArtboardTransition(scene.m_long, make_default_animation());
    edit(layer, std::make_unique<SetInteractionCommand>(interaction));
    require_saved(true);
    interaction.m_action = ScrollTransition(
      scene.m_button, 0, make_default_animation());
    edit(layer, std::make_unique<SetInteractionCommand>(interaction));
    edit(layer, std::make_unique<SetScrollOffsetCommand>(id, -20));
    require_saved(true);
    edit(layer, std::make_unique<RemoveInteractionCommand>(id));
    require_saved(false);
  }

  TEST_CASE("removal") {
    auto document = Document();
    auto scene = build_prototype_scene(document);
    auto id = add_interaction(document, scene.m_button, TapTrigger(),
      ArtboardTransition(scene.m_second, make_default_animation()));
    auto reloaded = Document();
    reload(document, reloaded);
    REQUIRE(reloaded.get_prototype().m_interactions.size() == 1);
    auto history = History(reloaded);
    REQUIRE(history.execute(std::make_unique<RemoveInteractionCommand>(id)));
    REQUIRE(history.execute(
      std::make_unique<RemoveFlowCommand>(scene.m_home)) == nullptr);
    auto again = Document();
    reload(reloaded, again);
    REQUIRE(again.get_prototype().m_interactions.empty());
  }
}

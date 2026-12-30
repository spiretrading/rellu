#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/ArtboardCommands.hpp"
#include "Rellu/Commands/ArtboardPresets.hpp"
#include "Rellu/Commands/AssetCommands.hpp"
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/GuideCommands.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  struct Nested {
    ComponentId m_icon;
    ComponentId m_button;
    NodeId m_icon_master;
    NodeId m_icon_shape;
    NodeId m_button_master;
    NodeId m_nested;
    NodeId m_nested_reference;
    NodeId m_frame;
    NodeId m_instance;
  };

  Nested build_nested(Document& document) {
    auto nested = Nested();
    auto transaction = Transaction(document);
    nested.m_icon_master =
      transaction.insert_root(make_header("Icon"), Group());
    nested.m_icon_shape = transaction.append(nested.m_icon_master,
      make_header("Glyph"), make_rectangle_shape(8, 8));
    auto icon = Component();
    icon.m_name = "Icon";
    icon.m_master = nested.m_icon_master;
    nested.m_icon = transaction.add_component(icon);
    nested.m_button_master =
      transaction.insert_root(make_header("Button"), Group());
    nested.m_frame = transaction.append(nested.m_button_master,
      make_header("Frame"), make_rectangle_shape(40, 20));
    auto role = Group();
    role.m_component_instance = ComponentInstance(nested.m_icon, StateId(),
      Size(8, 8));
    nested.m_nested = transaction.append(nested.m_button_master,
      make_header("Icon", make_translation(4, 4)), role);
    nested.m_nested_reference = transaction.append(nested.m_nested,
      make_header(""), Reference(nested.m_icon_shape));
    auto synced = *document.get(nested.m_nested).get_group();
    synced.m_component_instance->m_sync_map.emplace(
      nested.m_nested_reference, nested.m_icon_shape);
    transaction.replace_payload(nested.m_nested, synced);
    auto button = Component();
    button.m_name = "Button";
    button.m_master = nested.m_button_master;
    nested.m_button = transaction.add_component(button);
    nested.m_instance = insert_instance(document, transaction,
      nested.m_button, NodeId(), 0, make_translation(100, 100));
    transaction.commit();
    document.clear_history();
    return nested;
  }

  class ReplaceHeaderCommand : public Command {
    public:
      explicit ReplaceHeaderCommand(NodeHeader header)
        : m_header(std::move(header)) {}

      std::string get_label() const override {
        return "Replace Header";
      }

      void apply(const Document&, Transaction& transaction) override {
        transaction.replace_header(m_header);
      }

    private:
      NodeHeader m_header;
  };
}

TEST_SUITE("Components") {
  TEST_CASE("queries") {
    auto document = Document();
    auto nested = build_nested(document);
    auto& children = document.get(nested.m_instance).m_children;
    REQUIRE(children.size() == 2);
    REQUIRE(find_instance(document, children.front()) == nested.m_instance);
    REQUIRE(find_instance(document, nested.m_instance) == nested.m_instance);
    REQUIRE(find_instance(document, nested.m_frame).is_nil());
    REQUIRE(find_instance(document, nested.m_nested_reference) ==
      nested.m_nested);
    auto instances = find_instances(document, nested.m_icon);
    REQUIRE(instances == std::vector{nested.m_nested});
    REQUIRE(find_main_component(document, nested.m_button).is_nil());
    REQUIRE(get_source_tree(document,
      *get_instance_role(document.get(nested.m_instance))) ==
      nested.m_button_master);
    REQUIRE(!is_linked(document, nested.m_button));
  }

  TEST_CASE("source_finder") {
    auto document = Document();
    auto nested = build_nested(document);
    auto finder = SourceFinder(document);
    auto layers = document.get(nested.m_instance).m_children;
    auto pending = layers;
    while(!pending.empty()) {
      auto& children = document.get(pending.back()).m_children;
      pending.pop_back();
      layers.insert(layers.end(), children.begin(), children.end());
      pending.insert(pending.end(), children.begin(), children.end());
    }
    auto sources = finder.find(nested.m_instance, layers);
    REQUIRE(sources.size() == layers.size());
    REQUIRE(sources == find_sources(document, nested.m_instance, layers));
    auto transaction = Transaction(document);
    transaction.remove(layers.front());
    REQUIRE(finder.find(nested.m_instance, {layers.back()}) ==
      find_sources(document, nested.m_instance, {layers.back()}));
  }

  TEST_CASE("shared_sizes") {
    auto document = Document();
    auto component = ComponentId();
    auto instances = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto master = transaction.insert_root(make_header("Button"), Group());
      auto label = transaction.append(
        master, make_header("Label", make_translation(5, 5)), Group());
      transaction.append(label, make_header("Text"), make_text(u"Text"));
      auto button = Component();
      button.m_name = "Button";
      button.m_master = master;
      component = transaction.add_component(button);
      for(auto i = 0; i != 9; ++i) {
        instances.push_back(insert_instance(document, transaction, component,
          NodeId(), 0, make_translation(100 * i, 0)));
      }
      transaction.append(instances.back(), make_header("Added"),
        make_rectangle_shape(100, 4));
      transaction.commit();
    }
    auto count = 0;
    auto measurer = TextMeasurer([&] (const auto&) {
      ++count;
      return Rect(0, 0, 30, 10);
    });
    auto changes = ChangeSet();
    for(auto& instance : instances) {
      changes.m_modified.push_back(
        NodeChange(instance, ChangeMask::CHILDREN));
    }
    REQUIRE(refresh_component_sizes(document, changes, measurer));
    REQUIRE(count == 1);
    for(auto i = std::size_t(0); i != 8; ++i) {
      REQUIRE(get_instance_role(document.get(instances[i]))->m_size ==
        Size(30, 10));
    }
    REQUIRE(get_instance_role(document.get(instances.back()))->m_size ==
      Size(100, 15));
  }

  TEST_CASE("cached_bounds") {
    auto measurer = TextMeasurer([] (const auto&) {
      return Rect(0, 0, 30, 10);
    });
    auto document = Document();
    auto component = ComponentId();
    auto instances = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto master = transaction.insert_root(make_header("Button"), Group());
      auto label = transaction.append(
        master, make_header("Label", make_translation(5, 5)), Group());
      transaction.append(label, make_header("Text"), make_text(u"Text"));
      auto button = Component();
      button.m_name = "Button";
      button.m_master = master;
      button.m_size = Size(30, 10);
      component = transaction.add_component(button);
      for(auto i = 0; i != 256; ++i) {
        instances.push_back(insert_instance(document, transaction, component,
          NodeId(), 0, make_translation(100 * i, 0), measurer));
      }
      transaction.commit();
    }
    auto changes = ChangeSet();
    for(auto& instance : instances) {
      changes.m_modified.push_back(
        NodeChange(instance, ChangeMask::CHILDREN));
    }
    auto cache = BoundsCache();
    auto bounds = std::vector<std::optional<Rect>>();
    {
      auto memo = BoundsMemo(document, cache);
      refresh_component_sizes(document, changes, measurer);
      for(auto& instance : instances) {
        bounds.push_back(get_local_bounds(
          document, instance, BoundsType::GEOMETRY, measurer));
      }
    }
    for(auto i = std::size_t(0); i != instances.size(); ++i) {
      REQUIRE(bounds[i] == get_local_bounds(
        document, instances[i], BoundsType::GEOMETRY, measurer));
    }
  }

  TEST_CASE("materialize_reference") {
    auto document = Document();
    auto nested = build_nested(document);
    auto reference = document.get(nested.m_instance).m_children.back();
    auto children = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      children = materialize_reference(document, transaction, reference);
      transaction.commit();
    }
    auto& node = document.get(reference);
    REQUIRE(node.m_header.m_name == "Icon");
    REQUIRE(node.m_header.m_transform == make_translation(4, 4));
    auto role = get_instance_role(node);
    REQUIRE(role);
    REQUIRE(role->m_component == nested.m_icon);
    REQUIRE(!role->m_is_main);
    REQUIRE(children.size() == 1);
    REQUIRE(node.m_children == children);
    REQUIRE(document.get(children.front()).get_reference()->m_source ==
      nested.m_nested_reference);
    REQUIRE(role->m_sync_map.at(children.front()) ==
      nested.m_nested_reference);
    auto& outer = *get_instance_role(document.get(nested.m_instance));
    REQUIRE(!outer.m_sync_map.contains(children.front()));
    REQUIRE(get_index(document, reference) == 1);
  }

  TEST_CASE("materialize_stacked_reference") {
    auto document = Document();
    auto master = NodeId();
    auto source = NodeId();
    auto stack = NodeId();
    auto reference = NodeId();
    {
      auto transaction = Transaction(document);
      master = transaction.insert_root(make_header("Button"), Group());
      auto header = make_header("Dot");
      header.m_stack_margin = 0;
      source = transaction.append(master, header, make_rectangle_shape(4, 4));
      auto component = Component();
      component.m_name = "Button";
      component.m_master = master;
      auto id = transaction.add_component(component);
      auto artboard = Artboard();
      artboard.m_frame = Rect(0, 0, 100, 100);
      auto board = transaction.append(NodeId(), make_header("Board"), artboard);
      auto instance = Group();
      instance.m_component_instance =
        ComponentInstance(id, StateId(), Size(4, 4));
      auto instance_id =
        transaction.append(board, make_header("Button"), instance);
      auto group = Group();
      group.m_stack = Stack();
      stack = transaction.append(instance_id, make_header("Stack"), group);
      auto reference_header = NodeHeader();
      reference_header.m_id = generate_node_id();
      reference = transaction.append(
        stack, std::move(reference_header), Reference(source));
      transaction.commit();
    }
    {
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, reference);
      transaction.commit();
    }
    REQUIRE(!document.get(reference).m_header.m_stack_margin);
    REQUIRE(document.get(stack).get_group()->m_stack->m_spacing.at(
      reference) == 0);
  }

  TEST_CASE("materialize_pending_margin") {
    auto document = Document();
    auto source = NodeId();
    auto stack = NodeId();
    auto reference = NodeId();
    {
      auto transaction = Transaction(document);
      auto master = transaction.insert_root(make_header("Button"), Group());
      auto group = Group();
      group.m_stack = Stack();
      auto items = transaction.append(master, make_header("Items"), group);
      auto header = make_header("Dot");
      header.m_stack_margin = 8;
      source = transaction.append(items, header, make_rectangle_shape(4, 4));
      auto component = Component();
      component.m_name = "Button";
      component.m_master = master;
      auto id = transaction.add_component(component);
      auto artboard = Artboard();
      artboard.m_frame = Rect(0, 0, 100, 100);
      auto board = transaction.append(NodeId(), make_header("Board"), artboard);
      auto instance = Group();
      instance.m_component_instance =
        ComponentInstance(id, StateId(), Size(4, 4));
      auto instance_id =
        transaction.append(board, make_header("Button"), instance);
      stack = transaction.append(instance_id, make_header("Items"), group);
      auto reference_header = NodeHeader();
      reference_header.m_id = generate_node_id();
      reference = transaction.append(
        stack, std::move(reference_header), Reference(source));
      transaction.commit();
    }
    {
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, reference);
      transaction.commit();
    }
    REQUIRE(!document.get(reference).m_header.m_stack_margin);
    REQUIRE(document.get(stack).get_group()->m_stack->m_spacing.at(
      reference) == 8);
  }

  TEST_CASE("materialize_references") {
    auto document = Document();
    auto nested = build_nested(document);
    {
      auto transaction = Transaction(document);
      materialize_references(
        document, transaction, std::vector{nested.m_instance});
      transaction.commit();
    }
    auto& children = document.get(nested.m_instance).m_children;
    REQUIRE(document.get(children.front()).get_shape());
    auto& icon = document.get(children.back());
    REQUIRE(get_instance_role(icon));
    REQUIRE(document.get(icon.m_children.front()).get_shape());
    REQUIRE(document.get(nested.m_nested_reference).get_reference());
  }

  TEST_CASE("differences") {
    auto document = Document();
    auto nested = build_nested(document);
    auto reference = document.get(nested.m_instance).m_children.front();
    REQUIRE(find_differences(document, reference, nested.m_frame).empty());
    auto shape = *document.get(nested.m_frame).get_shape();
    shape.m_style.m_fill = SolidFill(make_color(0, 0, 255));
    std::get<RectangleShape>(shape.m_geometry).m_bounds.m_width = 50;
    auto node = document.get(nested.m_frame);
    node.m_header.m_opacity = 0.5;
    node.m_payload = shape;
    auto& source = document.get(nested.m_frame);
    auto changed = source;
    REQUIRE(update_properties(changed, node, false, {"fill"}));
    REQUIRE(changed.m_header.m_opacity == 0.5);
    REQUIRE(std::get<SolidFill>(changed.get_shape()->m_style.m_fill).m_color ==
      make_color(255, 0, 0));
    REQUIRE(std::get<RectangleShape>(changed.get_shape()->m_geometry).
      m_bounds.m_width == 50);
    auto copied = source;
    REQUIRE(copy_properties(copied, node, {"fill"}));
    REQUIRE(copied.m_header.m_opacity == 1);
    REQUIRE(std::get<SolidFill>(copied.get_shape()->m_style.m_fill).m_color ==
      make_color(0, 0, 255));
    REQUIRE(!copy_properties(copied, node, {"visible"}));
  }

  TEST_CASE("fill_enabled_and_rotation") {
    auto document = Document();
    auto nested = build_nested(document);
    auto source = document.get(nested.m_frame);
    auto node = source;
    auto shape = *node.get_shape();
    shape.m_style.m_fill = disable_fill(shape.m_style.m_fill);
    node.m_payload = shape;
    REQUIRE(copy_properties(source, node, {"fill"}) == false);
    REQUIRE(copy_properties(source, node, {"fillEnabled"}));
    REQUIRE(source.get_shape()->m_style.m_fill == shape.m_style.m_fill);
    source = document.get(nested.m_frame);
    auto master = source;
    auto master_shape = *master.get_shape();
    master_shape.m_style.m_fill = SolidFill(make_color(0, 0, 255));
    master.m_payload = master_shape;
    auto instance = node;
    REQUIRE(update_properties(instance, master, false, {"fillEnabled"}));
    REQUIRE(instance.get_shape()->m_style.m_fill ==
      disable_fill(SolidFill(make_color(0, 0, 255))));
    auto enabled = node;
    REQUIRE(update_properties(enabled, master, false, {"fill"}));
    REQUIRE(enabled.get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(255, 0, 0))));
    auto turned = source;
    turned.m_header.m_rotation = 90;
    turned.m_header.m_aspect_lock = Size(2, 1);
    auto copied = source;
    REQUIRE(copy_properties(copied, turned, {"rotation", "aspectLock"}));
    REQUIRE(copied.m_header.m_rotation == 90);
    REQUIRE(copied.m_header.m_aspect_lock == Size(2, 1));
  }

  TEST_CASE("overridden_font_style") {
    auto document = Document();
    auto nested = build_nested(document);
    auto master = document.get(nested.m_frame);
    auto master_text = make_text(u"27");
    master_text.m_base_style.m_font =
      Font("Roboto", "Regular", "Roboto-Regular", 12);
    master.m_payload = master_text;
    auto instance = master;
    auto instance_text = master_text;
    instance_text.m_base_style.m_font =
      Font("Roboto", "Medium", "Roboto-Medium", 12);
    instance.m_payload = instance_text;
    master_text.m_base_style.m_font.m_size = 14;
    master.m_payload = master_text;
    REQUIRE(update_properties(instance, master, false, {"fontStyle"}));
    REQUIRE(instance.get_text()->m_base_style.m_font ==
      Font("Roboto", "Medium", "Roboto-Medium", 14));
  }

  TEST_CASE("text_default_name") {
    auto document = Document();
    auto nested = build_nested(document);
    auto master = document.get(nested.m_frame);
    master.m_header.m_name = "Series";
    master.m_header.m_has_custom_name = false;
    master.m_payload = make_text(u"Series");
    auto instance = master;
    instance.m_header.m_name = "Own";
    instance.m_payload = make_text(u"Own");
    update_properties(instance, master, false, {"text"});
    REQUIRE(instance.m_header.m_name == "Own");
    REQUIRE(*instance.get_text()->m_content == u"Own");
  }

  TEST_CASE("instance_edit") {
    auto document = Document();
    auto nested = build_nested(document);
    auto reference = document.get(nested.m_instance).m_children.front();
    auto move = std::make_unique<TranslateCommand>(
      std::vector{reference}, Point(1, 1));
    auto move_address = move.get();
    REQUIRE(make_instance_edit(document, std::vector{reference},
      std::move(move)).get() == move_address);
    auto fill = std::make_unique<SetFillCommand>(std::vector{nested.m_frame},
      Fill(SolidFill(make_color(0, 0, 255))));
    auto fill_address = fill.get();
    REQUIRE(make_instance_edit(document, std::vector{nested.m_frame},
      std::move(fill)).get() == fill_address);
    auto history = History(document);
    auto first = make_instance_edit(document, std::vector{reference},
      std::make_unique<SetOpacityCommand>(std::vector{reference}, 0.5));
    REQUIRE(first->get_label() == "Opacity");
    REQUIRE(history.merge(std::move(first)));
    REQUIRE(!document.get(reference).get_reference());
    REQUIRE(history.merge(make_instance_edit(document, std::vector{reference},
      std::make_unique<SetOpacityCommand>(std::vector{reference}, 0.25))));
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(document.get(reference).m_header.m_opacity == 0.25);
    REQUIRE(history.undo());
    REQUIRE(document.get(reference).get_reference());
  }

  TEST_CASE("commands_outside_selection") {
    auto document = Document();
    auto nested = build_nested(document);
    auto targets = std::vector{nested.m_instance};
    auto require_unwrapped = [&] (std::unique_ptr<Command> command) {
      auto address = command.get();
      REQUIRE(!command->is_selection_edit());
      REQUIRE(make_instance_edit(
        document, targets, std::move(command)).get() == address);
    };
    auto swatch = ColorSwatch();
    swatch.m_id = generate_node_id();
    swatch.m_color = make_color(0, 0, 255);
    auto style = CharacterStyle();
    style.m_id = generate_node_id();
    require_unwrapped(std::make_unique<SetGuidesCommand>(
      "Add Guide", NodeId(), std::vector<Guide>()));
    require_unwrapped(
      std::make_unique<ClearGuidesCommand>(std::vector<NodeId>()));
    require_unwrapped(std::make_unique<PasteGuidesCommand>(
      std::vector<NodeId>(), std::vector<Guide>(), [] {
        return std::string();
      }));
    require_unwrapped(std::make_unique<AddSwatchCommand>(swatch));
    require_unwrapped(std::make_unique<ReplaceSwatchCommand>(swatch));
    require_unwrapped(std::make_unique<RemoveSwatchCommand>(swatch.m_id));
    require_unwrapped(
      std::make_unique<RenameSwatchCommand>(swatch.m_id, "Blue"));
    require_unwrapped(std::make_unique<SetPickerSwatchesCommand>(
      std::vector{swatch.m_color}));
    require_unwrapped(std::make_unique<AddCharacterStyleCommand>(style));
    require_unwrapped(std::make_unique<ReplaceCharacterStyleCommand>(style));
    require_unwrapped(
      std::make_unique<RemoveCharacterStyleCommand>(style.m_id));
    require_unwrapped(
      std::make_unique<RenameCharacterStyleCommand>(style.m_id, "Body"));
    require_unwrapped(std::make_unique<AddAssetGroupCommand>(""));
    require_unwrapped(std::make_unique<RenameAssetGroupCommand>("a", "b"));
    require_unwrapped(std::make_unique<RemoveAssetGroupCommand>("a", false));
    require_unwrapped(
      std::make_unique<GroupAssetsCommand>(std::vector{swatch.m_id}));
    require_unwrapped(
      std::make_unique<MoveAssetsCommand>(std::vector{swatch.m_id}, "a"));
    require_unwrapped(std::make_unique<ReorderAssetsCommand>(
      std::vector{swatch.m_id}, "", NodeId(), NodeId()));
    require_unwrapped(
      std::make_unique<SetGridCommand>(std::vector<NodeId>(), GridEdit()));
    require_unwrapped(std::make_unique<MakeGridDefaultCommand>(NodeId()));
    require_unwrapped(std::make_unique<SetViewportCommand>(
      std::vector<NodeId>(), std::nullopt, false));
    require_unwrapped(std::make_unique<CreateArtboardCommand>(
      ArtboardPreset(), Point(0, 0), Rect(0, 0, 100, 100)));
    require_unwrapped(
      std::make_unique<SetColorProfileCommand>(ColorProfile::SRGB));
    require_unwrapped(std::make_unique<DeleteComponentsCommand>(
      std::vector{nested.m_icon}));
    require_unwrapped(make_add_colors_command(document, targets));
    auto history = History(document);
    auto reference = document.get(nested.m_instance).m_children.front();
    REQUIRE(history.execute(make_instance_edit(
      document, targets, std::make_unique<AddSwatchCommand>(swatch))));
    REQUIRE(document.get(reference).get_reference());
    REQUIRE(history.undo());
    REQUIRE(document.get(reference).get_reference());
  }

  TEST_CASE("blend_mode_instance_edit") {
    auto document = Document();
    auto nested = build_nested(document);
    auto icon = document.get(nested.m_instance).m_children.back();
    auto blend = std::make_unique<SetBlendModeCommand>(
      std::vector{icon}, BlendMode::MULTIPLY);
    auto address = blend.get();
    auto command =
      make_instance_edit(document, std::vector{icon}, std::move(blend));
    REQUIRE(command.get() == address);
    auto history = History(document);
    REQUIRE(history.execute(std::move(command)));
    REQUIRE(!document.get(icon).get_reference());
    REQUIRE(document.get(icon).m_header.m_blend_mode == BlendMode::MULTIPLY);
    auto& children = document.get(icon).m_children;
    REQUIRE(!children.empty());
    for(auto& child : children) {
      REQUIRE(document.get(child).get_reference());
    }
    REQUIRE(get_instance_role(document.get(nested.m_instance))->m_overrides.
      m_properties.at(icon) == std::vector<std::string>{"blendMode"});
  }

  TEST_CASE("rendered_header") {
    auto document = Document();
    auto nested = build_nested(document);
    auto reference = document.get(nested.m_instance).m_children.front();
    REQUIRE(find_rendered_header(document, reference) ==
      &document.get(nested.m_frame).m_header);
    REQUIRE(find_rendered_header(document, nested.m_frame) ==
      &document.get(nested.m_frame).m_header);
    REQUIRE(!find_rendered_header(document, generate_node_id()));
  }

  TEST_CASE("edit_rendered_header") {
    auto document = Document();
    auto nested = build_nested(document);
    auto reference = document.get(nested.m_instance).m_children.back();
    {
      auto transaction = Transaction(document);
      REQUIRE(!edit_rendered_header(document, transaction, reference,
        [] (const auto& node, auto& header) {
          REQUIRE(get_instance_role(node));
          header.m_is_visible = true;
        }));
      transaction.commit();
    }
    REQUIRE(document.get(reference).get_reference());
    {
      auto transaction = Transaction(document);
      REQUIRE(edit_rendered_header(document, transaction, reference,
        [] (const auto&, auto& header) { header.m_is_visible = false; }));
      transaction.commit();
    }
    auto& node = document.get(reference);
    REQUIRE(!node.m_header.m_is_visible);
    REQUIRE(node.m_header.m_name == "Icon");
    REQUIRE(get_instance_role(node));
    REQUIRE(document.get(node.m_children.front()).get_reference());
    {
      auto transaction = Transaction(document);
      REQUIRE(edit_rendered_header(document, transaction, nested.m_frame,
        [] (const auto&, auto& header) { header.m_opacity = 0.5; }));
      transaction.commit();
    }
    REQUIRE(document.get(nested.m_frame).m_header.m_opacity == 0.5);
  }

  TEST_CASE("reference_header") {
    auto document = Document();
    auto nested = build_nested(document);
    auto history = History(document);
    auto reference = document.get(nested.m_instance).m_children.back();
    REQUIRE(!history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{reference}, true)));
    REQUIRE(history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{reference}, false)));
    auto& node = document.get(reference);
    REQUIRE(!node.get_reference());
    REQUIRE(!node.m_header.m_is_visible);
    REQUIRE(document.get(node.m_children.front()).get_reference());
    auto& role = *get_instance_role(document.get(nested.m_instance));
    REQUIRE(role.m_overrides.m_properties.at(reference) ==
      std::vector<std::string>{"visible"});
    REQUIRE(get_instance_role(node)->m_overrides.m_properties.at(reference) ==
      std::vector<std::string>{"visible"});
    REQUIRE(history.execute(
      std::make_unique<RenameCommand>(reference, "Badge")));
    REQUIRE(get_instance_role(document.get(nested.m_instance))->m_overrides.
      m_properties.at(reference) == std::vector<std::string>{"visible",
        "isCustomNameInherited", "name"});
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    REQUIRE(document.get(reference).get_reference());
  }

  TEST_CASE("adopted_header") {
    auto document = Document();
    auto nested = build_nested(document);
    auto history = History(document);
    auto reference = document.get(nested.m_instance).m_children.front();
    auto header = document.get(reference).m_header;
    header.m_is_locked = true;
    REQUIRE(history.execute(std::make_unique<ReplaceHeaderCommand>(header)));
    auto& node = document.get(reference);
    REQUIRE(!node.get_reference());
    REQUIRE(node.m_header.m_is_locked);
    REQUIRE(node.m_header.m_name == "Frame");
    REQUIRE(get_instance_role(document.get(nested.m_instance))->
      m_overrides.m_properties.at(reference) ==
        std::vector<std::string>{"locked"});
  }

  TEST_CASE("toggle_reference") {
    auto document = Document();
    auto nested = build_nested(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(nested.m_frame).m_header;
      header.m_is_visible = false;
      transaction.replace_header(header);
      transaction.commit();
    }
    auto history = History(document);
    auto registry = CommandRegistry();
    add_standard_commands(registry);
    auto reference = document.get(nested.m_instance).m_children.front();
    REQUIRE(history.execute(registry.make(
      "object.toggle_visibility", document, std::vector{reference})));
    REQUIRE(find_rendered_header(document, reference)->m_is_visible);
    REQUIRE(!document.get(nested.m_frame).m_header.m_is_visible);
  }

  TEST_CASE("nested_reference_header") {
    auto document = Document();
    auto nested = build_nested(document);
    auto icon = document.get(nested.m_instance).m_children.back();
    {
      auto transaction = Transaction(document);
      materialize_reference(document, transaction, icon);
      transaction.commit();
    }
    auto history = History(document);
    auto glyph = document.get(icon).m_children.front();
    REQUIRE(document.get(glyph).get_reference());
    REQUIRE(history.execute(
      std::make_unique<SetOpacityCommand>(std::vector{glyph}, 0.25)));
    REQUIRE(!document.get(glyph).get_reference());
    REQUIRE(document.get(glyph).m_header.m_opacity == 0.25);
    REQUIRE(get_instance_role(document.get(icon))->m_overrides.m_properties.
      at(glyph) == std::vector<std::string>{"opacity"});
    REQUIRE(get_instance_role(document.get(nested.m_instance))->m_overrides.
      m_properties.at(glyph) == std::vector<std::string>{"opacity"});
    REQUIRE(document.get(nested.m_icon_shape).m_header.m_opacity == 1);
  }

  TEST_CASE("nested_sync_sources") {
    auto document = Document();
    auto nested = build_nested(document);
    auto icon = document.get(nested.m_instance).m_children.back();
    auto glyph = NodeId();
    {
      auto transaction = Transaction(document);
      materialize_reference(
        document, transaction, nested.m_nested_reference);
      glyph = materialize_reference(document, transaction, icon).front();
      materialize_reference(document, transaction, glyph);
      auto inner = *document.get(icon).get_group();
      inner.m_component_instance->m_sync_map =
        std::map<NodeId, NodeId>({{glyph, nested.m_nested_reference}});
      transaction.replace_payload(icon, inner);
      auto outer = *document.get(nested.m_instance).get_group();
      outer.m_component_instance->m_sync_map.erase(glyph);
      transaction.replace_payload(nested.m_instance, outer);
      transaction.commit();
    }
    auto history = History(document);
    auto set_opacity = [&] (const NodeId& id, double opacity) {
      history.execute(
        std::make_unique<SetOpacityCommand>(std::vector{id}, opacity));
    };
    auto get_opacity = [&] (const NodeId& id) {
      return document.get(id).m_header.m_opacity;
    };
    set_opacity(nested.m_icon_shape, 0.5);
    REQUIRE(get_opacity(nested.m_nested_reference) == 0.5);
    REQUIRE(get_opacity(glyph) == 0.5);
    set_opacity(nested.m_nested_reference, 0.25);
    REQUIRE(get_opacity(glyph) == 0.25);
    set_opacity(nested.m_icon_shape, 0.75);
    REQUIRE(get_opacity(nested.m_nested_reference) == 0.25);
    REQUIRE(get_opacity(glyph) == 0.25);
    history.execute(std::make_unique<DuplicateCommand>(
      std::vector{nested.m_icon_shape}));
    REQUIRE(document.get(nested.m_icon_master).m_children.size() == 2);
    REQUIRE(document.get(nested.m_nested).m_children.size() == 2);
    REQUIRE(document.get(icon).m_children.size() == 2);
    REQUIRE(document.get(icon).m_children.front() == glyph);
  }

  TEST_CASE("nested_state_change") {
    auto document = Document();
    auto nested = build_nested(document);
    auto history = History(document);
    auto command = history.execute(std::make_unique<AddStateCommand>(
      nested.m_button, "State 2", StateKind::NEW));
    auto state = static_cast<const AddStateCommand&>(*command).get_state();
    auto icon = document.get(nested.m_instance).m_children.back();
    auto glyph = NodeId();
    {
      auto transaction = Transaction(document);
      glyph = materialize_reference(document, transaction, icon).front();
      materialize_reference(document, transaction, glyph);
      auto inner = *document.get(icon).get_group();
      inner.m_component_instance->m_sync_map =
        std::map<NodeId, NodeId>({{glyph, nested.m_nested_reference}});
      transaction.replace_payload(icon, inner);
      auto outer = *document.get(nested.m_instance).get_group();
      outer.m_component_instance->m_sync_map.erase(glyph);
      transaction.replace_payload(nested.m_instance, outer);
      transaction.commit();
    }
    history.execute(
      std::make_unique<SetOpacityCommand>(std::vector{glyph}, 0.25));
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{nested.m_instance}, state));
    REQUIRE(get_instance_role(document.get(nested.m_instance))->m_state ==
      state);
    REQUIRE(document.find(glyph));
    REQUIRE(document.get(glyph).m_header.m_opacity == 0.25);
  }

  TEST_CASE("nested_main_sync_sources") {
    auto document = Document();
    auto nested = build_nested(document);
    auto history = History(document);
    auto restored = history.execute(
      std::make_unique<RestoreMainComponentCommand>(
        nested.m_button, make_translation(0, 300)));
    auto main =
      static_cast<const RestoreMainComponentCommand&>(*restored).get_main();
    auto icon = document.get(main).m_children.back();
    auto glyph = NodeId();
    {
      auto transaction = Transaction(document);
      if(document.get(icon).get_reference()) {
        materialize_reference(document, transaction, icon);
      }
      glyph = document.get(icon).m_children.front();
      if(document.get(glyph).get_reference()) {
        materialize_reference(document, transaction, glyph);
      }
      auto inner = *document.get(icon).get_group();
      inner.m_component_instance->m_sync_map =
        std::map<NodeId, NodeId>({{glyph, nested.m_nested_reference}});
      transaction.replace_payload(icon, inner);
      auto outer = *document.get(main).get_group();
      outer.m_component_instance->m_sync_map.erase(glyph);
      transaction.replace_payload(main, outer);
      transaction.commit();
    }
    history.execute(
      std::make_unique<SetOpacityCommand>(std::vector{glyph}, 0.5));
    REQUIRE(document.get(nested.m_nested_reference).m_header.m_opacity == 0.5);
    REQUIRE(document.get(nested.m_icon_shape).m_header.m_opacity == 1);
  }

  TEST_CASE("duplicated_group_of_main") {
    auto document = Document();
    auto nested = build_nested(document);
    auto inner = NodeId();
    auto dot = NodeId();
    {
      auto transaction = Transaction(document);
      inner = transaction.append(
        nested.m_button_master, make_header("Inner"), Group());
      dot = transaction.append(
        inner, make_header("Dot"), make_rectangle_shape(4, 4));
      transaction.commit();
    }
    auto history = History(document);
    auto restored = history.execute(
      std::make_unique<RestoreMainComponentCommand>(
        nested.m_button, make_translation(0, 300)));
    auto main =
      static_cast<const RestoreMainComponentCommand&>(*restored).get_main();
    auto shown = document.get(main).m_children.back();
    {
      auto transaction = Transaction(document);
      if(document.get(shown).get_reference()) {
        materialize_reference(document, transaction, shown);
      }
      transaction.commit();
    }
    auto command = history.execute(
      std::make_unique<DuplicateCommand>(std::vector{shown}));
    auto copy = static_cast<const DuplicateCommand&>(*command).
      get_copies().front();
    REQUIRE(document.get(inner).m_children == std::vector{dot});
    auto& children = document.get(nested.m_button_master).m_children;
    REQUIRE(children.size() == 4);
    auto copied = children.back();
    REQUIRE(copied != inner);
    REQUIRE(document.get(copied).m_children.size() == 1);
    auto copied_dot = document.get(copied).m_children.front();
    auto main_dot = document.get(copy).m_children.front();
    history.execute(make_instance_edit(document, std::vector{main_dot},
      std::make_unique<SetOpacityCommand>(std::vector{main_dot}, 0.5)));
    REQUIRE(document.get(copied_dot).m_header.m_opacity == 0.5);
    REQUIRE(document.get(dot).m_header.m_opacity == 1);
  }

  TEST_CASE("nested_propagation") {
    auto document = Document();
    auto nested = build_nested(document);
    auto history = History(document);
    {
      auto transaction = Transaction(document);
      auto shape = *document.get(nested.m_icon_shape).get_shape();
      shape.m_style.m_fill = SolidFill(make_color(0, 255, 0));
      transaction.replace_payload(nested.m_icon_shape, shape);
      transaction.commit();
    }
    auto main = history.execute(std::make_unique<RestoreMainComponentCommand>(
      nested.m_icon, make_translation(0, 300)));
    REQUIRE(main);
    auto main_id =
      static_cast<const RestoreMainComponentCommand&>(*main).get_main();
    auto glyph = document.get(main_id).m_children.front();
    history.execute(make_instance_edit(document, std::vector{glyph},
      std::make_unique<SetOpacityCommand>(std::vector{glyph}, 0.5)));
    REQUIRE(document.get(nested.m_icon_shape).m_header.m_opacity == 0.5);
  }
}

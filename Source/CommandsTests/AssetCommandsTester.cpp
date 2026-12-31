#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/AssetCommands.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  SwatchId add_swatch(History& history, const Color& color) {
    auto command = std::make_unique<AddSwatchCommand>(
      ColorSwatch(SwatchId(), std::string(), color));
    auto id = command->get_id();
    REQUIRE(history.execute(std::move(command)));
    return id;
  }
}

TEST_SUITE("AssetCommands") {
  TEST_CASE("add_swatch") {
    auto document = Document();
    build_scene(document);
    auto history = History(document);
    auto command = std::make_unique<AddSwatchCommand>(
      ColorSwatch(SwatchId(), "Brand", make_color(1, 2, 3)));
    auto id = command->get_id();
    require_undoable(history, std::move(command));
    REQUIRE(history.get_undo_label() == "Add Color to Assets");
    auto& swatches = document.get_resources().m_swatches;
    REQUIRE(swatches.size() == 1);
    REQUIRE(swatches.front().m_id == id);
    REQUIRE(swatches.front().m_name == "Brand");
    REQUIRE(swatches.front().m_placements ==
      std::vector{AssetPlacement(COLOR_SECTION, "h")});
    auto next = add_swatch(history, make_color(4, 5, 6));
    REQUIRE(find_swatch(document.get_resources(),
      SolidFill(make_color(4, 5, 6)))->m_placements ==
        std::vector{AssetPlacement(COLOR_SECTION, "e")});
    REQUIRE(list_assets(document.get_resources(), COLOR_SECTION) ==
      std::vector{AssetEntry(std::string(), next),
        AssetEntry(std::string(), id)});
  }

  TEST_CASE("set_picker_swatches") {
    auto document = Document();
    build_scene(document);
    auto history = History(document);
    auto colors = std::vector{make_color(1, 2, 3), make_color(4, 5, 6, 0.5)};
    require_undoable(
      history, std::make_unique<SetPickerSwatchesCommand>(colors));
    REQUIRE(history.get_undo_label() == "Color Swatch");
    REQUIRE(document.get_resources().m_picker_swatches == colors);
    REQUIRE(document.get_resources().m_swatches.empty());
  }

  TEST_CASE("orders") {
    REQUIRE(make_order_between("", "") == "n");
    REQUIRE(make_order_between("", "n") == "h");
    REQUIRE(make_order_between("a", "b") == "an");
    REQUIRE(make_order_between("h", "") == "r");
    REQUIRE(make_orders_between(3, "", "n") ==
      std::vector<std::string>({"e", "h", "k"}));
    REQUIRE(make_orders_between(0, "", "").empty());
  }

  TEST_CASE("asset_groups") {
    auto document = Document();
    build_scene(document);
    auto history = History(document);
    auto red = add_swatch(history, make_color(255, 0, 0));
    auto green = add_swatch(history, make_color(0, 255, 0));
    auto blue = add_swatch(history, make_color(0, 0, 255));
    auto& resources = document.get_resources();
    REQUIRE(find_section(resources, red) == COLOR_SECTION);
    REQUIRE(find_section(resources, NodeId()).empty());
    auto group = std::make_unique<GroupAssetsCommand>(
      std::vector{green, red});
    auto id = group->get_group();
    require_undoable(history, std::move(group));
    REQUIRE(history.get_undo_label() == "Create Asset Group");
    REQUIRE(resources.m_asset_groups.size() == 1);
    auto& created = resources.m_asset_groups.front();
    REQUIRE(created.m_name == "New group");
    REQUIRE(created.m_parent == COLOR_SECTION);
    REQUIRE(created.m_elements ==
      std::vector{to_string(green), to_string(red)});
    REQUIRE(find_asset_group(resources, red) == id);
    REQUIRE(list_assets(resources, COLOR_SECTION) ==
      std::vector{AssetEntry(std::string(), blue), AssetEntry(id, NodeId())});
    REQUIRE(list_assets(resources, id) ==
      std::vector{AssetEntry(std::string(), green),
        AssetEntry(std::string(), red)});
    require_undoable(history,
      std::make_unique<RenameAssetGroupCommand>(id, "Brand"));
    REQUIRE(history.get_undo_label() == "Rename Asset Group");
    REQUIRE(resources.m_asset_groups.front().m_name == "Brand");
    require_undoable(history, std::make_unique<MoveAssetsCommand>(
      std::vector{blue}, id));
    REQUIRE(history.get_undo_label() == "Set Order in Group");
    REQUIRE(list_assets(resources, id).front() ==
      AssetEntry(std::string(), blue));
    REQUIRE(resources.m_asset_groups.front().m_elements.size() == 3);
    require_undoable(history, std::make_unique<MoveAssetsCommand>(
      std::vector{red}, COLOR_SECTION));
    REQUIRE(find_asset_group(resources, red) == COLOR_SECTION);
    REQUIRE(resources.m_asset_groups.front().m_elements ==
      std::vector{to_string(green), to_string(blue)});
    require_undoable(history, std::make_unique<RemoveSwatchCommand>(green));
    REQUIRE(resources.m_asset_groups.front().m_elements ==
      std::vector{to_string(blue)});
    auto add = std::make_unique<AddAssetGroupCommand>(id);
    auto subgroup = add->get_group();
    require_undoable(history, std::move(add));
    REQUIRE(list_assets(resources, id).front() ==
      AssetEntry(subgroup, NodeId()));
    REQUIRE(history.execute(std::make_unique<MoveAssetsCommand>(
      std::vector{blue}, subgroup)));
    require_undoable(history,
      std::make_unique<RemoveAssetGroupCommand>(subgroup, false));
    REQUIRE(history.get_undo_label() == "Delete Asset Group");
    REQUIRE(find_asset_group(resources, blue) == id);
    REQUIRE(resources.m_asset_groups.size() == 1);
    require_undoable(history,
      std::make_unique<RemoveAssetGroupCommand>(id, true));
    REQUIRE(resources.m_asset_groups.empty());
    REQUIRE(find_section(resources, blue).empty());
    REQUIRE(find_section(resources, red) == COLOR_SECTION);
  }

  TEST_CASE("component_groups") {
    auto document = Document();
    auto scene = build_scene(document);
    auto& resources = document.get_resources();
    REQUIRE(find_section(resources, scene.m_master) == COMPONENT_SECTION);
    auto file = [&] (const std::vector<std::string>& path) {
      auto transaction = Transaction(document);
      file_asset(document, transaction, scene.m_master, path);
      transaction.commit();
    };
    file({"Forms", "Inputs"});
    REQUIRE(resources.m_asset_groups.size() == 2);
    REQUIRE(get_group_path(resources, scene.m_master) ==
      std::vector<std::string>({"Forms", "Inputs"}));
    auto inputs = find_asset_group(resources, scene.m_master);
    auto& placements =
      resources.m_components.at(scene.m_component).m_placements;
    REQUIRE(placements == std::vector{AssetPlacement(inputs, "h")});
    REQUIRE(list_assets(resources, inputs) ==
      std::vector{AssetEntry(std::string(), scene.m_master)});
    auto forms = list_assets(resources, COMPONENT_SECTION).front().m_group;
    REQUIRE(list_assets(resources, forms) ==
      std::vector{AssetEntry(inputs, NodeId())});
    file({"Forms"});
    REQUIRE(resources.m_asset_groups.size() == 1);
    REQUIRE(resources.m_asset_groups.front().m_id == forms);
    REQUIRE(resources.m_asset_groups.front().m_children.empty());
    REQUIRE(resources.m_asset_groups.front().m_elements ==
      std::vector{to_string(scene.m_master)});
    file({});
    REQUIRE(resources.m_asset_groups.empty());
    REQUIRE(find_asset_group(resources, scene.m_master) == COMPONENT_SECTION);
    auto history = History(document);
    auto group = std::make_unique<GroupAssetsCommand>(
      std::vector{scene.m_master});
    auto id = group->get_group();
    require_undoable(history, std::move(group));
    REQUIRE(get_group_path(resources, scene.m_master) ==
      std::vector<std::string>({"New group"}));
    require_undoable(history, std::make_unique<MoveAssetsCommand>(
      std::vector{scene.m_master}, COMPONENT_SECTION));
    REQUIRE(get_group_path(resources, scene.m_master).empty());
    REQUIRE(history.execute(std::make_unique<MoveAssetsCommand>(
      std::vector{scene.m_master}, id)));
    auto deletion = require_undoable(history,
      std::make_unique<RemoveAssetGroupCommand>(
        id, std::vector{scene.m_instance}));
    REQUIRE(history.get_undo_label() == "Delete Asset Group");
    REQUIRE(resources.m_asset_groups.empty());
    REQUIRE(resources.m_components.empty());
    REQUIRE(!document.find(scene.m_master));
    REQUIRE(!document.find(scene.m_instance));
    auto replacement = deletion->get_selection()->front();
    auto& instance = document.get(replacement);
    REQUIRE(instance.m_parent == scene.m_artboard);
    REQUIRE(instance.get_group());
    REQUIRE(!instance.get_group()->m_component_instance);
    REQUIRE(!document.get(instance.m_children.front()).get_reference());
  }

  TEST_CASE("instances") {
    auto document = Document();
    auto scene = build_scene(document);
    auto swatch = ColorSwatch(generate_node_id(), "", make_color(255, 0, 0));
    auto instances = find_swatch_instances(document, swatch);
    REQUIRE(std::find(instances.begin(), instances.end(), scene.m_rectangle) !=
      instances.end());
    REQUIRE(std::find(instances.begin(), instances.end(), scene.m_loose) !=
      instances.end());
    REQUIRE(std::find(instances.begin(), instances.end(),
      scene.m_background) == instances.end());
    auto history = History(document);
    REQUIRE(history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{scene.m_rectangle}, false)));
    instances = find_swatch_instances(document, swatch);
    REQUIRE(std::find(instances.begin(), instances.end(), scene.m_rectangle) ==
      instances.end());
    auto style = make_character_style(*document.get(scene.m_text).get_text());
    REQUIRE(find_character_style_instances(document, style) ==
      std::vector{scene.m_text});
  }

  TEST_CASE("replace_swatch") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto id = add_swatch(history, make_color(255, 0, 0));
    REQUIRE(history.execute(std::make_unique<SetFillCommand>(
      std::vector{scene.m_rectangle, scene.m_text},
      SolidFill(make_color(255, 0, 0), id))));
    auto swatch = document.get_resources().m_swatches.front();
    swatch.m_color = make_color(0, 0, 255);
    require_undoable(
      history, std::make_unique<ReplaceSwatchCommand>(swatch));
    REQUIRE(history.get_undo_label() == "Edit Color");
    REQUIRE(document.get(scene.m_rectangle).get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(0, 0, 255), id)));
    REQUIRE(document.get(scene.m_text).get_text()->m_runs.front().m_style.
      m_color == make_color(0, 0, 255));
    REQUIRE(document.get(scene.m_loose).get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(0, 0, 255))));
    REQUIRE(document.get(scene.m_background).get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(0, 0, 255))));
    require_undoable(
      history, std::make_unique<RenameSwatchCommand>(id, "Blue"));
    REQUIRE(history.get_undo_label() == "Rename Color");
    REQUIRE(document.get_resources().m_swatches.front().m_name == "Blue");
  }

  TEST_CASE("replace_swatch_by_value") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto id = add_swatch(history, make_color(0, 0, 0));
    REQUIRE(history.execute(std::make_unique<SetFillCommand>(
      std::vector{scene.m_ellipse},
      NoFill(FillPaint(SolidFill(make_color(0, 0, 0)))))));
    auto other = add_swatch(history, make_color(0, 255, 0));
    REQUIRE(history.execute(std::make_unique<SetFillCommand>(
      std::vector{scene.m_loose}, SolidFill(make_color(0, 255, 0), other))));
    auto swatch = *std::find_if(document.get_resources().m_swatches.begin(),
      document.get_resources().m_swatches.end(), [&] (const auto& swatch) {
        return swatch.m_id == id;
      });
    swatch.m_color = make_color(0, 255, 0);
    require_undoable(
      history, std::make_unique<ReplaceSwatchCommand>(swatch));
    REQUIRE(document.get(scene.m_rectangle).get_shape()->m_style.m_stroke->
      m_color == make_color(0, 255, 0));
    REQUIRE(document.get(scene.m_ellipse).get_shape()->m_style.m_fill ==
      Fill(NoFill(FillPaint(SolidFill(make_color(0, 255, 0))))));
    REQUIRE(document.get(scene.m_text).get_text()->m_runs.front().m_style.
      m_color == make_color(0, 255, 0));
    REQUIRE(document.get(scene.m_rectangle).get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(255, 0, 0))));
    REQUIRE(document.get_resources().m_swatches.size() == 1);
    REQUIRE(document.get_resources().m_swatches.front().m_id == id);
    REQUIRE(document.get(scene.m_loose).get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(0, 255, 0))));
  }

  TEST_CASE("mask_swatch") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto id = add_swatch(history, make_color(255, 0, 0));
    auto masked = NodeId();
    {
      auto transaction = Transaction(document);
      auto shape = MaskShape();
      shape.m_geometry = RectangleShape(Rect(0, 0, 10, 10), CornerRadii());
      shape.m_style = Style();
      shape.m_style->m_fill = SolidFill(make_color(255, 0, 0), id);
      auto layer = make_rectangle_shape(10, 10);
      layer.m_style.m_fill = SolidFill(make_color(255, 0, 0), id);
      auto header = make_header("Layer");
      header.m_id = generate_node_id();
      shape.m_layers = MaskLayers(std::vector{Node(
        std::move(header), layer, NodeId(), std::vector<NodeId>())});
      auto group = Group();
      group.m_mask = Mask(std::vector{shape});
      masked = transaction.append(
        document.get(scene.m_rectangle).m_parent, make_header("Masked"), group);
      transaction.append(masked, make_header("Content"),
        make_rectangle_shape(10, 10));
      transaction.commit();
    }
    auto get_fill = [&] {
      return document.get(masked).get_group()->m_mask->m_shapes.front().
        m_style->m_fill;
    };
    auto get_layer_fill = [&] {
      return document.get(masked).get_group()->m_mask->m_shapes.front().
        m_layers.get_nodes().front().get_shape()->m_style.m_fill;
    };
    auto swatch = document.get_resources().m_swatches.front();
    swatch.m_color = make_color(0, 0, 255);
    require_undoable(
      history, std::make_unique<ReplaceSwatchCommand>(swatch));
    REQUIRE(get_fill() == Fill(SolidFill(make_color(0, 0, 255), id)));
    REQUIRE(get_layer_fill() == get_fill());
    require_undoable(history, std::make_unique<RemoveSwatchCommand>(id));
    REQUIRE(get_fill() == Fill(SolidFill(make_color(0, 0, 255))));
    REQUIRE(get_layer_fill() == get_fill());
  }

  TEST_CASE("replace_gradient_swatch") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto stops = std::vector{GradientStop(0, make_color(255, 0, 0)),
      GradientStop(1, make_color(0, 0, 255))};
    auto command = std::make_unique<AddSwatchCommand>(
      ColorSwatch(SwatchId(), std::string(), make_color(0, 0, 0), stops));
    auto id = command->get_id();
    REQUIRE(history.execute(std::move(command)));
    auto gradient = GradientFill();
    gradient.m_geometry = LinearGradient(Point(0, 0), Point(1, 1));
    gradient.m_stops = stops;
    REQUIRE(history.execute(std::make_unique<SetFillCommand>(
      std::vector{scene.m_rectangle}, gradient)));
    auto swatch = document.get_resources().m_swatches.front();
    swatch.m_gradient.back().m_color = make_color(0, 255, 0);
    require_undoable(
      history, std::make_unique<ReplaceSwatchCommand>(swatch));
    gradient.m_stops = swatch.m_gradient;
    REQUIRE(document.get(scene.m_rectangle).get_shape()->m_style.m_fill ==
      Fill(gradient));
    REQUIRE(document.get(scene.m_loose).get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(255, 0, 0))));
    REQUIRE(document.get_resources().m_swatches.front().m_id == id);
  }

  TEST_CASE("remove_swatch") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto id = add_swatch(history, make_color(255, 0, 0));
    REQUIRE(history.execute(std::make_unique<SetFillCommand>(
      std::vector{scene.m_rectangle}, SolidFill(make_color(255, 0, 0), id))));
    require_undoable(history, std::make_unique<RemoveSwatchCommand>(id));
    REQUIRE(history.get_undo_label() == "Delete Color");
    REQUIRE(document.get_resources().m_swatches.empty());
    REQUIRE(document.get(scene.m_rectangle).get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(255, 0, 0))));
  }

  TEST_CASE("reorder_assets") {
    auto document = Document();
    build_scene(document);
    auto history = History(document);
    auto red = add_swatch(history, make_color(255, 0, 0));
    auto green = add_swatch(history, make_color(0, 255, 0));
    auto blue = add_swatch(history, make_color(0, 0, 255));
    auto& resources = document.get_resources();
    auto list = [&] (const std::string& group) {
      auto ids = std::vector<NodeId>();
      for(auto& entry : list_assets(resources, group)) {
        ids.push_back(entry.m_asset);
      }
      return ids;
    };
    REQUIRE(list(COLOR_SECTION) == std::vector{blue, green, red});
    require_undoable(history, std::make_unique<ReorderAssetsCommand>(
      std::vector{blue}, COLOR_SECTION, green, red));
    REQUIRE(history.get_undo_label() == "Reorder in group");
    REQUIRE(list(COLOR_SECTION) == std::vector{green, blue, red});
    require_undoable(history, std::make_unique<ReorderAssetsCommand>(
      std::vector{red}, COLOR_SECTION, NodeId(), green));
    REQUIRE(list(COLOR_SECTION) == std::vector{red, green, blue});
    auto group = std::make_unique<GroupAssetsCommand>(std::vector{green});
    auto id = group->get_group();
    REQUIRE(history.execute(std::move(group)));
    require_undoable(history, std::make_unique<ReorderAssetsCommand>(
      std::vector{blue}, id, green, NodeId()));
    REQUIRE(list(id) == std::vector{green, blue});
    REQUIRE(find_asset_group(resources, blue) == id);
  }

  TEST_CASE("add_colors") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    REQUIRE(!make_add_colors_command(document, std::vector{scene.m_mask}));
    REQUIRE(!has_new_colors(document, std::vector{scene.m_mask}));
    REQUIRE(has_new_colors(document, std::vector{scene.m_loose}));
    require_undoable(history, make_add_colors_command(
      document, std::vector{scene.m_rectangle, scene.m_loose}));
    REQUIRE(history.get_undo_label() == "Add Colors to Assets");
    auto& swatches = document.get_resources().m_swatches;
    REQUIRE(swatches.size() == 2);
    REQUIRE(swatches[0].m_color == make_color(255, 0, 0));
    REQUIRE(swatches[1].m_color == make_color(0, 0, 0));
    REQUIRE(list_assets(document.get_resources(), COLOR_SECTION) ==
      std::vector{AssetEntry(std::string(), swatches[1].m_id),
        AssetEntry(std::string(), swatches[0].m_id)});
    REQUIRE(!make_add_colors_command(document, std::vector{scene.m_loose}));
    REQUIRE(!has_new_colors(document, std::vector{scene.m_loose}));
    auto registry = CommandRegistry();
    add_asset_commands(registry);
    REQUIRE(registry.contains("object.add_color"));
    REQUIRE(registry.contains("object.add_character_style"));
  }

  TEST_CASE("add_colors_from_sources") {
    auto document = Document();
    auto scene = build_scene(document);
    {
      auto transaction = Transaction(document);
      auto text = *document.get(scene.m_text).get_text();
      auto first = text.m_base_style;
      first.m_color = make_color(0, 0, 255);
      auto second = text.m_base_style;
      second.m_color = make_color(0, 128, 0);
      text.m_runs = {TextRun(2, first), TextRun(3, second)};
      transaction.replace_payload(scene.m_text, std::move(text));
      auto ellipse = *document.get(scene.m_ellipse).get_shape();
      auto angular = GradientFill();
      angular.m_geometry = AngularGradient();
      angular.m_stops = {GradientStop(0, make_color(1, 1, 1)),
        GradientStop(1, make_color(2, 2, 2))};
      ellipse.m_style.m_fill = angular;
      transaction.replace_payload(scene.m_ellipse, std::move(ellipse));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    require_undoable(history,
      make_add_colors_command(document, std::vector{scene.m_artboard}));
    auto colors = std::vector<Color>();
    for(auto& swatch : document.get_resources().m_swatches) {
      REQUIRE(swatch.m_gradient.empty());
      colors.push_back(swatch.m_color);
    }
    auto expected = std::vector({make_color(255, 255, 255),
      make_color(255, 0, 0), make_color(0, 0, 0), make_color(0, 0, 255),
      make_color(0, 128, 0)});
    REQUIRE(colors.size() == expected.size());
    for(auto& color : expected) {
      REQUIRE(std::ranges::contains(colors, color));
    }
    require_undoable(history, make_add_character_styles_command(
      document, std::vector{scene.m_artboard}));
    REQUIRE(history.get_undo_label() == "Add Character Styles to Assets");
    REQUIRE(document.get_resources().m_character_styles.size() == 2);
  }

  TEST_CASE("find_swatch") {
    auto document = Document();
    build_scene(document);
    auto history = History(document);
    auto red = add_swatch(history, make_color(255, 0, 0));
    auto other = add_swatch(history, make_color(255, 0, 0));
    auto& resources = document.get_resources();
    REQUIRE(find_swatch(resources, SolidFill(make_color(255, 0, 0)))->m_id ==
      red);
    REQUIRE(find_swatch(resources,
      SolidFill(make_color(255, 0, 0), other))->m_id == other);
    REQUIRE(!find_swatch(resources, SolidFill(make_color(1, 0, 0))));
    REQUIRE(!find_swatch(resources, NoFill()));
  }

  TEST_CASE("character_styles") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto& text = *document.get(scene.m_text).get_text();
    REQUIRE(!find_character_style(document.get_resources(), text));
    REQUIRE(has_new_character_styles(document, std::vector{scene.m_group}));
    REQUIRE(!has_new_character_styles(
      document, std::vector{scene.m_rectangle}));
    require_undoable(history, make_add_character_styles_command(
      document, std::vector{scene.m_group}));
    REQUIRE(history.get_undo_label() == "Add Character Style to Assets");
    auto& styles = document.get_resources().m_character_styles;
    REQUIRE(styles.size() == 1);
    REQUIRE(styles.front().m_style.m_font.m_family == "Roboto");
    REQUIRE(find_character_style(document.get_resources(),
      *document.get(scene.m_text).get_text())->m_id == styles.front().m_id);
    REQUIRE(!make_add_character_styles_command(
      document, std::vector{scene.m_text}));
    REQUIRE(!has_new_character_styles(document, std::vector{scene.m_text}));
  }

  TEST_CASE("used_assets") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto nodes = std::vector{scene.m_rectangle, scene.m_group};
    REQUIRE(find_used_swatches(document, nodes).empty());
    REQUIRE(find_used_character_styles(document, nodes).empty());
    auto red = add_swatch(history, make_color(255, 0, 0));
    REQUIRE(find_used_swatches(document, std::vector{scene.m_rectangle}) ==
      std::vector{red});
    auto black = add_swatch(history, make_color(0, 0, 0));
    REQUIRE(find_used_swatches(document, std::vector{scene.m_rectangle}) ==
      std::vector{red, black});
    history.execute(make_add_character_styles_command(
      document, std::vector{scene.m_text}));
    REQUIRE(find_used_character_styles(document, nodes) == std::vector{
      document.get_resources().m_character_styles.front().m_id});
  }

  TEST_CASE("apply_character_style") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto style = CharacterStyle();
    style.m_name = "Heading";
    style.m_style.m_font = Font("Inter", "Bold", "Inter-Bold", 24);
    style.m_style.m_color = make_color(0, 0, 255);
    style.m_line_height = 30;
    auto add = std::make_unique<AddCharacterStyleCommand>(style);
    auto id = add->get_id();
    REQUIRE(history.execute(std::move(add)));
    require_undoable(history, std::make_unique<ApplyCharacterStyleCommand>(
      std::vector{scene.m_text, scene.m_rectangle}, id));
    REQUIRE(history.get_undo_label() == "Apply Character Style");
    auto& text = *document.get(scene.m_text).get_text();
    REQUIRE(text.m_runs.front().m_style.m_font.m_family == "Inter");
    REQUIRE(text.m_runs.front().m_style.m_font.m_size == 24);
    REQUIRE(text.m_runs.front().m_character_style == id);
    REQUIRE(text.m_paragraph_style.m_line_height == 30);
    auto edited = document.get_resources().m_character_styles.front();
    edited.m_style.m_font.m_size = 32;
    require_undoable(
      history, std::make_unique<ReplaceCharacterStyleCommand>(edited));
    REQUIRE(history.get_undo_label() == "Edit Character Style");
    REQUIRE(document.get(scene.m_text).get_text()->m_runs.front().m_style.
      m_font.m_size == 32);
    edited.m_style.m_font.m_postscript_name.clear();
    require_undoable(
      history, std::make_unique<ReplaceCharacterStyleCommand>(edited));
    REQUIRE(document.get(scene.m_text).get_text()->m_runs.front().m_style.
      m_font.m_postscript_name == "Inter-Bold");
    require_undoable(history,
      std::make_unique<RenameCharacterStyleCommand>(id, "Title"));
    REQUIRE(document.get_resources().m_character_styles.front().m_name ==
      "Title");
    require_undoable(
      history, std::make_unique<RemoveCharacterStyleCommand>(id));
    auto& removed = *document.get(scene.m_text).get_text();
    REQUIRE(removed.m_runs.front().m_character_style.is_nil());
    REQUIRE(removed.m_runs.front().m_style.m_font.m_size == 32);
  }

  TEST_CASE("apply_character_style_range") {
    auto document = Document();
    auto scene = build_scene(document);
    auto history = History(document);
    auto style = CharacterStyle();
    style.m_name = "Body";
    style.m_style = document.get(scene.m_text).get_text()->m_base_style;
    auto add = std::make_unique<AddCharacterStyleCommand>(style);
    auto id = add->get_id();
    REQUIRE(history.execute(std::move(add)));
    REQUIRE(history.execute(std::make_unique<ApplyCharacterStyleCommand>(
      std::vector{scene.m_text}, id, TextRange(2, 5))));
    auto& text = *document.get(scene.m_text).get_text();
    auto start = std::size_t(0);
    for(auto& run : text.m_runs) {
      if(start < 5 && start + run.m_length > 2) {
        REQUIRE(run.m_character_style == id);
      } else {
        REQUIRE(run.m_character_style.is_nil());
      }
      start += run.m_length;
    }
    REQUIRE(start == 5);
  }

  TEST_CASE("swatch_fill") {
    auto solid = ColorSwatch(generate_node_id(), "", make_color(1, 2, 3));
    REQUIRE(make_swatch_fill(solid) ==
      Fill(SolidFill(make_color(1, 2, 3), solid.m_id)));
    auto gradient = solid;
    gradient.m_gradient = {GradientStop(0, make_color(0, 0, 0)),
      GradientStop(1, make_color(255, 255, 255))};
    auto fill = std::get<GradientFill>(make_swatch_fill(gradient));
    REQUIRE(fill.m_stops == gradient.m_gradient);
    REQUIRE(fill.m_geometry ==
      GradientGeometry(LinearGradient(Point(0.5, 0), Point(0.5, 1))));
    gradient.m_gradient_kind = SwatchGradient::RADIAL;
    fill = std::get<GradientFill>(make_swatch_fill(gradient));
    REQUIRE(std::holds_alternative<RadialGradient>(fill.m_geometry));
    REQUIRE(get_swatch_gradient(fill.m_geometry) == SwatchGradient::RADIAL);
    REQUIRE(get_swatch_gradient(AngularGradient()) ==
      SwatchGradient::ANGULAR);
  }
}

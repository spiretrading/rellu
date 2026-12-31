#include <algorithm>
#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <doctest/doctest.h>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QKeySequence>
#include <QTemporaryDir>
#include <QWidget>
#include "Rellu/Commands/ArtboardCommands.hpp"
#include "Rellu/Commands/AssetCommands.hpp"
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/HeaderCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/ScrollGroupCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Localization/Localization.hpp"
#include "Rellu/Prototype/InteractionCommands.hpp"
#include "Rellu/Ui/EditActions.hpp"
#include "Rellu/Ui/XdMenus.hpp"
#include "TestDocument.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  struct Fixture {
    QWidget m_window;
    ActionRegistry m_actions;
    CommandRegistry m_commands;
    std::unique_ptr<EditActions> m_edit_actions;

    Fixture()
        : m_actions(m_window) {
      QGuiApplication::clipboard()->clear();
      add_xd_menus(m_actions);
      add_standard_commands(m_commands);
      add_repeat_grid_commands(m_commands);
      add_scroll_group_commands(m_commands);
      add_component_commands(m_commands);
      m_edit_actions = std::make_unique<EditActions>(m_actions, m_commands);
    }

    bool is_enabled(const std::string& name) const {
      return m_actions.get(name).isEnabled();
    }
  };
}

TEST_SUITE("EditActions") {
  TEST_CASE("component_layers") {
    for(auto is_main : {false, true}) {
      auto fixture = Fixture();
      auto& actions = fixture.m_actions;
      auto document = Document();
      auto ids = build_test_document(document);
      auto copies = std::vector<NodeId>();
      {
        auto transaction = Transaction(document);
        for(auto i = 0; i != 2; ++i) {
          auto group = *document.get(ids.m_instance).get_group();
          auto instance = transaction.append(
            ids.m_artboard, make_header("Button"), group);
          copies.push_back(transaction.append(instance, make_header(""),
            Reference(ids.m_master_shape)));
        }
        for(auto& copy : {ids.m_reference, copies[0], copies[1]}) {
          auto& instance = document.get(copy).m_parent;
          auto group = *document.get(instance).get_group();
          auto& role = *group.m_component_instance;
          role.m_sync_map.emplace(copy, ids.m_master_shape);
          role.m_is_main = is_main && copy == ids.m_reference;
          transaction.replace_payload(instance, group);
        }
        transaction.commit();
        document.clear_history();
      }
      auto editor = Editor(document);
      fixture.m_edit_actions->set_editor(&editor);
      editor.get_selection().select(ids.m_reference);
      REQUIRE(fixture.is_enabled("edit.copy"));
      REQUIRE(fixture.is_enabled("edit.copy_svg"));
      REQUIRE(fixture.is_enabled("edit.cut"));
      REQUIRE(actions.trigger("edit.copy"));
      REQUIRE(!editor.get_history().can_undo());
      REQUIRE(document.get(ids.m_reference).get_reference());
      auto is_shown = [&] (const NodeId& id) {
        return document.find(id) != nullptr;
      };
      auto require_cut = [&] {
        REQUIRE(!is_shown(ids.m_reference));
        REQUIRE(!is_shown(ids.m_instance));
        for(auto& copy : copies) {
          REQUIRE(is_shown(copy) == !is_main);
        }
        REQUIRE(document.get_resources().m_components.empty() == is_main);
      };
      auto require_whole = [&] {
        REQUIRE(document.get(ids.m_reference).get_reference());
        for(auto& copy : copies) {
          REQUIRE(document.get(copy).get_reference());
        }
      };
      REQUIRE(actions.trigger("edit.cut"));
      REQUIRE(editor.get_history().get_undo_label() == "Cut");
      require_cut();
      REQUIRE(editor.undo());
      require_whole();
      REQUIRE(editor.redo());
      require_cut();
      REQUIRE(editor.undo());
      editor.get_selection().clear();
      REQUIRE(actions.trigger("edit.paste"));
      require_whole();
      auto& pasted =
        document.get(editor.get_selection().get_nodes().front());
      REQUIRE(pasted.get_shape());
      REQUIRE(pasted.m_parent == ids.m_artboard);
      fixture.m_edit_actions->set_editor(nullptr);
    }
  }

  TEST_CASE("enabled_states") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    for(auto& name : actions.get_names()) {
      REQUIRE(!fixture.is_enabled(name));
    }
    auto document = Document();
    auto ids = build_test_document(document);
    auto video = Shape();
    video.m_geometry = RectangleShape(Rect(0, 0, 64, 48));
    video.m_video = Video(ImageFill(), generate_node_id(), false);
    auto video_id = NodeId();
    {
      auto transaction = Transaction(document);
      video_id =
        transaction.append(ids.m_artboard, make_header("Video"), video);
      transaction.commit();
    }
    auto editor = Editor(document);
    fixture.m_edit_actions->set_editor(&editor);
    REQUIRE(!fixture.is_enabled("edit.undo"));
    REQUIRE(!fixture.is_enabled("edit.redo"));
    REQUIRE(!fixture.is_enabled("edit.delete"));
    REQUIRE(!fixture.is_enabled("edit.copy"));
    REQUIRE(!fixture.is_enabled("edit.paste"));
    REQUIRE(!fixture.is_enabled("object.group"));
    REQUIRE(fixture.is_enabled("edit.select_all"));
    REQUIRE(fixture.is_enabled("edit.deselect_all"));
    REQUIRE(!fixture.is_enabled("object.path.add"));
    REQUIRE(actions.get("edit.delete").shortcuts().contains(
      QKeySequence(Qt::Key_Backspace)));
    editor.get_selection().select(ids.m_ellipse);
    REQUIRE(!editor.get_context().get_artboard().is_nil());
    REQUIRE(actions.trigger("edit.deselect_all"));
    REQUIRE(editor.get_selection().is_empty());
    REQUIRE(editor.get_context().get_artboard().is_nil());
    editor.get_selection().select(ids.m_ellipse);
    REQUIRE(fixture.is_enabled("edit.delete"));
    REQUIRE(fixture.is_enabled("edit.cut"));
    REQUIRE(fixture.is_enabled("edit.copy"));
    REQUIRE(fixture.is_enabled("edit.duplicate"));
    REQUIRE(fixture.is_enabled("object.group"));
    REQUIRE(!fixture.is_enabled("object.ungroup"));
    REQUIRE(fixture.is_enabled("arrange.bring_to_front"));
    REQUIRE(actions.get("object.toggle_lock").text() == "Lock");
    REQUIRE(actions.get("object.toggle_visibility").text() == "Hide");
    REQUIRE(!fixture.is_enabled("edit.paste_appearance"));
    REQUIRE(actions.trigger("edit.copy"));
    REQUIRE(fixture.is_enabled("edit.paste_appearance"));
    QGuiApplication::clipboard()->setText("Text");
    REQUIRE(!fixture.is_enabled("edit.paste_appearance"));
    REQUIRE(actions.trigger("edit.copy"));
    editor.get_selection().select(video_id);
    REQUIRE(!fixture.is_enabled("edit.paste_appearance"));
    editor.get_selection().select(ids.m_card);
    REQUIRE(fixture.is_enabled("object.ungroup"));
    editor.get_selection().select(ids.m_artboard);
    REQUIRE(!fixture.is_enabled("object.group"));
    REQUIRE(fixture.is_enabled("edit.delete"));
    fixture.m_edit_actions->set_editor(nullptr);
    REQUIRE(!fixture.is_enabled("edit.delete"));
    REQUIRE(!fixture.is_enabled("edit.select_all"));
  }

  TEST_CASE("group_container") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    fixture.m_edit_actions->set_editor(&editor);
    auto nodes = std::vector{ids.m_background, ids.m_label};
    for(auto name : {"object.group", "object.repeat_grid",
        "object.make_component", "object.scroll_group.vertical"}) {
      CAPTURE(name);
      editor.get_context().enclose({});
      editor.get_selection().select(nodes);
      REQUIRE(actions.trigger(name));
      auto wrapper = editor.get_selection().get_primary();
      REQUIRE(document.get(wrapper).m_parent == ids.m_artboard);
      REQUIRE(actions.trigger("edit.undo"));
      REQUIRE(editor.get_context().enter(ids.m_card));
      editor.get_selection().select(nodes);
      REQUIRE(actions.trigger(name));
      wrapper = editor.get_selection().get_primary();
      REQUIRE(document.get_children(ids.m_card) == std::vector{wrapper});
      REQUIRE(actions.trigger("edit.undo"));
      REQUIRE(document.get_children(ids.m_card) == nodes);
    }
  }

  TEST_CASE("asset_actions") {
    auto window = QWidget();
    auto actions = ActionRegistry(window);
    add_xd_menus(actions);
    auto commands = CommandRegistry();
    add_standard_commands(commands);
    add_asset_commands(commands);
    auto edit_actions = EditActions(actions, commands);
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    edit_actions.set_editor(&editor);
    auto& add_color = actions.get("object.add_color");
    editor.get_selection().select(ids.m_background);
    actions.validate();
    REQUIRE(add_color.isEnabled());
    REQUIRE(actions.trigger("object.add_color"));
    REQUIRE(!document.get_resources().m_swatches.empty());
    actions.validate();
    REQUIRE(!add_color.isEnabled());
    REQUIRE(!actions.trigger("object.add_color"));
    editor.undo();
    actions.validate();
    REQUIRE(add_color.isEnabled());
    editor.get_selection().clear();
    actions.validate();
    REQUIRE(!add_color.isEnabled());
    REQUIRE(!actions.get("object.add_character_style").isEnabled());
  }

  TEST_CASE("localized_history") {
    auto get_texts = [] (Language language) {
      set_language(language);
      auto fixture = Fixture();
      auto document = Document();
      auto ids = build_test_document(document);
      auto editor = Editor(document);
      fixture.m_edit_actions->set_editor(&editor);
      auto shape = Shape();
      shape.m_geometry = RectangleShape(Rect(0, 0, 10, 10));
      editor.execute(std::make_unique<InsertNodeCommand>("Draw Rectangle",
        ids.m_artboard, make_header("Rectangle 1"), shape));
      auto undo = fixture.m_actions.get("edit.undo").text();
      editor.undo();
      auto redo = fixture.m_actions.get("edit.redo").text();
      set_language(Language::ENGLISH);
      return std::pair(undo, redo);
    };
    auto german = get_texts(Language::GERMAN);
    REQUIRE(german.first == QString::fromUtf8(
      "\xE2\x80\x9ERechteck zeichnen\xE2\x80\x9C r\xC3\xBC" "ckg\xC3\xA4"
      "ngig machen"));
    REQUIRE(german.second == QString::fromUtf8(
      "\xE2\x80\x9ERechteck zeichnen\xE2\x80\x9C wiederholen"));
    auto japanese = get_texts(Language::JAPANESE);
    REQUIRE(japanese.first == QString::fromUtf8("\xE9\x95\xB7\xE6\x96\xB9\xE5"
      "\xBD\xA2\xE3\x82\x92\xE6\x8F\x8F\xE7\x94\xBB\xE3\x81\xAE\xE5\x8F\x96"
      "\xE3\x82\x8A\xE6\xB6\x88\xE3\x81\x97"));
    auto english = get_texts(Language::ENGLISH);
    REQUIRE(english.first == "Undo Draw Rectangle");
    REQUIRE(english.second == "Redo Draw Rectangle");
  }

  TEST_CASE("history") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    fixture.m_edit_actions->set_editor(&editor);
    editor.get_selection().select(ids.m_ellipse);
    REQUIRE(actions.get("edit.undo").text() == "Undo");
    REQUIRE(actions.trigger("object.group"));
    REQUIRE(fixture.is_enabled("edit.undo"));
    REQUIRE(actions.get("edit.undo").text() == "Undo Group");
    REQUIRE(fixture.is_enabled("object.ungroup"));
    REQUIRE(actions.trigger("object.toggle_lock"));
    REQUIRE(document.get(editor.get_selection().get_primary()).m_header.
      m_is_locked);
    REQUIRE(actions.get("object.toggle_lock").text() == "Unlock");
    REQUIRE(actions.get("edit.undo").text() == "Undo Lock");
    REQUIRE(actions.trigger("edit.undo"));
    REQUIRE(actions.get("edit.undo").text() == "Undo Group");
    REQUIRE(actions.get("edit.redo").text() == "Redo Lock");
    REQUIRE(actions.trigger("edit.undo"));
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector<NodeId>({ids.m_ellipse}));
    REQUIRE(!fixture.is_enabled("edit.undo"));
    REQUIRE(fixture.is_enabled("edit.redo"));
    REQUIRE(actions.trigger("arrange.send_to_back"));
    REQUIRE(document.get_children(ids.m_artboard).front() == ids.m_ellipse);
    REQUIRE(!fixture.is_enabled("edit.redo"));
  }

  TEST_CASE("clipboard") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    fixture.m_edit_actions->set_editor(&editor);
    editor.get_selection().select(ids.m_card);
    REQUIRE(actions.trigger("edit.copy"));
    REQUIRE(fixture.is_enabled("edit.paste"));
    REQUIRE(actions.trigger("edit.paste"));
    auto copy = editor.get_selection().get_primary();
    REQUIRE(copy != ids.m_card);
    REQUIRE(document.get(copy).m_parent == ids.m_artboard);
    REQUIRE(document.get_children(ids.m_artboard).back() == copy);
    REQUIRE(document.get(copy).m_children.size() == 2);
    REQUIRE(actions.get("edit.undo").text() == "Undo Paste");
    editor.get_selection().select(ids.m_ellipse);
    REQUIRE(actions.trigger("edit.cut"));
    REQUIRE(!document.find(ids.m_ellipse));
    REQUIRE(actions.get("edit.undo").text() == "Undo Cut");
    REQUIRE(actions.trigger("edit.paste"));
    auto pasted = editor.get_selection().get_primary();
    REQUIRE(document.get(pasted).get_shape());
    REQUIRE(document.get(pasted).m_parent == ids.m_artboard);
    auto other = Document();
    auto other_editor = Editor(other);
    fixture.m_edit_actions->set_editor(&other_editor);
    REQUIRE(fixture.is_enabled("edit.paste"));
    REQUIRE(actions.trigger("edit.paste"));
    auto foreign = other_editor.get_selection().get_primary();
    REQUIRE(other.is_on_canvas(foreign));
    REQUIRE(other.get(foreign).get_shape());
  }

  TEST_CASE("linked_paste_notice") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto source = XdClipboardSource("A", "C:/Designs/Library.xd");
    fixture.m_edit_actions->set_source_provider([&] { return source; });
    auto messages = std::vector<QString>();
    fixture.m_edit_actions->set_notice_handler([&] (const auto& message) {
      messages.push_back(message);
    });
    fixture.m_edit_actions->set_editor(&editor);
    editor.get_selection().select(ids.m_instance);
    REQUIRE(actions.trigger("edit.copy"));
    REQUIRE(actions.trigger("edit.paste"));
    REQUIRE(messages.empty());
    auto other = Document();
    auto other_editor = Editor(other);
    fixture.m_edit_actions->set_editor(&other_editor);
    source = XdClipboardSource("B", "C:/Designs/Screens.xd");
    REQUIRE(actions.trigger("edit.paste"));
    REQUIRE(messages == std::vector{make_color_profile_message(),
      QString("To paste linked assets across documents, publish a library "
      "from 'Library.xd'. [Learn more|https://www.adobe.com/go/"
      "xd_designsys_migration_links_not_migrated_learnmore] ")});
    fixture.m_edit_actions->set_editor(&editor);
    editor.get_selection().select(ids.m_ellipse);
    source = XdClipboardSource("A", "C:/Designs/Library.xd");
    REQUIRE(actions.trigger("edit.copy"));
    fixture.m_edit_actions->set_editor(&other_editor);
    source = XdClipboardSource("B", "C:/Designs/Screens.xd");
    REQUIRE(actions.trigger("edit.paste"));
    REQUIRE(messages.size() == 3);
    REQUIRE(messages.back() == make_color_profile_message());
  }

  TEST_CASE("converted_main_notice") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto& selection = editor.get_selection();
    auto messages = std::vector<QString>();
    auto listen = [&] {
      messages.clear();
      fixture.m_edit_actions->set_conversion_handler(
        [&] (const auto& message) {
          messages.push_back(message);
        });
    };
    listen();
    fixture.m_edit_actions->set_editor(&editor);
    auto make = [&] (std::vector<NodeId> nodes) {
      selection.select(std::move(nodes));
      REQUIRE(actions.trigger("object.make_component"));
      return selection.get_primary();
    };
    auto enter = [&] (const NodeId& container) {
      selection.select(document.get(container).m_children.front());
      REQUIRE(editor.get_context().enter(container));
    };
    auto card = make({ids.m_card});
    REQUIRE(messages.empty());
    make({card, ids.m_ellipse});
    REQUIRE(messages == std::vector{
      make_conversion_message(MainConversion::INNER, 1)});
    REQUIRE(editor.undo());
    make({card, ids.m_ellipse});
    REQUIRE(messages.size() == 1);
    REQUIRE(editor.undo());
    listen();
    enter(card);
    make({document.get(card).m_children.front()});
    REQUIRE(messages == std::vector{
      make_conversion_message(MainConversion::CREATED, 1)});
    REQUIRE(editor.undo());
    editor.get_context().enclose({});
    listen();
    auto ellipse = make({ids.m_ellipse});
    auto loose = make({ids.m_loose});
    REQUIRE(messages.empty());
    selection.select(card);
    REQUIRE(actions.trigger("edit.copy"));
    enter(loose);
    REQUIRE(actions.trigger("edit.paste"));
    REQUIRE(messages.empty());
    selection.select(card);
    REQUIRE(actions.trigger("edit.cut"));
    enter(loose);
    REQUIRE(actions.trigger("edit.paste"));
    REQUIRE(messages == std::vector{
      make_conversion_message(MainConversion::PASTED, 1)});
    REQUIRE(editor.undo());
    REQUIRE(editor.undo());
    listen();
    selection.select(std::vector{card, ellipse});
    editor.get_context().enclose({card, ellipse});
    REQUIRE(actions.trigger("edit.cut"));
    REQUIRE(actions.trigger("edit.paste"));
    REQUIRE(messages.empty());
    REQUIRE(actions.trigger("edit.undo"));
    enter(loose);
    REQUIRE(actions.trigger("edit.paste"));
    REQUIRE(messages == std::vector{
      make_conversion_message(MainConversion::PASTED, 2)});
  }

  TEST_CASE("color_profile_notice") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto source = XdClipboardSource("A", "C:/Designs/A.xd");
    fixture.m_edit_actions->set_source_provider([&] { return source; });
    auto messages = std::vector<QString>();
    fixture.m_edit_actions->set_notice_handler([&] (const auto& message) {
      messages.push_back(message);
    });
    fixture.m_edit_actions->set_editor(&editor);
    editor.get_selection().select(ids.m_ellipse);
    REQUIRE(actions.trigger("edit.copy"));
    REQUIRE(actions.trigger("edit.paste"));
    REQUIRE(messages.empty());
    auto managed = Document();
    {
      auto transaction = Transaction(managed);
      transaction.set_color_profile(ColorProfile::SRGB);
      transaction.commit();
    }
    auto managed_editor = Editor(managed);
    fixture.m_edit_actions->set_editor(&managed_editor);
    source = XdClipboardSource("B", "C:/Designs/B.xd");
    REQUIRE(actions.trigger("edit.paste"));
    REQUIRE(messages.empty());
    auto other = Document();
    auto other_editor = Editor(other);
    fixture.m_edit_actions->set_editor(&other_editor);
    source = XdClipboardSource("C", "C:/Designs/C.xd");
    REQUIRE(actions.trigger("edit.paste"));
    REQUIRE(messages == std::vector{make_color_profile_message()});
    QGuiApplication::clipboard()->setText(
      R"(<svg xmlns="http://www.w3.org/2000/svg"><rect width="5"
      height="5"/></svg>)");
    REQUIRE(actions.trigger("edit.paste"));
    REQUIRE(messages.size() == 2);
    QGuiApplication::clipboard()->setText("Plain");
    REQUIRE(actions.trigger("edit.paste"));
    REQUIRE(messages.size() == 2);
    QGuiApplication::clipboard()->clear();
  }

  TEST_CASE("color_profile_menu") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto is_srgb = [&] {
      auto srgb = actions.get("edit.color_profile.srgb").isChecked();
      REQUIRE(actions.get("edit.color_profile.unmanaged").isChecked() == !srgb);
      return srgb;
    };
    fixture.m_edit_actions->update();
    REQUIRE(!is_srgb());
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    fixture.m_edit_actions->set_editor(&editor);
    REQUIRE(!is_srgb());
    auto managed = Document();
    {
      auto transaction = Transaction(managed);
      transaction.set_color_profile(ColorProfile::SRGB);
      transaction.commit();
    }
    auto managed_editor = Editor(managed);
    fixture.m_edit_actions->set_editor(&managed_editor);
    REQUIRE(is_srgb());
    auto unmanaged = Document();
    {
      auto transaction = Transaction(unmanaged);
      transaction.set_color_profile(ColorProfile::UNMANAGED);
      transaction.commit();
    }
    auto unmanaged_editor = Editor(unmanaged);
    fixture.m_edit_actions->set_editor(&unmanaged_editor);
    REQUIRE(!is_srgb());
    fixture.m_edit_actions->set_editor(&managed_editor);
    REQUIRE(is_srgb());
    fixture.m_edit_actions->set_editor(nullptr);
    REQUIRE(!is_srgb());
  }

  TEST_CASE("color_profile_switch") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    build_test_document(document);
    auto editor = Editor(document);
    fixture.m_edit_actions->set_editor(&editor);
    auto& profile = document.get_resources().m_color_profile;
    REQUIRE(actions.trigger("edit.color_profile.unmanaged"));
    REQUIRE(profile == ColorProfile::NONE);
    REQUIRE(!editor.get_history().can_undo());
    REQUIRE(actions.get("edit.color_profile.unmanaged").isChecked());
    REQUIRE(actions.trigger("edit.color_profile.srgb"));
    REQUIRE(profile == ColorProfile::SRGB);
    REQUIRE(actions.get("edit.color_profile.srgb").isChecked());
    REQUIRE(!actions.get("edit.color_profile.unmanaged").isChecked());
    REQUIRE(actions.get("edit.undo").text() == "Undo sRGB");
    REQUIRE(actions.trigger("edit.color_profile.srgb"));
    REQUIRE(actions.get("edit.color_profile.srgb").isChecked());
    REQUIRE(editor.get_history().get_undo_count() == 1);
    REQUIRE(actions.trigger("edit.color_profile.unmanaged"));
    REQUIRE(profile == ColorProfile::UNMANAGED);
    REQUIRE(actions.get("edit.undo").text() == "Undo Unmanaged");
    REQUIRE(actions.trigger("edit.undo"));
    REQUIRE(profile == ColorProfile::SRGB);
    REQUIRE(actions.get("edit.color_profile.srgb").isChecked());
  }

  TEST_CASE("replace_image") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    auto ids = build_test_document(document);
    auto temporary = QTemporaryDir();
    REQUIRE(temporary.isValid());
    auto photo = QDir(temporary.path()).filePath("Photo.png");
    auto image = QImage(20, 10, QImage::Format_RGB32);
    image.fill(Qt::blue);
    REQUIRE(image.save(photo, "PNG"));
    {
      auto transaction = Transaction(document);
      auto shape = *document.get(ids.m_background).get_shape();
      auto fill = ImageFill();
      fill.m_size = Size(40, 40);
      shape.m_style.m_fill = fill;
      transaction.replace_payload(ids.m_background, shape);
      transaction.commit();
    }
    auto editor = Editor(document);
    fixture.m_edit_actions->set_editor(&editor);
    editor.get_selection().select(ids.m_background);
    REQUIRE(!fixture.is_enabled("object.replace_image"));
    fixture.m_edit_actions->set_image_chooser([&] {
      return std::vector{std::filesystem::path(photo.toStdU16String())};
    });
    REQUIRE(fixture.is_enabled("object.replace_image"));
    editor.get_selection().select(ids.m_ellipse);
    REQUIRE(!fixture.is_enabled("object.replace_image"));
    editor.get_selection().select(ids.m_background);
    REQUIRE(actions.trigger("object.replace_image"));
    REQUIRE(editor.get_history().get_undo_label() == "Replace Image...");
    auto& fill = document.get(ids.m_background).get_shape()->m_style.m_fill;
    auto replaced = std::get_if<ImageFill>(&fill);
    REQUIRE(replaced);
    REQUIRE(replaced->m_size == Size(20, 10));
    REQUIRE(replaced->m_scale_behavior == ScaleBehavior::COVER);
    REQUIRE(document.get_resources().m_images.contains(replaced->m_image));
  }

  TEST_CASE("import") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    fixture.m_edit_actions->set_editor(&editor);
    REQUIRE(!fixture.is_enabled("file.import"));
    auto temporary = QTemporaryDir();
    REQUIRE(temporary.isValid());
    auto photo = QDir(temporary.path()).filePath("Photo.png");
    auto image = QImage(20, 10, QImage::Format_RGB32);
    image.fill(Qt::blue);
    REQUIRE(image.save(photo, "PNG"));
    auto broken = QDir(temporary.path()).filePath("Broken.gif");
    {
      auto file = QFile(broken);
      REQUIRE(file.open(QIODevice::WriteOnly));
      file.write("GIF");
    }
    auto paths = std::vector<std::filesystem::path>();
    fixture.m_edit_actions->set_file_chooser([&] { return paths; });
    auto alerts = std::vector<XdAlertContent>();
    fixture.m_edit_actions->set_alert_handler([&] (const auto& content) {
      alerts.push_back(content);
      return 0;
    });
    auto messages = std::vector<QString>();
    fixture.m_edit_actions->set_notice_handler([&] (const auto& message) {
      messages.push_back(message);
    });
    fixture.m_edit_actions->set_view_provider([] {
      return std::optional(Rect(0, 0, 600, 600));
    });
    REQUIRE(fixture.is_enabled("file.import"));
    REQUIRE(actions.trigger("file.import"));
    REQUIRE(!editor.get_history().can_undo());
    REQUIRE(alerts.empty());
    paths = {std::filesystem::path(broken.toStdU16String())};
    REQUIRE(actions.trigger("file.import"));
    REQUIRE(!editor.get_history().can_undo());
    REQUIRE(alerts.size() == 1);
    REQUIRE(alerts.back().m_message ==
      "There was a problem importing your asset.");
    REQUIRE(messages.empty());
    paths = {std::filesystem::path(photo.toStdU16String()),
      std::filesystem::path(broken.toStdU16String())};
    REQUIRE(actions.trigger("file.import"));
    REQUIRE(alerts.size() == 2);
    REQUIRE(actions.get("edit.undo").text() == "Undo Import");
    auto& node = document.get(editor.get_selection().get_primary());
    REQUIRE(node.m_header.m_name == "Photo");
    REQUIRE(node.m_parent == ids.m_artboard);
    REQUIRE(messages == std::vector{make_color_profile_message()});
    REQUIRE(actions.trigger("edit.color_profile.srgb"));
    paths = {std::filesystem::path(photo.toStdU16String())};
    REQUIRE(actions.trigger("file.import"));
    REQUIRE(alerts.size() == 2);
    REQUIRE(messages.size() == 1);
    fixture.m_edit_actions->set_workspace(Workspace::SHARE);
    REQUIRE(!fixture.is_enabled("file.import"));
    fixture.m_edit_actions->set_workspace(Workspace::PROTOTYPE);
    REQUIRE(fixture.is_enabled("file.import"));
    fixture.m_edit_actions->set_editor(nullptr);
    REQUIRE(!fixture.is_enabled("file.import"));
  }

  TEST_CASE("import_filters") {
    REQUIRE(make_import_filters() == QStringList({"*.svg", "*.gif", "*.jpg",
      "*.jpeg", "*.png", "*.tiff", "*.tif", "*.bmp",
      "All files (*.svg;*.gif;*.jpg;*.jpeg;*.png;*.tiff;*.tif;*.bmp)"}));
  }

  TEST_CASE("import_alert") {
    auto at = [] (const char* name) {
      return std::filesystem::path(name);
    };
    auto single =
      make_import_alert({ImportFailure(at("C:/a/Bad.svg"),
        ImportError::INVALID_SVG)});
    REQUIRE(single.m_message == "There was a problem importing your SVG "
      "asset because it contains invalid SVG markup.");
    REQUIRE(single.m_explanation == "Bad.svg");
    REQUIRE(single.m_link == "Please take a look at [this document|http://"
      "adobe.com/go/xd_import_errors] for suggested ways to resolve this "
      "issue.");
    REQUIRE(single.m_buttons == std::vector<QString>{"OK"});
    REQUIRE(make_import_alert({ImportFailure(at("x.svg"),
      ImportError::SVG_CONVERSION)}).m_message ==
        "There was a problem importing your SVG asset.");
    auto same = make_import_alert({
      ImportFailure(at("a.svg"), ImportError::SVG_CONVERSION),
      ImportFailure(at("b%20c.svg"), ImportError::SVG_CONVERSION)});
    REQUIRE(same.m_message ==
      "There was a problem importing 2 of your SVG assets.");
    REQUIRE(same.m_explanation == "a.svg\nb c.svg");
    REQUIRE(make_import_alert({
      ImportFailure(at("a.svg"), ImportError::INVALID_SVG),
      ImportFailure(at("b.svg"), ImportError::INVALID_SVG)}).m_message ==
        "There was a problem importing 2 of your SVG assets because they "
        "contain invalid SVG markup.");
    auto failures = std::vector<ImportFailure>();
    for(auto name : {"1.png", "2.png", "3.png", "4.png", "5.png"}) {
      failures.push_back(ImportFailure(at(name), ImportError::IMAGE));
    }
    auto five = make_import_alert(failures);
    REQUIRE(five.m_message ==
      "There was a problem importing 5 of your assets.");
    REQUIRE(five.m_explanation == "1.png\n2.png\n3.png\n4.png\n5.png");
    failures.push_back(ImportFailure(at("6.svg"), ImportError::INVALID_SVG));
    auto mixed = make_import_alert(failures);
    REQUIRE(mixed.m_message ==
      "There was a problem importing 6 of your assets.");
    REQUIRE(mixed.m_explanation.isEmpty());
  }

  TEST_CASE("conversion_message") {
    REQUIRE(make_conversion_message(MainConversion::CREATED, 2) ==
      "Component created as an instance. "
      "[Learn more|https://adobe.com/go/xd_nested_main]");
    REQUIRE(make_conversion_message(MainConversion::INNER, 1) ==
      "The inner component has been converted from a main component to an "
      "instance. [Learn more|https://adobe.com/go/xd_nested_main]");
    REQUIRE(make_conversion_message(MainConversion::INNER, 2) ==
      "The inner components have been converted from main components to "
      "instances. [Learn more|https://adobe.com/go/xd_nested_main]");
    REQUIRE(make_conversion_message(MainConversion::PASTED, 1) ==
      "Main component was pasted as an instance. "
      "[Learn more|https://adobe.com/go/xd_nested_main]");
    REQUIRE(make_conversion_message(MainConversion::PASTED, 2) ==
      "Main components were pasted as instances. "
      "[Learn more|https://adobe.com/go/xd_nested_main]");
    set_language(Language::GERMAN);
    auto german = make_conversion_message(MainConversion::CREATED, 1);
    set_language(Language::ENGLISH);
    REQUIRE(german == "Komponente wurde als Instanz erstellt. "
      "[Weitere Infos|https://adobe.com/go/xd_nested_main]");
  }

  TEST_CASE("color_profile_message") {
    REQUIRE(make_color_profile_message() == "Colors of the pasted object may "
      "look slightly different compared to the original. [Learn more about "
      "Color Management.|https://www.adobe.com/go/xd_color_management]");
    set_language(Language::FRENCH);
    auto french = make_color_profile_message();
    set_language(Language::ENGLISH);
    REQUIRE(french.endsWith(
      "|https://www.adobe.com/go/xd_color_management_fr]"));
  }

  TEST_CASE("linked_paste_message") {
    REQUIRE(make_linked_paste_message({}).isEmpty());
    REQUIRE(make_linked_paste_message({"D:/Work/Kit.xd"}) ==
      "To paste linked assets across documents, publish a library from "
      "'Kit.xd'. [Learn more|https://www.adobe.com/go/"
      "xd_designsys_migration_links_not_migrated_learnmore] ");
    REQUIRE(make_linked_paste_message({"D:/Work/Kit.xd", "D:/Ui.xd"}) ==
      "To paste linked assets across documents, publish a library from "
      "source documents. [Learn more|https://www.adobe.com/go/"
      "xd_designsys_migration_links_not_migrated_learnmore] ");
    REQUIRE(make_linked_paste_message({"D:/A1234567890123456789.xd"}) ==
      "To paste linked assets across documents, publish a library from "
      "'A12345678...56789.xd'. [Learn more|https://www.adobe.com/go/"
      "xd_designsys_migration_links_not_migrated_learnmore] ");
    REQUIRE(make_linked_paste_message({"D:/A123456789012345.xd"}) ==
      "To paste linked assets across documents, publish a library from "
      "'A123456789012345.xd'. [Learn more|https://www.adobe.com/go/"
      "xd_designsys_migration_links_not_migrated_learnmore] ");
    set_language(Language::GERMAN);
    auto german = make_linked_paste_message({"D:/Work/Kit.xd"});
    set_language(Language::ENGLISH);
    REQUIRE(german == QString::fromUtf8("Um verkn\xC3\xBCpfte Elemente in "
      "verschiedenen Dokumenten zu verwenden, m\xC3\xBCssen Sie aus "
      "\xE2\x80\x9EKit.xd\xE2\x80\x9C heraus eine Bibliothek ver\xC3\xB6"
      "ffentlichen. [Weitere Infos|https://www.adobe.com/go/"
      "xd_designsys_migration_links_not_migrated_learnmore_de] "));
  }

  TEST_CASE("clean_after_undo") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    fixture.m_edit_actions->set_editor(&editor);
    fixture.m_edit_actions->set_view_provider([] {
      return std::optional(Rect(0, 0, 2000, 1000));
    });
    auto nudge = [&] {
      if(!editor.get_history().is_dirty()) {
        editor.get_history().seal();
      }
      editor.merge(std::make_unique<TranslateCommand>(
        editor.get_selection().get_nodes(), Point(10, 0), "Nudge Right"));
    };
    editor.get_selection().select(ids.m_card);
    REQUIRE(actions.trigger("edit.copy"));
    REQUIRE(actions.trigger("edit.paste"));
    nudge();
    REQUIRE(actions.trigger("edit.undo"));
    REQUIRE(actions.trigger("edit.undo"));
    REQUIRE(!editor.get_history().is_dirty());
    editor.get_selection().select(ids.m_card);
    REQUIRE(actions.trigger("edit.duplicate"));
    nudge();
    REQUIRE(actions.trigger("edit.undo"));
    REQUIRE(actions.trigger("edit.undo"));
    REQUIRE(!editor.get_history().is_dirty());
    REQUIRE(!fixture.is_enabled("edit.undo"));
  }

  TEST_CASE("duplicate") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    fixture.m_edit_actions->set_editor(&editor);
    fixture.m_edit_actions->set_view_provider([] {
      return std::optional(Rect(0, 0, 2000, 1000));
    });
    auto revealed = std::optional<Rect>();
    fixture.m_edit_actions->set_reveal_handler([&] (const auto& region) {
      revealed = region;
    });
    editor.get_selection().select(ids.m_instance);
    REQUIRE(actions.trigger("edit.duplicate"));
    auto instance = editor.get_selection().get_primary();
    REQUIRE(document.get(instance).m_header.m_name == "Button \xE2\x80\x93 1");
    REQUIRE(!revealed);
    editor.get_selection().select(ids.m_artboard);
    REQUIRE(actions.trigger("edit.duplicate"));
    REQUIRE(actions.get("edit.undo").text() == "Undo Duplicate");
    auto& copy = document.get(editor.get_selection().get_primary());
    REQUIRE(copy.m_header.m_name == "Home \xE2\x80\x93 1");
    REQUIRE(copy.get_artboard()->m_frame == Rect(545, 50, 375, 812));
    REQUIRE(copy.get_artboard()->m_layout_grid ==
      make_initial_grid(*copy.get_artboard()));
    REQUIRE(revealed == copy.get_artboard()->m_frame);
    fixture.m_edit_actions->set_workspace(Workspace::PROTOTYPE);
    editor.get_selection().select(ids.m_artboard);
    REQUIRE(actions.trigger("edit.duplicate"));
    REQUIRE(!document.get(editor.get_selection().get_primary()).
      get_artboard()->m_layout_grid);
  }

  TEST_CASE("delete_interactions") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    fixture.m_edit_actions->set_editor(&editor);
    fixture.m_edit_actions->set_workspace(Workspace::PROTOTYPE);
    auto add = [&] (Trigger trigger, Action action) {
      auto command = std::make_unique<AddInteractionCommand>(Interaction(
        NodeId(), ids.m_instance, std::move(trigger), std::move(action)));
      auto id = command->get_interaction().m_id;
      REQUIRE(editor.execute(std::move(command)));
      return id;
    };
    auto transition = Action(
      ArtboardTransition(ids.m_artboard, make_default_animation()));
    auto tap = add(TapTrigger(), transition);
    auto drag = add(DragTrigger(), transition);
    auto back = add(KeyTrigger("K"), PreviousArtboard());
    auto& edit = editor.get_context();
    editor.get_selection().clear();
    REQUIRE(!actions.get("edit.delete").isEnabled());
    edit.set_interactions(ids.m_instance, {drag});
    REQUIRE(actions.get("edit.delete").isEnabled());
    edit.set_interactions(NodeId(), {});
    REQUIRE(!actions.get("edit.delete").isEnabled());
    editor.get_selection().select(ids.m_instance);
    edit.set_interactions(ids.m_instance, {drag});
    REQUIRE(actions.trigger("edit.delete"));
    REQUIRE(get_interactions(document, ids.m_instance).size() == 2);
    REQUIRE(document.find(ids.m_instance));
    REQUIRE(edit.get_interactions() == std::vector{tap});
    REQUIRE(actions.get("edit.undo").text() == "Undo Delete");
    edit.set_interactions(ids.m_instance, {back});
    REQUIRE(actions.trigger("edit.delete"));
    REQUIRE(get_interactions(document, ids.m_instance).size() == 1);
    REQUIRE(edit.get_interactions().empty());
    REQUIRE(edit.get_interaction_owner() == ids.m_instance);
    auto pending = make_empty_interaction(ids.m_instance);
    pending.m_id = generate_node_id();
    edit.set_interactions(ids.m_instance, {pending.m_id});
    edit.set_pending({pending});
    auto count = editor.get_history().get_undo_count();
    REQUIRE(actions.trigger("edit.delete"));
    REQUIRE(document.find(ids.m_instance));
    REQUIRE(edit.get_pending().empty());
    REQUIRE(editor.get_history().get_undo_count() == count);
    REQUIRE(actions.trigger("edit.delete"));
    REQUIRE(!document.find(ids.m_instance));
  }

  TEST_CASE("reset_main_state") {
    auto window = QWidget();
    auto actions = ActionRegistry(window);
    add_xd_menus(actions);
    auto commands = CommandRegistry();
    add_standard_commands(commands);
    add_component_commands(commands);
    auto edit_actions = EditActions(actions, commands);
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    edit_actions.set_editor(&editor);
    editor.get_selection().select(ids.m_instance);
    REQUIRE(actions.get("object.reset_main_state").isEnabled());
    editor.get_text_selection().set(ids.m_label, 0, 0);
    REQUIRE(!actions.get("object.reset_main_state").isEnabled());
    editor.get_text_selection().clear();
    REQUIRE(actions.get("object.reset_main_state").isEnabled());
  }

  TEST_CASE("toggle_texts") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(ids.m_ellipse).m_header;
      header.m_is_locked = true;
      header.m_is_visible = false;
      header.m_is_marked_for_export = true;
      transaction.replace_header(header);
      transaction.commit();
    }
    auto editor = Editor(document);
    fixture.m_edit_actions->set_editor(&editor);
    auto require_texts = [&] (const QString& lock, const QString& visibility,
        const QString& mark) {
      REQUIRE(actions.get("object.toggle_lock").text() == lock);
      REQUIRE(actions.get("object.toggle_visibility").text() == visibility);
      REQUIRE(actions.get("object.mark_for_export").text() == mark);
    };
    require_texts("Lock", "Hide", "Mark for Export");
    editor.get_selection().select(ids.m_ellipse);
    require_texts("Unlock", "Show", "Unmark for Export");
    editor.get_selection().select(
      std::vector<NodeId>({ids.m_ellipse, ids.m_background}));
    require_texts("Lock", "Hide", "Mark for Export");
    editor.get_selection().select(ids.m_ellipse);
    editor.get_selection().clear();
    require_texts("Lock", "Hide", "Mark for Export");
    editor.get_selection().select(ids.m_ellipse);
    fixture.m_edit_actions->set_editor(nullptr);
    require_texts("Lock", "Hide", "Mark for Export");
  }

  TEST_CASE("paste_interactions") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(1000, 0, 100, 100);
      auto second =
        transaction.append(NodeId(), make_header("Second"), artboard);
      transaction.add_interaction(Interaction(NodeId(), ids.m_ellipse,
        TapTrigger(), ArtboardTransition(second)));
      transaction.commit();
    }
    auto editor = Editor(document);
    fixture.m_edit_actions->set_source_provider([] {
      return XdClipboardSource("document", "");
    });
    fixture.m_edit_actions->set_editor(&editor);
    fixture.m_edit_actions->set_workspace(Workspace::PROTOTYPE);
    auto& paste = actions.get("edit.paste_appearance");
    REQUIRE(paste.text() == "Paste Appearance");
    REQUIRE(paste.property("context_text").toString() == "Paste Interaction");
    editor.get_selection().select(ids.m_ellipse);
    REQUIRE(!paste.isEnabled());
    REQUIRE(actions.trigger("edit.copy"));
    editor.get_selection().select(ids.m_background);
    REQUIRE(paste.isEnabled());
    REQUIRE(actions.trigger("edit.paste_appearance"));
    REQUIRE(editor.get_history().get_undo_label() == "Paste Interaction");
    REQUIRE(std::ranges::count_if(document.get_prototype().m_interactions,
      [&] (const auto& interaction) {
        return interaction.m_owner == ids.m_background;
      }) == 1);
    fixture.m_edit_actions->set_workspace(Workspace::DESIGN);
    REQUIRE(paste.property("context_text").toString().isEmpty());
  }

  TEST_CASE("canvas_keys") {
    auto fixture = Fixture();
    auto& actions = fixture.m_actions;
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    auto time = std::chrono::steady_clock::time_point();
    fixture.m_edit_actions->set_clock([&] { return time; });
    fixture.m_edit_actions->set_editor(&editor);
    REQUIRE(actions.get("edit.opacity.1").shortcuts().contains(
      QKeySequence(Qt::Key_1)));
    REQUIRE(actions.get("edit.blend_mode.next").shortcuts().contains(
      QKeySequence("Shift+Alt++")));
    REQUIRE(!fixture.is_enabled("edit.opacity.5"));
    editor.get_selection().select(ids.m_ellipse);
    auto& history = editor.get_history();
    auto get_opacity = [&] {
      return document.get(ids.m_ellipse).m_header.m_opacity;
    };
    REQUIRE(actions.trigger("edit.opacity.5"));
    REQUIRE(get_opacity() == doctest::Approx(0.5));
    REQUIRE(history.get_undo_label() == "Opacity");
    auto count = history.get_undo_count();
    time += std::chrono::milliseconds(100);
    REQUIRE(actions.trigger("edit.opacity.5"));
    REQUIRE(get_opacity() == doctest::Approx(0.55));
    REQUIRE(history.get_undo_count() == count);
    time += std::chrono::seconds(1);
    REQUIRE(actions.trigger("edit.opacity.0"));
    REQUIRE(get_opacity() == 1);
    time += std::chrono::milliseconds(100);
    REQUIRE(actions.trigger("edit.opacity.7"));
    REQUIRE(get_opacity() == doctest::Approx(0.07));
    REQUIRE(history.get_undo_count() == count + 1);
    REQUIRE(actions.trigger("edit.blend_mode.next"));
    REQUIRE(document.get(ids.m_ellipse).m_header.m_blend_mode ==
      BlendMode::DARKEN);
    REQUIRE(history.get_undo_label() == "Set Blend Mode");
    REQUIRE(actions.trigger("edit.blend_mode.previous"));
    REQUIRE(document.get(ids.m_ellipse).m_header.m_blend_mode ==
      BlendMode::NORMAL);
    editor.get_selection().select(ids.m_artboard);
    REQUIRE(!fixture.is_enabled("edit.opacity.5"));
    REQUIRE(!fixture.is_enabled("edit.blend_mode.next"));
  }

  TEST_CASE("flip_while_editing_text") {
    auto window = QWidget();
    auto actions = ActionRegistry(window);
    add_xd_menus(actions);
    auto commands = CommandRegistry();
    add_standard_commands(commands);
    add_header_commands(commands, estimate_text_bounds);
    auto edit_actions = EditActions(actions, commands);
    auto document = Document();
    auto ids = build_test_document(document);
    auto editor = Editor(document);
    edit_actions.set_editor(&editor);
    editor.get_selection().select(ids.m_label);
    for(auto name : {"object.transform.flip_horizontally",
        "object.transform.flip_vertically"}) {
      REQUIRE(actions.get(name).isEnabled());
    }
    editor.get_text_selection().set(ids.m_label, 0, 0);
    for(auto name : {"object.transform.flip_horizontally",
        "object.transform.flip_vertically"}) {
      REQUIRE(!actions.get(name).isEnabled());
    }
    editor.get_text_selection().clear();
    REQUIRE(actions.get("object.transform.flip_horizontally").isEnabled());
  }

  TEST_CASE("text_properties") {
    auto fixture = Fixture();
    auto document = Document();
    auto ids = build_test_document(document);
    {
      auto transaction = Transaction(document);
      auto text = *document.get(ids.m_label).get_text();
      text.m_style.m_stroke = Stroke(make_color(0, 128, 0), 3);
      transaction.replace_payload(ids.m_label, text);
      transaction.commit();
    }
    auto editor = Editor(document);
    fixture.m_edit_actions->set_editor(&editor);
    editor.get_selection().select(
      std::vector<NodeId>({ids.m_ellipse, ids.m_label}));
    REQUIRE(fixture.m_actions.trigger("edit.copy"));
    auto& selection = editor.get_text_selection();
    REQUIRE(selection.get_last_border() == Stroke(make_color(0, 128, 0), 3));
    REQUIRE(selection.get_last_style().m_font.m_family == "Roboto");
  }
}

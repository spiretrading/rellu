#include <algorithm>
#include <array>
#include <cstddef>
#include <random>
#include <stdexcept>
#include <vector>
#include <doctest/doctest.h>
#include "SampleDocument.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  void require_undoable(Document& document, auto operation) {
    auto before = take_snapshot(document);
    {
      auto transaction = Transaction(document);
      operation(transaction);
      transaction.commit();
    }
    auto after = take_snapshot(document);
    REQUIRE(after != before);
    REQUIRE(document.undo());
    REQUIRE(take_snapshot(document) == before);
    REQUIRE(document.redo());
    REQUIRE(take_snapshot(document) == after);
    REQUIRE(document.undo());
    REQUIRE(take_snapshot(document) == before);
  }

  struct Edit {
    int m_kind;
    NodeId m_id;
    NodeId m_parent;
    double m_opacity;
  };

  void apply(Document& document, Transaction& transaction, const Edit& edit) {
    try {
      if(edit.m_kind == 0) {
        auto header = NodeHeader();
        header.m_id = edit.m_id;
        header.m_name = "Node";
        transaction.append(edit.m_parent, header, Group());
      } else if(edit.m_kind == 1) {
        transaction.remove(edit.m_id);
      } else if(edit.m_kind == 2) {
        transaction.move(edit.m_id, edit.m_parent, 0);
      } else if(auto node = document.find(edit.m_id)) {
        auto header = node->m_header;
        header.m_opacity = edit.m_opacity;
        transaction.replace_header(header);
      }
    } catch(const std::invalid_argument&) {}
  }
}

TEST_SUITE("Undo") {
  TEST_CASE("nodes") {
    auto document = Document();
    auto sample = build_sample(document);
    require_undoable(document, [&] (auto& transaction) {
      transaction.insert(sample.m_stack, 1, make_header("Inserted"),
        make_rectangle_shape(1, 1));
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.insert_root(make_header("Root"), Group());
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.remove(sample.m_stack);
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.remove(sample.m_artboard);
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.move(sample.m_rectangle, sample.m_stack, 1);
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.move(sample.m_stack, sample.m_master, 1);
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.move(sample.m_artboard, NodeId(), 1);
    });
    require_undoable(document, [&] (auto& transaction) {
      auto header = document.get(sample.m_text).m_header;
      header.m_opacity = 0.25;
      transaction.replace_header(header);
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.replace_payload(sample.m_text, make_text(u"Changed"));
    });
  }

  TEST_CASE("resources") {
    auto document = Document();
    auto sample = build_sample(document);
    require_undoable(document, [&] (auto& transaction) {
      auto component = Component();
      component.m_master =
        transaction.insert_root(make_header("Master"), Group());
      transaction.add_component(component);
    });
    require_undoable(document, [&] (auto& transaction) {
      auto component = document.get_resources().m_components.at(
        sample.m_component);
      component.m_states.clear();
      transaction.replace_component(component);
      transaction.remove(sample.m_state_tree);
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.remove_component(sample.m_component);
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.add_image(ImageResource(NodeId(), "image/png"));
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.remove_image(sample.m_image);
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.add_swatch(ColorSwatch(NodeId(), "Added"));
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.replace_swatch(ColorSwatch(sample.m_swatch, "Replaced"));
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.remove_swatch(sample.m_swatch);
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.add_character_style(CharacterStyle(NodeId(), "Added"));
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.replace_character_style(
        CharacterStyle(sample.m_character_style, "Replaced"));
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.remove_character_style(sample.m_character_style);
    });
  }

  TEST_CASE("prototype") {
    auto document = Document();
    auto sample = build_sample(document);
    require_undoable(document, [&] (auto& transaction) {
      transaction.add_interaction(Interaction(NodeId(), sample.m_text,
        KeyTrigger("Ctrl+K"), Overlay(sample.m_artboard, Point(10, 10))));
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.replace_interaction(Interaction(sample.m_interaction,
        sample.m_rectangle, DragTrigger(), VideoPlayback(sample.m_path)));
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.remove_interaction(sample.m_interaction);
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.set_home_artboard(NodeId());
    });
    require_undoable(document, [&] (auto& transaction) {
      transaction.set_flows(std::vector<Flow>());
    });
  }

  TEST_CASE("nested_structure") {
    auto document = Document();
    auto sample = build_sample(document);
    require_undoable(document, [&] (auto& transaction) {
      auto outer = transaction.insert(
        sample.m_artboard, 0, make_header("Outer"), Group());
      auto inner = transaction.append(outer, make_header("Inner"), Group());
      transaction.move(sample.m_stack, inner, 0);
      transaction.move(sample.m_rectangle, outer, 0);
      transaction.move(sample.m_compound, sample.m_stack, 1);
      transaction.remove(sample.m_ellipse);
      transaction.remove(sample.m_mask);
      auto header = document.get(sample.m_rectangle).m_header;
      header.m_name = "Moved";
      transaction.replace_header(header);
      transaction.move(inner, NodeId(), 0);
      transaction.append(sample.m_compound, make_header("Third"),
        make_rectangle_shape(2, 2));
    });
  }

  TEST_CASE("instance_states") {
    auto document = Document();
    auto sample = build_sample(document);
    {
      auto transaction = Transaction(document);
      auto tree = transaction.insert_root(make_header("Hover"), Group());
      transaction.append(
        tree, make_header("Shape"), make_rectangle_shape(1, 1));
      auto group = *document.get(sample.m_instance).get_group();
      group.m_component_instance->m_states.push_back(
        ComponentState(sample.m_state, "Hover", tree));
      transaction.replace_payload(sample.m_instance, group);
      transaction.commit();
    }
    require_undoable(document, [&] (auto& transaction) {
      transaction.remove(sample.m_instance);
    });
  }

  TEST_CASE("history") {
    auto document = Document();
    auto empty = take_snapshot(document);
    auto sample = build_sample(document);
    auto built = take_snapshot(document);
    {
      auto transaction = Transaction(document);
      transaction.remove(sample.m_stack);
      transaction.commit();
    }
    auto removed = take_snapshot(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(sample.m_text).m_header;
      header.m_name = "Edited";
      transaction.replace_header(header);
      transaction.commit();
    }
    auto edited = take_snapshot(document);
    REQUIRE(document.get_undo_count() == 3);
    REQUIRE(document.get_redo_count() == 0);
    REQUIRE(document.undo());
    REQUIRE(take_snapshot(document) == removed);
    REQUIRE(document.undo());
    REQUIRE(document.get_undo_count() == 1);
    REQUIRE(document.get_redo_count() == 2);
    REQUIRE(take_snapshot(document) == built);
    REQUIRE(document.undo());
    REQUIRE(take_snapshot(document) == empty);
    REQUIRE(!document.undo());
    REQUIRE(document.redo());
    REQUIRE(document.redo());
    REQUIRE(document.redo());
    REQUIRE(take_snapshot(document) == edited);
    REQUIRE(!document.redo());
    REQUIRE(document.undo());
    REQUIRE(document.can_redo());
    {
      auto transaction = Transaction(document);
      transaction.remove(sample.m_text);
      transaction.commit();
    }
    REQUIRE(!document.can_redo());
    document.clear_history();
    REQUIRE(!document.can_undo());
    REQUIRE(!document.can_redo());
  }

  TEST_CASE("reinsertion") {
    auto document = Document();
    auto sample = build_sample(document);
    require_undoable(document, [&] (auto& transaction) {
      auto header = document.get(sample.m_rectangle).m_header;
      transaction.remove(sample.m_stack);
      header.m_name = "Reinserted";
      transaction.append(sample.m_artboard, header, Group());
      transaction.append(
        sample.m_rectangle, make_header("Child"), make_rectangle_shape(1, 1));
    });
  }

  TEST_CASE("amend") {
    auto document = Document();
    auto sample = build_sample(document);
    auto before = take_snapshot(document);
    auto changes = std::vector<ChangeSet>();
    auto subscription = document.subscribe([&] (const auto& change) {
      changes.push_back(change);
    });
    {
      auto transaction = Transaction(document);
      auto header = document.get(sample.m_text).m_header;
      header.m_name = "First";
      transaction.replace_header(header);
      REQUIRE(transaction.commit());
    }
    {
      auto transaction = Transaction(document);
      auto header = document.get(sample.m_text).m_header;
      header.m_name = "Second";
      transaction.replace_header(header);
      transaction.remove(sample.m_stack);
      transaction.append(sample.m_artboard, make_header("Added"), Group());
      REQUIRE(transaction.amend());
    }
    auto after = take_snapshot(document);
    REQUIRE(document.get_undo_count() == 2);
    REQUIRE(changes.size() == 2);
    REQUIRE(changes[1].m_removed.front() == sample.m_stack);
    REQUIRE(changes[1].m_inserted.size() == 1);
    REQUIRE(changes[1].m_modified.size() == 2);
    REQUIRE(document.undo());
    REQUIRE(take_snapshot(document) == before);
    REQUIRE(changes.back().m_inserted.front() == sample.m_stack);
    REQUIRE(changes.back().m_removed.size() == 1);
    REQUIRE(document.get_undo_count() == 1);
    REQUIRE(document.redo());
    REQUIRE(take_snapshot(document) == after);
  }

  TEST_CASE("amend_removing_inserted") {
    auto document = Document();
    auto sample = build_sample(document);
    auto before = take_snapshot(document);
    auto count = document.get_undo_count();
    auto added = NodeId();
    {
      auto transaction = Transaction(document);
      added = transaction.append(
        sample.m_artboard, make_header("Added"), Group());
      transaction.append(added, make_header("Child"), Group());
      REQUIRE(transaction.commit());
    }
    auto size = document.get_original_records().size();
    auto header = document.get(added).m_header;
    for(auto i = 0; i != 3; ++i) {
      auto transaction = Transaction(document);
      transaction.remove(added);
      added = transaction.append(
        sample.m_artboard, make_header("Added"), Group());
      transaction.append(added, make_header("Child"), Group());
      REQUIRE(transaction.amend());
      REQUIRE(document.get_original_records().size() == size);
    }
    {
      auto transaction = Transaction(document);
      transaction.append(sample.m_artboard, header, Group());
      REQUIRE(transaction.amend());
    }
    auto after = take_snapshot(document);
    REQUIRE(document.undo());
    REQUIRE(take_snapshot(document) == before);
    REQUIRE(document.redo());
    REQUIRE(take_snapshot(document) == after);
    {
      auto transaction = Transaction(document);
      transaction.remove(added);
      transaction.remove(header.m_id);
      REQUIRE(!transaction.amend());
    }
    REQUIRE(take_snapshot(document) == before);
    REQUIRE(document.get_undo_count() == count);
  }

  TEST_CASE("amend_purpose") {
    auto document = Document();
    auto sample = build_sample(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(sample.m_text).m_header;
      header.m_name = "Renamed";
      transaction.replace_header(header);
      transaction.commit();
    }
    {
      auto transaction = Transaction(document, TransactionPurpose::AMEND);
      transaction.remove(sample.m_stack);
      REQUIRE_THROWS_AS(transaction.commit(), std::logic_error);
      REQUIRE_THROWS_AS(transaction.commit_unrecorded(), std::logic_error);
      REQUIRE(transaction.amend());
    }
    REQUIRE(!document.find(sample.m_stack));
    REQUIRE(document.get_undo_count() == 2);
    REQUIRE(document.undo());
    REQUIRE(document.find(sample.m_stack));
    REQUIRE(document.get(sample.m_text).m_header.m_name == "Text");
  }

  TEST_CASE("deferred_amendments") {
    auto documents = std::array<Document, 2>();
    auto published = std::array<std::vector<ChangeSet>, 2>();
    auto subscriptions = std::vector<Subscription>();
    for(auto i = std::size_t(0); i != documents.size(); ++i) {
      subscriptions.push_back(documents[i].subscribe(
        [&published, i] (const ChangeSet& changes) {
          published[i].push_back(changes);
        }));
    }
    auto ids = std::vector<NodeId>();
    auto random = std::mt19937(17);
    auto pick = [&] {
      if(ids.empty() || random() % 8 == 0) {
        return NodeId();
      }
      return ids[random() % ids.size()];
    };
    for(auto step = 0; step != 3000; ++step) {
      auto action = static_cast<int>(random() % 8);
      auto edits = std::vector<Edit>();
      auto count = 1 + random() % 3;
      for(auto i = std::size_t(0); i != count; ++i) {
        auto edit = Edit();
        edit.m_kind = static_cast<int>(random() % 4);
        if(action == 3) {
          edit.m_kind = 3;
        }
        edit.m_id = pick();
        if(edit.m_kind == 0 && (edit.m_id.is_nil() || random() % 3 != 0)) {
          ids.push_back(generate_node_id());
          edit.m_id = ids.back();
        }
        edit.m_parent = pick();
        edit.m_opacity = static_cast<double>(random() % 5) / 4;
        edits.push_back(edit);
      }
      for(auto i = std::size_t(0); i != documents.size(); ++i) {
        auto& document = documents[i];
        if(action == 5) {
          document.undo();
        } else if(action == 6) {
          document.redo();
        } else {
          auto purpose = TransactionPurpose::ANY;
          if(action == 1) {
            purpose = TransactionPurpose::AMEND;
          }
          auto transaction = Transaction(document, purpose);
          for(auto& edit : edits) {
            apply(document, transaction, edit);
          }
          if(action == 0 || action == 7) {
            transaction.commit();
          } else if(action == 1 || action == 2) {
            transaction.amend();
          } else if(action == 3) {
            transaction.commit_unrecorded();
          }
        }
        if(i == 1 && action == 1) {
          auto forced = Transaction(document);
        }
      }
      REQUIRE(published[0] == published[1]);
      REQUIRE(take_snapshot(documents[0]) == take_snapshot(documents[1]));
      REQUIRE(
        documents[0].get_undo_count() == documents[1].get_undo_count());
      REQUIRE(
        documents[0].get_redo_count() == documents[1].get_redo_count());
    }
    REQUIRE(published[0].size() > 400);
  }

  TEST_CASE("cancelled_amend") {
    auto document = Document();
    auto sample = build_sample(document);
    auto before = take_snapshot(document);
    auto count = 0;
    auto subscription = document.subscribe([&] (const auto&) {
      ++count;
    });
    auto rename = [&] (const std::string& name) {
      auto transaction = Transaction(document);
      auto header = document.get(sample.m_text).m_header;
      header.m_name = name;
      transaction.replace_header(header);
      return transaction.amend();
    };
    {
      auto transaction = Transaction(document);
      auto header = document.get(sample.m_text).m_header;
      header.m_name = "Renamed";
      transaction.replace_header(header);
      transaction.commit();
    }
    REQUIRE(document.get_undo_count() == 2);
    REQUIRE(!rename("Text"));
    REQUIRE(count == 2);
    REQUIRE(document.get_undo_count() == 1);
    REQUIRE(take_snapshot(document) == before);
    REQUIRE(rename("Text"));
    REQUIRE(count == 2);
    REQUIRE(document.get_undo_count() == 1);
  }

  TEST_CASE("amend_history") {
    auto document = Document();
    auto sample = build_sample(document);
    auto rename = [&] (const std::string& name) {
      auto transaction = Transaction(document);
      auto header = document.get(sample.m_text).m_header;
      header.m_name = name;
      transaction.replace_header(header);
      return transaction.amend();
    };
    {
      auto transaction = Transaction(document);
      transaction.move(sample.m_loose, NodeId(), 0);
      transaction.commit();
    }
    REQUIRE(document.undo());
    REQUIRE(document.can_redo());
    REQUIRE(rename("Renamed"));
    REQUIRE(!document.can_redo());
    REQUIRE(document.get_undo_count() == 1);
    document.clear_history();
    REQUIRE(rename("Again"));
    REQUIRE(document.get_undo_count() == 1);
    REQUIRE(document.undo());
    REQUIRE(document.get(sample.m_text).m_header.m_name == "Renamed");
  }

  TEST_CASE("reverted_commit") {
    auto document = Document();
    auto sample = build_sample(document);
    auto rename = [&] (const std::string& name, bool is_amended) {
      auto transaction = Transaction(document);
      auto header = document.get(sample.m_text).m_header;
      header.m_name = name;
      transaction.replace_header(header);
      return is_amended ? transaction.amend() : transaction.commit();
    };
    REQUIRE(rename("First", false));
    REQUIRE(rename("Second", false));
    REQUIRE(document.undo());
    auto count = document.get_undo_count();
    REQUIRE(rename("Third", false));
    REQUIRE(!document.can_redo());
    REQUIRE(!rename("First", true));
    REQUIRE(document.get_undo_count() == count);
    REQUIRE(document.can_redo());
    REQUIRE(document.redo());
    REQUIRE(document.get(sample.m_text).m_header.m_name == "Second");
    REQUIRE(document.undo());
    REQUIRE(rename("Third", false));
    REQUIRE(rename("Fourth", true));
    REQUIRE(!rename("First", true));
    REQUIRE(!document.can_redo());
  }

  TEST_CASE("reverted_move") {
    auto document = Document();
    auto sample = build_sample(document);
    auto reorder = [&] (std::size_t index, bool is_amended) {
      auto transaction = Transaction(document);
      transaction.move(sample.m_rectangle, sample.m_stack, index);
      return is_amended ? transaction.amend() : transaction.commit();
    };
    auto rename = [&] (const std::string& name, bool is_amended) {
      auto transaction = Transaction(document);
      auto header = document.get(sample.m_text).m_header;
      header.m_name = name;
      transaction.replace_header(header);
      return is_amended ? transaction.amend() : transaction.commit();
    };
    REQUIRE(!reorder(0, false));
    REQUIRE(rename("Renamed", false));
    auto renamed = take_snapshot(document);
    REQUIRE(document.undo());
    auto before = take_snapshot(document);
    auto count = document.get_undo_count();
    REQUIRE(reorder(1, false));
    REQUIRE(!document.can_redo());
    REQUIRE(reorder(1, true));
    REQUIRE(!reorder(0, true));
    REQUIRE(take_snapshot(document) == before);
    REQUIRE(document.get_undo_count() == count);
    REQUIRE(document.can_redo());
    REQUIRE(document.redo());
    REQUIRE(take_snapshot(document) == renamed);
    REQUIRE(document.undo());
    REQUIRE(reorder(1, false));
    REQUIRE(rename("Moved", true));
    REQUIRE(rename("Text", true));
    REQUIRE(!reorder(0, true));
    REQUIRE(take_snapshot(document) == before);
    REQUIRE(document.get_undo_count() == count);
    REQUIRE(!document.can_redo());
    REQUIRE(reorder(1, false));
    REQUIRE(document.undo());
    REQUIRE(take_snapshot(document) == before);
    REQUIRE(document.redo());
    REQUIRE(document.get(sample.m_stack).m_children.front() ==
      sample.m_ellipse);
  }

  TEST_CASE("published") {
    auto document = Document();
    auto sample = build_sample(document);
    auto changes = std::vector<ChangeSet>();
    auto subscription = document.subscribe([&] (const auto& change) {
      changes.push_back(change);
    });
    {
      auto transaction = Transaction(document);
      transaction.remove(sample.m_stack);
      transaction.move(sample.m_text, sample.m_mask, 0);
      transaction.commit();
    }
    document.undo();
    document.redo();
    REQUIRE(changes.size() == 3);
    REQUIRE(changes[1].m_inserted == changes[0].m_removed);
    REQUIRE(changes[1].m_removed == changes[0].m_inserted);
    REQUIRE(changes[1].m_moved == changes[0].m_moved);
    REQUIRE(changes[1].m_modified == changes[0].m_modified);
    REQUIRE(changes[2] == changes[0]);
  }

  TEST_CASE("original_records") {
    auto document = Document();
    REQUIRE(document.get_original_records().empty());
    auto sample = build_sample(document);
    auto original = document.get(sample.m_text);
    auto added = NodeId();
    {
      auto transaction = Transaction(document);
      auto header = original.m_header;
      header.m_name = "First";
      transaction.replace_header(header);
      added = transaction.append(sample.m_artboard, make_header("Added"),
        Group());
      REQUIRE(transaction.commit());
    }
    {
      auto transaction = Transaction(document);
      auto header = document.get(sample.m_text).m_header;
      header.m_name = "Second";
      transaction.replace_header(header);
      REQUIRE(transaction.amend());
    }
    auto find = [&] (const NodeId& id) {
      auto& records = document.get_original_records();
      return std::find_if(records.begin(), records.end(),
        [&] (const auto& record) { return record.first == id; });
    };
    auto& records = document.get_original_records();
    auto text = find(sample.m_text);
    REQUIRE(text != records.end());
    REQUIRE(*text->second == original);
    auto inserted = find(added);
    REQUIRE(inserted != records.end());
    REQUIRE(!inserted->second);
    REQUIRE(find(sample.m_loose) == records.end());
  }

  TEST_CASE("indexed_original_records") {
    auto document = Document();
    auto other = Document();
    auto require_indexed = [] (const Document& document) {
      auto& records = document.get_original_records();
      auto& index = document.index_original_records();
      REQUIRE(index.size() == records.size());
      for(auto& record : records) {
        REQUIRE(index.at(record.first) == record.second.get());
      }
    };
    require_indexed(document);
    auto sample = build_sample(document);
    require_indexed(document);
    auto rename = [&] (const NodeId& id, std::string name, bool is_amended) {
      auto transaction = Transaction(document);
      auto header = document.get(id).m_header;
      header.m_name = std::move(name);
      transaction.replace_header(header);
      REQUIRE((is_amended ? transaction.amend() : transaction.commit()));
    };
    rename(sample.m_text, "First", false);
    require_indexed(document);
    REQUIRE(document.index_original_records().size() == 1);
    build_sample(other);
    require_indexed(other);
    auto added = NodeId();
    {
      auto transaction = Transaction(document);
      added = transaction.append(
        sample.m_artboard, make_header("Added"), Group());
      transaction.append(added, make_header("Child"), Group());
      REQUIRE(transaction.amend());
    }
    require_indexed(document);
    REQUIRE(!document.index_original_records().at(added));
    rename(sample.m_text, "Second", true);
    rename(sample.m_loose, "Third", true);
    require_indexed(document);
    {
      auto transaction = Transaction(document);
      transaction.remove(added);
      REQUIRE(transaction.amend());
    }
    require_indexed(document);
    REQUIRE(!document.index_original_records().contains(added));
    REQUIRE(document.undo());
    require_indexed(document);
    REQUIRE(document.redo());
    require_indexed(document);
    rename(sample.m_text, "Fourth", false);
    require_indexed(document);
    REQUIRE(document.undo());
    require_indexed(document);
    rename(sample.m_stack, "Fifth", true);
    require_indexed(document);
    document.clear_history();
    require_indexed(document);
  }

  TEST_CASE("original_components") {
    auto document = Document();
    REQUIRE(document.get_original_components().empty());
    auto first = ComponentId();
    auto tree = NodeId();
    {
      auto transaction = Transaction(document);
      auto component = Component();
      component.m_name = "First";
      component.m_master =
        transaction.insert_root(make_header("First"), Group());
      tree = transaction.insert_root(make_header("Second"), Group());
      component.m_size = Size(10, 20);
      first = transaction.add_component(component);
      REQUIRE(transaction.commit());
    }
    auto original = document.get_resources().m_components.at(first);
    auto second = ComponentId();
    {
      auto transaction = Transaction(document);
      auto component = original;
      component.m_size = Size(30, 40);
      transaction.replace_component(component);
      auto added = Component();
      added.m_name = "Second";
      added.m_master = tree;
      second = transaction.add_component(added);
      REQUIRE(transaction.commit());
    }
    {
      auto transaction = Transaction(document);
      auto component = document.get_resources().m_components.at(first);
      component.m_size = Size(50, 60);
      transaction.replace_component(component);
      REQUIRE(transaction.amend());
    }
    auto& components = document.get_original_components();
    REQUIRE(components.size() == 2);
    auto find = [&] (const ComponentId& id) {
      return std::find_if(components.begin(), components.end(),
        [&] (const auto& entry) { return entry.first == id; });
    };
    REQUIRE(find(first)->second == original);
    REQUIRE(!find(second)->second);
    document.undo();
    REQUIRE(document.get_original_components().size() == 1);
    REQUIRE(!document.get_original_components().front().second);
  }
}

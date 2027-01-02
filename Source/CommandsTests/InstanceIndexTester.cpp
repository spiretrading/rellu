#include <optional>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/InstanceIndex.hpp"
#include "Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  struct Sample {
    ComponentId m_component;
    NodeId m_master;
    NodeId m_shape;
    std::vector<NodeId> m_instances;
  };

  NodeId add_instance(Transaction& transaction, const Sample& sample,
      NodeId id = NodeId()) {
    auto role = Group();
    role.m_component_instance =
      ComponentInstance(sample.m_component, StateId(), Size(40, 20));
    auto header = make_header("Copy");
    header.m_id = id;
    auto instance = transaction.append(NodeId(), header, role);
    transaction.append(
      instance, make_header(""), Reference(sample.m_shape));
    return instance;
  }

  Sample build_sample(Document& document) {
    auto sample = Sample();
    auto transaction = Transaction(document);
    sample.m_master =
      transaction.insert_root(make_header("Badge"), Group());
    sample.m_shape = transaction.append(sample.m_master,
      make_header("Plate"), make_rectangle_shape(40, 20));
    auto component = Component();
    component.m_name = "Badge";
    component.m_master = sample.m_master;
    component.m_size = Size(40, 20);
    sample.m_component = transaction.add_component(component);
    for(auto i = 0; i != 3; ++i) {
      sample.m_instances.push_back(add_instance(transaction, sample));
    }
    transaction.commit();
    return sample;
  }

  void require_current(InstanceIndex& index, const Document& document) {
    auto instances = index.get(document);
    auto expected = InstanceIndex().get(document);
    REQUIRE(instances->m_ids == expected->m_ids);
    REQUIRE(instances->m_owners == expected->m_owners);
    REQUIRE(instances->m_users == expected->m_users);
  }
}

TEST_SUITE("InstanceIndex") {
  TEST_CASE("moved_layers") {
    auto document = Document();
    auto sample = build_sample(document);
    auto index = InstanceIndex();
    auto instances = index.get(document);
    REQUIRE(instances->m_ids == sample.m_instances);
    REQUIRE(instances->m_users.at(sample.m_component) == sample.m_instances);
    auto transaction = Transaction(document);
    for(auto& id : {sample.m_shape, sample.m_instances[1]}) {
      auto header = document.get(id).m_header;
      header.m_transform = make_translation(5, 5);
      transaction.replace_header(header);
    }
    REQUIRE(index.get(document) == instances);
  }

  TEST_CASE("remove_and_add_in_one_edit") {
    auto document = Document();
    auto sample = build_sample(document);
    auto index = InstanceIndex();
    auto instances = index.get(document);
    auto size = document.get_nodes().get_size();
    SUBCASE("same_ids") {
      auto transaction = Transaction(document);
      transaction.remove(sample.m_instances[1]);
      transaction.remove(sample.m_instances[2]);
      add_instance(transaction, sample, sample.m_instances[1]);
      add_instance(transaction, sample, sample.m_instances[2]);
      transaction.commit();
    }
    SUBCASE("other_ids") {
      auto transaction = Transaction(document);
      transaction.remove(sample.m_instances[0]);
      add_instance(transaction, sample);
      transaction.commit();
    }
    REQUIRE(document.get_nodes().get_size() == size);
    require_current(index, document);
    REQUIRE(index.get(document)->m_ids != instances->m_ids);
    document.undo();
    require_current(index, document);
    document.redo();
    require_current(index, document);
  }

  TEST_CASE("changed_role") {
    auto document = Document();
    auto sample = build_sample(document);
    auto index = InstanceIndex();
    index.get(document);
    auto transaction = Transaction(document);
    auto tree = transaction.insert_root(make_header("State"), Group());
    require_current(index, document);
    auto payload = *document.get(sample.m_instances[1]).get_group();
    auto state = ComponentState();
    state.m_id = generate_node_id();
    state.m_tree = tree;
    payload.m_component_instance->m_states.push_back(state);
    transaction.replace_payload(sample.m_instances[1], payload);
    REQUIRE(index.get(document)->m_owners.at(tree) == sample.m_instances[1]);
    require_current(index, document);
    payload.m_component_instance = std::nullopt;
    transaction.replace_payload(sample.m_instances[1], payload);
    require_current(index, document);
    REQUIRE(index.get(document)->m_ids.size() == 2);
  }

  TEST_CASE("memo") {
    auto document = Document();
    auto other = Document();
    auto index = InstanceIndex();
    REQUIRE(!InstanceMemo::find(document));
    {
      auto memo = InstanceMemo(document, index);
      REQUIRE(InstanceMemo::find(document) == &index);
      REQUIRE(!InstanceMemo::find(other));
    }
    REQUIRE(!InstanceMemo::find(document));
  }
}

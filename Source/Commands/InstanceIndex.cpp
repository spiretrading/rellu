#include <algorithm>
#include <utility>
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/InstanceIndex.hpp"

using namespace Rellu;

namespace {
  thread_local auto active_memo = static_cast<InstanceMemo*>(nullptr);
}

InstanceIndex::InstanceIndex()
  : m_document(nullptr),
    m_position(0),
    m_structure_count(0) {}

std::shared_ptr<const Instances> InstanceIndex::get(const Document& document) {
  auto lock = std::lock_guard(m_mutex);
  if(!is_current(document)) {
    build(document);
  }
  m_position = document.get_modification_count();
  return m_instances;
}

InstanceIndex::Role InstanceIndex::make_role(
    const ComponentInstance& instance) {
  auto role = Role(instance.m_component);
  role.m_trees.reserve(instance.m_states.size());
  for(auto& state : instance.m_states) {
    role.m_trees.push_back(state.m_tree);
  }
  return role;
}

bool InstanceIndex::is_current(const Document& document) const {
  if(!m_instances || m_document != &document ||
      m_structure_count != document.get_structure_count()) {
    return false;
  }
  auto modified = document.get_modified_since(m_position);
  return modified && std::ranges::all_of(*modified, [&] (const auto& id) {
    auto node = document.find(id);
    auto instance = node ? get_instance_role(*node) : nullptr;
    auto role = m_roles.find(id);
    if(!instance || role == m_roles.end()) {
      return !instance && role == m_roles.end();
    }
    return role->second == make_role(*instance);
  });
}

void InstanceIndex::build(const Document& document) {
  auto instances = std::make_shared<Instances>();
  instances->m_ids = document.get_nodes().find_if([] (const auto& node) {
    return get_instance_role(node) != nullptr;
  });
  m_roles.clear();
  m_roles.reserve(instances->m_ids.size());
  for(auto& id : instances->m_ids) {
    auto role = make_role(*get_instance_role(document.get(id)));
    for(auto& tree : role.m_trees) {
      instances->m_owners.emplace(tree, id);
    }
    instances->m_users[role.m_component].push_back(id);
    m_roles.emplace(id, std::move(role));
  }
  m_document = &document;
  m_structure_count = document.get_structure_count();
  m_instances = std::move(instances);
}

InstanceMemo::InstanceMemo(const Document& document, InstanceIndex& index)
    : m_document(&document),
      m_index(&index),
      m_previous(active_memo) {
  active_memo = this;
}

InstanceMemo::~InstanceMemo() {
  active_memo = m_previous;
}

InstanceIndex* InstanceMemo::find(const Document& document) {
  for(auto memo = active_memo; memo; memo = memo->m_previous) {
    if(memo->m_document == &document) {
      return memo->m_index;
    }
  }
  return nullptr;
}

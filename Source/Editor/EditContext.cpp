#include <algorithm>
#include <cstddef>
#include <utility>
#include <variant>
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Editor/EditContext.hpp"

using namespace Rellu;

namespace {
  std::vector<NodeId> get_enterable_ancestors(
      const Document& document, const NodeId& id) {
    auto ancestors = std::vector<NodeId>();
    auto node = document.find(id);
    while(node && !node->m_parent.is_nil()) {
      node = document.find(node->m_parent);
      if(node && is_enterable(document, node->get_id())) {
        ancestors.push_back(node->get_id());
      }
    }
    std::reverse(ancestors.begin(), ancestors.end());
    return ancestors;
  }

  NodeId pop(const Document& document, std::vector<NodeId>& containers) {
    while(!containers.empty()) {
      auto container = containers.back();
      containers.pop_back();
      if(document.find(container) &&
          !is_shown_as_repeat_grid(document, container)) {
        return container;
      }
    }
    return NodeId();
  }

  NodeId find_target(
      const Document& document, const NodeId& hit, const NodeId& container) {
    auto is_inside_grid = is_shown_as_repeat_grid(document, container);
    auto target = NodeId();
    auto current = hit;
    while(auto node = document.find(current)) {
      if(node->m_parent == container) {
        if(is_inside_grid) {
          return target;
        }
        return current;
      }
      target = current;
      current = node->m_parent;
    }
    return NodeId();
  }
}

bool Rellu::is_enterable(const Document& document, const NodeId& id) {
  auto node = find_rendered_node(document, id);
  if(!node) {
    return false;
  }
  auto shape = node->get_shape();
  return node->get_group() || shape &&
    std::holds_alternative<CompoundShape>(shape->m_geometry);
}

EditContext::EditContext(Document& document)
    : m_document(&document),
      m_is_prototyping(false) {
  m_subscription = document.subscribe([this] (const ChangeSet& changes) {
    on_change(changes);
  });
}

const NodeId& EditContext::get_container() const {
  return m_container;
}

NodeId EditContext::get_scroll_group() const {
  auto node = m_document->find(m_container);
  while(node) {
    if(auto group = node->get_group(); group && group->m_scroll_group) {
      return node->get_id();
    } else if(node->m_parent.is_nil()) {
      break;
    }
    node = m_document->find(node->m_parent);
  }
  return NodeId();
}

const NodeId& EditContext::get_artboard() const {
  return m_artboard;
}

const NodeId& EditContext::get_hover() const {
  return m_hover;
}

const InteractionId& EditContext::get_interaction() const {
  return m_interaction;
}

const std::vector<InteractionId>& EditContext::get_interactions() const {
  return m_interactions;
}

const NodeId& EditContext::get_interaction_owner() const {
  return m_interaction_owner;
}

bool EditContext::is_prototyping() const {
  return m_is_prototyping;
}

std::optional<InteractionSelection>
    EditContext::get_interaction_selection() const {
  if(!m_is_prototyping) {
    return std::nullopt;
  }
  return InteractionSelection(m_interactions, m_pending);
}

void EditContext::set_prototyping(bool is_prototyping) {
  m_is_prototyping = is_prototyping;
}

void EditContext::restore_interactions(const NodeId& owner,
    const std::optional<InteractionSelection>& selection) {
  if(!m_is_prototyping) {
    return;
  }
  if(!selection) {
    set_interactions(owner, {});
    return;
  }
  auto& stored = m_document->get_prototype().m_interactions;
  auto interactions = std::vector<InteractionId>();
  auto pending = std::vector<Interaction>();
  for(auto& id : selection->m_interactions) {
    auto existing = std::ranges::find(stored, id, &Interaction::m_id);
    if(existing != stored.end()) {
      if(m_document->find(existing->m_owner)) {
        interactions.push_back(id);
      }
      continue;
    }
    auto entry =
      std::ranges::find(selection->m_pending, id, &Interaction::m_id);
    if(entry != selection->m_pending.end() &&
        m_document->find(entry->m_owner)) {
      interactions.push_back(id);
      pending.push_back(*entry);
    }
  }
  set_interactions(owner, std::move(interactions));
  set_pending(std::move(pending));
}

const std::optional<Interaction>& EditContext::get_last_edited() const {
  return m_last_edited;
}

void EditContext::set_last_edited(std::optional<Interaction> interaction) {
  m_last_edited = std::move(interaction);
}

const std::vector<Interaction>& EditContext::get_pending() const {
  return m_pending;
}

void EditContext::set_pending(std::vector<Interaction> interactions) {
  std::erase_if(interactions, [&] (const auto& interaction) {
    return !std::ranges::contains(m_interactions, interaction.m_id);
  });
  if(interactions == m_pending) {
    return;
  }
  m_pending = std::move(interactions);
  m_signal();
}

NodeId EditContext::get_scope() const {
  if(!m_container.is_nil()) {
    return m_container;
  }
  return m_artboard;
}

bool EditContext::enter(const NodeId& container) {
  if(!is_enterable(*m_document, container)) {
    return false;
  }
  if(is_shown_as_repeat_grid(*m_document, container)) {
    auto& cells = m_document->get(container).m_children;
    return !cells.empty() && enter(cells.front());
  }
  auto artboard = find_artboard(*m_document, container);
  if(container == m_container &&
      (artboard.is_nil() || artboard == m_artboard)) {
    return true;
  }
  m_container = container;
  m_ancestors = get_enterable_ancestors(*m_document, container);
  if(!artboard.is_nil()) {
    m_artboard = artboard;
  }
  m_signal();
  return true;
}

void EditContext::exit() {
  if(m_container.is_nil()) {
    return;
  }
  m_container = pop(*m_document, m_ancestors);
  m_signal();
}

void EditContext::enclose(const std::vector<NodeId>& nodes) {
  auto containers = std::vector<NodeId>();
  for(auto i = std::size_t(0); i != nodes.size(); ++i) {
    auto ancestors = get_enterable_ancestors(*m_document, nodes[i]);
    if(i == 0) {
      containers = std::move(ancestors);
    } else {
      containers.erase(std::mismatch(containers.begin(), containers.end(),
        ancestors.begin(), ancestors.end()).first, containers.end());
    }
  }
  auto container = pop(*m_document, containers);
  if(container == m_container && containers == m_ancestors) {
    return;
  }
  m_container = container;
  m_ancestors = std::move(containers);
  if(!m_container.is_nil()) {
    if(auto artboard = find_artboard(*m_document, m_container);
        !artboard.is_nil()) {
      m_artboard = artboard;
    }
  }
  m_signal();
}

void EditContext::restore_container(const NodeId& container) {
  if(!enter(container)) {
    enclose({});
  }
}

void EditContext::set_artboard(const NodeId& artboard) {
  if(artboard == m_artboard) {
    return;
  }
  if(!artboard.is_nil()) {
    auto node = m_document->find(artboard);
    if(!node || !node->get_artboard()) {
      return;
    }
  }
  m_artboard = artboard;
  m_signal();
}

void EditContext::set_hover(const NodeId& hover) {
  if(hover == m_hover || (!hover.is_nil() && !m_document->find(hover))) {
    return;
  }
  m_hover = hover;
  m_signal();
}

void EditContext::set_interaction(const InteractionId& interaction) {
  if(interaction.is_nil()) {
    set_interactions(NodeId(), {});
    return;
  }
  auto owner = NodeId();
  for(auto& candidate : m_document->get_prototype().m_interactions) {
    if(candidate.m_id == interaction) {
      owner = candidate.m_owner;
    }
  }
  set_interactions(owner, {interaction});
}

void EditContext::set_interactions(
    const NodeId& owner, std::vector<InteractionId> interactions) {
  if(owner == m_interaction_owner && interactions == m_interactions) {
    return;
  }
  m_interaction_owner = owner;
  m_interactions = std::move(interactions);
  std::erase_if(m_pending, [&] (const auto& interaction) {
    return !std::ranges::contains(m_interactions, interaction.m_id);
  });
  if(m_interactions.empty()) {
    m_interaction = InteractionId();
  } else {
    m_interaction = m_interactions.front();
  }
  m_signal();
}

NodeId EditContext::resolve(const NodeId& hit) const {
  auto node = m_document->find(hit);
  if(!node) {
    return NodeId();
  }
  auto container = m_document->find(m_container);
  while(container) {
    auto target = find_target(*m_document, hit, container->get_id());
    if(!target.is_nil()) {
      return target;
    }
    container = m_document->find(container->m_parent);
  }
  while(!node->m_parent.is_nil()) {
    auto parent = m_document->find(node->m_parent);
    if(!parent || parent->get_artboard()) {
      break;
    }
    node = parent;
  }
  return node->get_id();
}

Subscription EditContext::subscribe(std::function<void ()> observer) {
  return m_signal.subscribe(std::move(observer));
}

void EditContext::on_change(const ChangeSet& changes) {
  if(changes.m_removed.empty()) {
    return;
  }
  auto is_changed = false;
  if(!m_container.is_nil() && !m_document->find(m_container)) {
    m_container = pop(*m_document, m_ancestors);
    m_ancestors = get_enterable_ancestors(*m_document, m_container);
    is_changed = true;
  }
  if(!m_artboard.is_nil() && !m_document->find(m_artboard)) {
    m_artboard = NodeId();
    is_changed = true;
  }
  if(!m_hover.is_nil() && !m_document->find(m_hover)) {
    m_hover = NodeId();
    is_changed = true;
  }
  if(is_changed) {
    m_signal();
  }
}

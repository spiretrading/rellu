#include <algorithm>
#include <optional>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/Compounds.hpp"
#include "Rellu/Commands/NodeSelection.hpp"
#include "Rellu/Model/CompoundResolution.hpp"
#include "Rellu/Model/IdSet.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "Rellu/Model/ShapeGeometry.hpp"
#include "Rellu/Model/Transaction.hpp"

using namespace Rellu;

namespace {
  constexpr auto TOLERANCE = 0.01;
  constexpr auto MAXIMUM_DEPTH = 256;
  constexpr auto OPERAND_CHANGES =
    ChangeMask::TRANSFORM | ChangeMask::GEOMETRY | ChangeMask::CHILDREN;
  constexpr auto RESULT_CHANGES = ChangeMask::GEOMETRY | ChangeMask::CHILDREN;

  const CompoundShape* get_compound(const Node& node) {
    if(auto shape = node.get_shape()) {
      return std::get_if<CompoundShape>(&shape->m_geometry);
    }
    return nullptr;
  }

  struct Entry {
    bool m_is_shared;
    int m_depth;
    NodeId m_id;

    bool operator ==(const Entry&) const = default;
  };

  const Node* find_compound_source(
      const Document& document, const Node& node) {
    auto reference = node.get_reference();
    if(!reference || !reference->m_has_children) {
      return nullptr;
    }
    auto resolution = resolve_reference(document.get_nodes(), node.get_id());
    if(!resolution) {
      return nullptr;
    }
    auto source = document.find(resolution->m_source);
    return source && get_compound(*source) ? source : nullptr;
  }

  bool is_reshaped(const Document& document, const Node& node,
      const CompoundFilter& filter, const TextOutliner& outliner) {
    auto source = find_compound_source(document, node);
    if(!source) {
      return false;
    }
    auto own = *source;
    own.m_children = node.m_children;
    if(filter && !filter(own)) {
      return false;
    }
    auto result =
      combine_operands(document.get_nodes(), own, TOLERANCE, {}, outliner);
    return result && result != combine_operands(
      document.get_nodes(), *source, TOLERANCE, {}, outliner);
  }

  Entry make_entry(const Document& document, const Node& node) {
    auto depth = 0;
    auto current = &node;
    while(depth != MAXIMUM_DEPTH && !current->m_parent.is_nil()) {
      auto parent = document.find(current->m_parent);
      if(!parent) {
        break;
      }
      current = parent;
      ++depth;
    }
    return Entry(!document.is_on_canvas(current->get_id()), depth,
      node.get_id());
  }

  bool is_shared(const Document& document, const Node& node, IdSet& shown) {
    auto current = &node;
    for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
      if(shown.contains(current->get_id())) {
        break;
      }
      auto parent = document.find(current->m_parent);
      if(!parent) {
        if(!document.is_on_canvas(current->get_id())) {
          return true;
        }
        break;
      }
      current = parent;
    }
    current = &node;
    while(current && shown.insert(current->get_id())) {
      current = document.find(current->m_parent);
    }
    return false;
  }

  bool is_on_canvas(const Document& document, const Node& node) {
    auto current = &node;
    for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
      auto parent = document.find(current->m_parent);
      if(!parent) {
        return document.is_on_canvas(current->get_id());
      }
      current = parent;
    }
    return false;
  }

  bool is_operand(const Document& document, const Node& node) {
    auto parent = document.find(node.m_parent);
    return parent &&
      (get_compound(*parent) || find_compound_source(document, *parent));
  }

  void add_compounds(const Document& document, const NodeId& id,
      bool is_result_changed, IdSet& visited, std::vector<Entry>& compounds) {
    auto node = document.find(id);
    if(!node) {
      return;
    }
    if(is_result_changed && get_compound(*node)) {
      compounds.push_back(make_entry(document, *node));
    }
    for(auto depth = 0; depth != MAXIMUM_DEPTH; ++depth) {
      auto parent = document.find(node->m_parent);
      if(!parent || parent->get_artboard() ||
          !visited.insert(parent->get_id())) {
        return;
      }
      if(get_compound(*parent) || find_compound_source(document, *parent)) {
        compounds.push_back(make_entry(document, *parent));
      }
      node = parent;
    }
  }

  void add_lineage(const Document& document, const NodeId& id,
      std::unordered_set<NodeId>& lineage) {
    auto current = id;
    for(auto depth = 0; depth != MAXIMUM_DEPTH && !current.is_nil(); ++depth) {
      auto node = document.find(current);
      if(!node || !lineage.insert(current).second) {
        return;
      }
      current = node->m_parent;
    }
  }

  bool is_affected(const Document& document, const Node& node,
      const std::unordered_set<NodeId>& lineage, int depth) {
    if(depth == MAXIMUM_DEPTH) {
      return false;
    }
    auto source = node.get_reference() ? &node : nullptr;
    for(auto chain = 0; source && chain != MAXIMUM_DEPTH; ++chain) {
      auto reference = source->get_reference();
      if(!reference) {
        break;
      }
      if(lineage.contains(reference->m_source)) {
        return true;
      }
      source = document.find(reference->m_source);
    }
    if(get_compound(node) && depth != 0) {
      return false;
    }
    for(auto& id : node.m_children) {
      if(auto child = document.find(id)) {
        if(is_affected(document, *child, lineage, depth + 1)) {
          return true;
        }
      }
    }
    return false;
  }

  void add_referencing_compounds(const Document& document,
      const std::unordered_set<NodeId>& lineage,
      IdSet& visited, std::vector<Entry>& compounds) {
    document.get_nodes().for_each([&] (const Node& node) {
      if(get_compound(node) && is_affected(document, node, lineage, 0)) {
        compounds.push_back(make_entry(document, node));
        add_compounds(
          document, node.get_id(), false, visited, compounds);
      }
    });
  }
}

bool Rellu::refresh_compounds(Document& document, const ChangeSet& changes,
    const CompoundFilter& filter, const TextOutliner& outliner) {
  auto compounds = std::vector<Entry>();
  auto lineage = std::unordered_set<NodeId>();
  auto visited = IdSet();
  auto shown = IdSet();
  auto add_changed = [&] (const NodeId& id) {
    auto node = document.find(id);
    if(node && is_shared(document, *node, shown)) {
      add_lineage(document, id, lineage);
    }
  };
  auto inserted_nodes =
    IdSet(changes.m_inserted.begin(), changes.m_inserted.end());
  auto inserted = select_nodes(changes.m_inserted, [&] (const auto& id) {
    auto node = document.find(id);
    return node && (!inserted_nodes.contains(node->m_parent) ||
      is_operand(document, *node) || !is_on_canvas(document, *node));
  });
  for(auto& id : inserted) {
    add_compounds(document, id, false, visited, compounds);
    add_changed(id);
  }
  for(auto& id : changes.m_moved) {
    add_compounds(document, id, false, visited, compounds);
    add_changed(id);
  }
  for(auto& change : changes.m_modified) {
    if(is_set(change.m_mask, OPERAND_CHANGES)) {
      add_compounds(document, change.m_id,
        is_set(change.m_mask, RESULT_CHANGES), visited, compounds);
      add_changed(change.m_id);
    }
  }
  if(!lineage.empty()) {
    add_referencing_compounds(document, lineage, visited, compounds);
  }
  if(compounds.empty()) {
    return false;
  }
  std::sort(compounds.begin(), compounds.end(),
    [] (const auto& left, const auto& right) {
      if(left.m_is_shared != right.m_is_shared) {
        return left.m_is_shared;
      } else if(left.m_depth != right.m_depth) {
        return left.m_depth > right.m_depth;
      }
      return left.m_id < right.m_id;
    });
  compounds.erase(std::unique(compounds.begin(), compounds.end()),
    compounds.end());
  auto transaction = std::optional<Transaction>();
  for(auto& entry : compounds) {
    auto node = document.find(entry.m_id);
    if(!node) {
      continue;
    }
    if(is_reshaped(document, *node, filter, outliner)) {
      if(!transaction) {
        transaction.emplace(document, TransactionPurpose::AMEND);
      }
      materialize_reference(document, *transaction, entry.m_id);
      node = document.find(entry.m_id);
    }
    auto compound = get_compound(*node);
    if(!compound || (filter && !filter(*node))) {
      continue;
    }
    auto result =
      combine_operands(document.get_nodes(), *node, TOLERANCE, {}, outliner);
    if(!result || *result == *compound->m_path) {
      continue;
    }
    auto shape = *node->get_shape();
    std::get<CompoundShape>(shape.m_geometry).m_path =
      Shared(std::move(*result));
    if(!transaction) {
      transaction.emplace(document, TransactionPurpose::AMEND);
    }
    transaction->replace_payload(entry.m_id, std::move(shape));
  }
  if(!transaction) {
    return false;
  }
  transaction->amend();
  return true;
}

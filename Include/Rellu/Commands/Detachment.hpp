#ifndef RELLU_COMMANDS_DETACHMENT_HPP
#define RELLU_COMMANDS_DETACHMENT_HPP
#include <memory>
#include <unordered_map>
#include <vector>
#include "Rellu/Model/Component.hpp"
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/NodeId.hpp"

namespace Rellu {

  /**
   * Copies layers with the trees, components and images they need into an
   * empty document, keeping every id.
   * @param document The document holding the layers.
   * @param roots The ids of the layers.
   * @param copy The document to copy the layers into.
   */
  void duplicate_layers(const Document& document,
    const std::vector<NodeId>& roots, Document& copy);

  /**
   * Makes a copy of layers inside component instances that is independent of
   * the outer components, what these changed becoming the layers' own changes.
   * @param document The document holding the layers.
   * @param roots The ids of the layers.
   * @return A document holding the layers by the same ids, or null if they
   *         depend on no outer component.
   */
  std::unique_ptr<Document> detach_layers(
    const Document& document, const std::vector<NodeId>& roots);

  /**
   * Finds what the component instances among layers within a component
   * instance hold once they are independent of it.
   * @param document The document holding the layers.
   * @param root The id of the topmost layer.
   * @return The roles of the instances by their ids.
   */
  std::unordered_map<NodeId, ComponentInstance> find_detached_roles(
    const Document& document, const NodeId& root);
}

#endif

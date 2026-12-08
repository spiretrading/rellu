#ifndef RELLU_COMMANDS_LOCKS_HPP
#define RELLU_COMMANDS_LOCKS_HPP
#include <vector>
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/NodeId.hpp"

namespace Rellu {

  /**
   * Returns <code>true</code> iff a node or one of its containers is locked.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  bool is_locked_node(const Document& document, const NodeId& id);

  /**
   * Returns <code>true</code> iff one of a node's containers is locked.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  bool has_locked_container(const Document& document, const NodeId& id);

  /**
   * Returns the nodes Adobe XD's editing commands act on among selected
   * nodes: those neither locked nor inside a locked container.
   * @param document The document holding the nodes.
   * @param nodes The selected nodes.
   * @return The editable <i>nodes</i> in their given order.
   */
  std::vector<NodeId> get_editable(
    const Document& document, const std::vector<NodeId>& nodes);
}

#endif

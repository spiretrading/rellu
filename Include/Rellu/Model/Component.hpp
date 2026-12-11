#ifndef RELLU_MODEL_COMPONENT_HPP
#define RELLU_MODEL_COMPONENT_HPP
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "Rellu/Geometry/Equality.hpp"
#include "Rellu/Geometry/Size.hpp"
#include "Rellu/Model/Layout.hpp"
#include "Rellu/Model/NodeId.hpp"

namespace Rellu {

  /** The place of an asset among the members of a group of assets. */
  struct AssetPlacement {

    /**
     * The id of the group, or of the section holding the asset outside
     * any group, such as groupColors.
     */
    std::string m_group;

    /** The key ordering the asset among the group's members. */
    std::string m_order;

    bool operator ==(const AssetPlacement&) const = default;
  };

  /** Records how a component instance or state differs from its master. */
  struct Overrides {

    /** The nodes present here but not in the master. */
    std::vector<NodeId> m_added;

    /** The master nodes absent here. */
    std::vector<NodeId> m_removed;

    /** The reordered nodes, each mapped to the node now preceding it. */
    std::map<NodeId, NodeId> m_reordered;

    /** The names of the overridden properties, by node id. */
    std::map<NodeId, std::vector<std::string>> m_properties;

    /**
     * The group recording each added, removed or reordered node, by the
     * node's id, for the nodes Adobe XD records on a group within the
     * instance or state rather than on its root.
     */
    std::map<NodeId, NodeId> m_owners;

    bool operator ==(const Overrides&) const = default;
  };

  /** A named variation of a component. */
  struct ComponentState {

    /** The state's identifier. */
    StateId m_id;

    /** The state's name. */
    std::string m_name;

    /** The root of the group subtree drawn in this state. */
    NodeId m_tree;

    /** Maps each node of the tree to the master node it mirrors. */
    std::map<NodeId, NodeId> m_sync_map;

    /** How the state differs from the master. */
    Overrides m_overrides;

    /** The size of the state's content. */
    Size m_size = Size(0, 0);

    /**
     * How far the content reaches past the edges of the size the state is
     * laid out at.
     */
    Margins m_overflow;

    bool operator ==(const ComponentState&) const = default;
  };

  /** Describes where a component linked from another document comes from. */
  struct ComponentLink {

    /** The reference to the linked element in its source. */
    std::string m_reference;

    /** The name of the source document or library. */
    std::string m_source_name;

    /** The modification time of the linked element, in milliseconds. */
    double m_last_modified = 0;

    bool operator ==(const ComponentLink& link) const;
  };

  /** A reusable master design with states. */
  struct Component {

    /** The component's identifier. */
    ComponentId m_id;

    /** The component's name. */
    std::string m_name;

    /** The root of the master group subtree. */
    NodeId m_master;

    /** The states other than the master. */
    std::vector<ComponentState> m_states;

    /** The state the master itself represents. */
    StateId m_default_state;

    /** The size of the master's content. */
    Size m_size = Size(0, 0);

    /** The source of a linked component, if it is linked. */
    std::optional<ComponentLink> m_link;

    /**
     * The places of the component among the groups of assets, the
     * component's library element being identified by its master's id.
     */
    std::vector<AssetPlacement> m_placements;

    bool operator ==(const Component&) const = default;
  };

  inline bool ComponentLink::operator ==(const ComponentLink& link) const {
    return m_reference == link.m_reference &&
      m_source_name == link.m_source_name &&
      equals(m_last_modified, link.m_last_modified);
  }
}

#endif

#ifndef RELLU_COMMANDS_COMPONENTS_HPP
#define RELLU_COMMANDS_COMPONENTS_HPP
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/Command.hpp"
#include "Rellu/Geometry/Matrix.hpp"
#include "Rellu/Model/ChangeSet.hpp"
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/Group.hpp"
#include "Rellu/Model/Node.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/Transaction.hpp"

namespace Rellu {
  struct ComponentTrees;

  /**
   * Returns the component instance role of a node.
   * @param node The node.
   * @return The role, or <code>nullptr</code> if the node is not a component
   *         instance.
   */
  const ComponentInstance* get_instance_role(const Node& node);

  /**
   * Finds the component instance a node belongs to.
   * @param document The document holding the node.
   * @param id The node's id.
   * @return The nearest of the node and its ancestors that is a component
   *         instance, or nil if there is none.
   */
  NodeId find_instance(const Document& document, const NodeId& id);

  /**
   * Finds the node a node within a component instance mirrors.
   * @param document The document holding the node.
   * @param id The node's id.
   * @return The mirrored node, or nil if the node is not within a component
   *         instance other than a main component or mirrors no node.
   */
  NodeId find_mirrored_node(const Document& document, const NodeId& id);

  /**
   * Finds the nodes that nodes within a component instance mirror, including
   * those within the instances nested in it.
   * @param document The document holding the nodes.
   * @param instance The component instance's id.
   * @param ids The ids of nodes within the instance.
   * @return The mirrored nodes by the ids of the nodes mirroring them.
   */
  std::unordered_map<NodeId, NodeId> find_sources(const Document& document,
    const NodeId& instance, const std::vector<NodeId>& ids);

  /**
   * Finds the nodes that nodes within many component instances mirror, for as
   * long as no component is added or removed and no state is added to or
   * removed from one.
   */
  class SourceFinder {
    public:

      /**
       * Constructs a SourceFinder.
       * @param document The document holding the nodes.
       */
      explicit SourceFinder(const Document& document);

      /**
       * Finds the nodes that nodes within a component instance mirror, as
       * find_sources does.
       * @param instance The component instance's id.
       * @param ids The ids of nodes within the instance.
       * @return The mirrored nodes by the ids of the nodes mirroring them.
       */
      std::unordered_map<NodeId, NodeId> find(
        const NodeId& instance, const std::vector<NodeId>& ids) const;

    private:
      const Document* m_document;
      std::shared_ptr<const ComponentTrees> m_trees;
  };

  /**
   * Gives the component instances of a document read from a file the layers
   * and sync maps XD gives them, if any differ from those XD writes, without
   * the layers referring to missing ones.
   * @param document The document to repair.
   * @param transaction The transaction to repair the document within.
   * @return <code>true</code> iff the document needed repair.
   */
  bool repair_components(const Document& document, Transaction& transaction);

  /**
   * Finds the properties of nodes within a component instance that the
   * instance, or an instance it is nested in, overrides.
   * @param document The document holding the nodes.
   * @param instance The component instance's id.
   * @param ids The ids of nodes within the instance.
   * @return The names of the overridden properties by the nodes' ids.
   */
  std::unordered_map<NodeId, std::vector<std::string>> find_overridden(
    const Document& document, const NodeId& instance,
    const std::vector<NodeId>& ids);

  /**
   * Tests whether a property of a node within a component instance is
   * recorded as overridden.
   * @param document The document holding the node.
   * @param id The node's id.
   * @param name The property, as Adobe XD names overridden properties.
   */
  bool is_property_overridden(
    const Document& document, const NodeId& id, std::string_view name);

  /**
   * Records or clears a property of a node within a component instance as
   * overridden, leaving nodes outside instances unchanged.
   * @param document The document holding the node.
   * @param transaction The open transaction on the <i>document</i>.
   * @param id The node's id.
   * @param name The property, as Adobe XD names overridden properties.
   * @param is_overridden Whether the property is recorded as overridden.
   * @return <code>true</code> iff the record changed.
   */
  bool set_property_overridden(const Document& document,
    Transaction& transaction, const NodeId& id, std::string_view name,
    bool is_overridden);

  /**
   * Finds the instances of a component, its main component among them.
   * @param document The document holding the component.
   * @param component The component's id.
   * @return The instances on the canvas, in component trees and nested in
   *         other instances, in no particular order.
   */
  std::vector<NodeId> find_instances(
    const Document& document, const ComponentId& component);

  /**
   * Finds a component's main component.
   * @param document The document holding the component.
   * @param component The component's id.
   * @return The instance marked as the main component, or nil if there is
   *         none.
   */
  NodeId find_main_component(
    const Document& document, const ComponentId& component);

  /**
   * Returns the root of the tree a component instance mirrors: the master,
   * or the tree of its active state.
   * @param document The document holding the instance.
   * @param instance The instance role.
   * @return The tree's root, or nil if the component is unknown.
   */
  NodeId get_source_tree(
    const Document& document, const ComponentInstance& instance);

  /**
   * Tests whether a component is linked from another document or library.
   * @param document The document holding the component.
   * @param component The component's id.
   */
  bool is_linked(const Document& document, const ComponentId& component);

  /**
   * Lists the properties in which a node differs from the node it mirrors,
   * under the names Adobe XD records for overridden properties.
   * @param document The document holding both nodes.
   * @param node The node, such as a node of a component instance.
   * @param source The node it mirrors, such as a node of the master.
   * @return The names of the properties that differ.
   */
  std::vector<std::string> find_differences(
    const Document& document, const NodeId& node, const NodeId& source);

  /**
   * Copies the named properties of one node onto another.
   * @param node The node to change.
   * @param source The node whose properties are copied.
   * @param names The properties, as Adobe XD names overridden properties.
   * @return <code>true</code> iff the <i>node</i> changed.
   */
  bool copy_properties(
    Node& node, const Node& source, const std::vector<std::string>& names);

  /**
   * Copies the properties of one node onto another except the named ones.
   * @param node The node to change.
   * @param source The node whose properties are copied.
   * @param is_root Whether the node is the root of a component instance,
   *        whose name and transform are its own.
   * @param names The properties kept, as Adobe XD names overridden
   *        properties.
   * @return <code>true</code> iff the <i>node</i> changed.
   */
  bool update_properties(Node& node, const Node& source, bool is_root,
    const std::vector<std::string>& names);

  /**
   * Copies a node and its descendants with new ids into a parent.
   * @param document The document holding the node.
   * @param transaction The open transaction on the <i>document</i>.
   * @param id The node's id.
   * @param parent The parent of the copy, or nil for the canvas.
   * @param index The copy's position among the parent's children.
   * @param mapping The map to which each copied id is added with the id of
   *        its copy.
   * @return The id of the copy.
   */
  NodeId clone_subtree(const Document& document, Transaction& transaction,
    const NodeId& id, const NodeId& parent, std::size_t index,
    std::unordered_map<NodeId, NodeId>& mapping);

  /**
   * Copies a node and its descendants with new ids as the root of an
   * unused tree, such as a component state's tree.
   * @param document The document holding the node.
   * @param transaction The open transaction on the <i>document</i>.
   * @param id The node's id.
   * @param mapping The map to which each copied id is added with the id of
   *        its copy.
   * @return The id of the copy.
   */
  NodeId clone_tree(const Document& document, Transaction& transaction,
    const NodeId& id, std::unordered_map<NodeId, NodeId>& mapping);

  /**
   * Replaces a reference inside a component instance with an editable copy
   * of what it renders, keeping its id.
   * @param document The document holding the reference.
   * @param transaction The open transaction on the <i>document</i>.
   * @param id The reference's id.
   * @return The ids of the children added to the copy.
   */
  std::vector<NodeId> materialize_reference(
    const Document& document, Transaction& transaction, const NodeId& id);

  /**
   * Replaces the references inside component instances among nodes and their
   * descendants with editable copies.
   * @param document The document holding the nodes.
   * @param transaction The open transaction on the <i>document</i>.
   * @param nodes The roots of the subtrees.
   */
  void materialize_references(const Document& document,
    Transaction& transaction, const std::vector<NodeId>& nodes);

  /**
   * Replaces the references among a layer of a component instance and its
   * descendants with layers of the instance's own, keeping those of the
   * instances it holds.
   * @param document The document holding the layer.
   * @param transaction The open transaction on the <i>document</i>.
   * @param id The layer's id.
   */
  void detach_layer(
    const Document& document, Transaction& transaction, const NodeId& id);

  /**
   * Copies the layers within a boolean group for its use as a mask.
   * @param document The document holding the boolean group.
   * @param id The boolean group's id.
   * @return The layers, keeping the ids of those the boolean group holds
   *         itself.
   */
  MaskLayers copy_mask_layers(const Document& document, const NodeId& id);

  /**
   * Returns the node a node renders, which for a reference is its source.
   * @param document The document holding the node.
   * @param id The node's id.
   * @return The node, or <code>nullptr</code> if the node is unknown or is a
   *         reference that does not resolve.
   */
  const Node* find_rendered_node(const Document& document, const NodeId& id);

  /**
   * Returns the layers at a layer's place in the other cells of the repeat
   * grids holding it outside of any component instance inside a cell.
   * @param document The document holding the layer.
   * @param id The layer's id.
   * @return The layers, without the layer itself.
   */
  std::vector<NodeId> find_cell_counterparts(
    const Document& document, const NodeId& id);

  /**
   * Returns the components whose mains hold or are layers that changed.
   * @param document The document changed.
   * @param changes The changes.
   * @return The components, empty if the changes are in no main.
   */
  std::unordered_set<ComponentId> find_edited_components(
    const Document& document, const ChangeSet& changes);

  /**
   * Returns the header a node renders with, which for a reference is its
   * source's.
   * @param document The document holding the node.
   * @param id The node's id.
   * @return The header, or <code>nullptr</code> if the node is unknown or
   *         is a reference that does not resolve.
   */
  const NodeHeader* find_rendered_header(
    const Document& document, const NodeId& id);

  /**
   * Edits a node's header as it renders. A reference inside a component
   * instance that the edit changes is first replaced with an editable copy,
   * which Adobe XD writes in full, while its children remain references.
   * @param document The document holding the node.
   * @param transaction The open transaction on the <i>document</i>.
   * @param id The node's id.
   * @param edit The function editing the header, given the node as it
   *        renders and the header to edit.
   * @return <code>true</code> iff the header changed.
   */
  bool edit_rendered_header(const Document& document, Transaction& transaction,
    const NodeId& id,
    const std::function<void (const Node&, NodeHeader&)>& edit);

  /**
   * Tests whether a node is a reference inside a component instance that
   * renders text.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  bool is_text_reference(const Document& document, const NodeId& id);

  /**
   * Prepares a command to edit the references inside component instances
   * among its targets, by making them editable copies in the same step.
   * @param document The document the command applies to.
   * @param targets The nodes the command edits.
   * @param command The command.
   * @return The command to apply in its place.
   */
  std::unique_ptr<Command> make_instance_edit(const Document& document,
    const std::vector<NodeId>& targets, std::unique_ptr<Command> command);

  /**
   * Returns the command a command prepared by make_instance_edit applies.
   * @param command The command, or <code>nullptr</code>.
   * @return The command applied after materialization, the <i>command</i>
   *         itself if it was not prepared.
   */
  const Command* get_edited_command(const Command* command);

  /**
   * Inserts an instance of a component referring to the master's children.
   * @param document The document holding the component.
   * @param transaction The open transaction on the <i>document</i>.
   * @param component The component's id.
   * @param parent The parent, or nil for the canvas.
   * @param index The position among the parent's children.
   * @param transform The instance's transform.
   * @param measurer The function measuring text, which sizes the instance.
   * @return The instance's id.
   */
  NodeId insert_instance(const Document& document, Transaction& transaction,
    const ComponentId& component, const NodeId& parent, std::size_t index,
    const Matrix& transform,
    const TextMeasurer& measurer = estimate_text_bounds);

  /**
   * Returns whether a node, one of its descendants or a state tree of the
   * component instances among them refers to a node that is missing.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  bool has_dangling_reference(const Document& document, const NodeId& id);

  /**
   * Returns the nodes whose contents stay as copied when nodes are copied
   * within their document, as Adobe XD leaves the inside of a copy.
   * @param document The document holding the copies.
   * @param copies The copies.
   * @return The copies and the state trees of the component instances among
   *         them and their descendants, or none if a copy refers to a missing
   *         node.
   */
  std::vector<NodeId> find_kept_interiors(
    const Document& document, const std::vector<NodeId>& copies);

  /**
   * Returns the name Adobe XD gives a new instance of a component: the
   * name of a main component named by the user, otherwise the component's
   * name followed by an en dash and one more than the largest such number
   * of its instances named by default.
   * @param document The document holding the component.
   * @param component The component's id.
   */
  std::string make_instance_name(
    const Document& document, const ComponentId& component);

  /**
   * Returns the id Adobe XD's files give a node's copy of an interaction it
   * inherits, such as a component instance's copy of an interaction of its
   * master's root.
   * @param source The inherited interaction's id.
   * @param owner The inheriting node's id.
   */
  InteractionId derive_inherited_id(
    const InteractionId& source, const NodeId& owner);

  /**
   * Propagates the changes of the most recent revision through components
   * as Adobe XD does, as part of that revision: edits of a main component
   * reach the component and its instances' properties that are not
   * overridden, edits of other instances become overrides, and every
   * instance inherits the interactions of the root of the tree it mirrors,
   * those of a main component's root belonging to the component.
   * @param document The document changed.
   * @param changes The changes the most recent revision made, to which the
   *        changes made here are appended.
   * @param measurer The function measuring text.
   * @param unedited The main components that lost layers without being
   *        edited, whose components keep those layers.
   * @param recloned The layers of instances cloned again from a main's
   *        layers that arrived in another parent, to which they are added.
   * @param reshaped Set to the items taking another size from a main in the
   *        stacks of instances holding other items or another order.
   * @return <code>true</code> iff anything changed.
   */
  bool refresh_components(Document& document, ChangeSet& changes,
    const TextMeasurer& measurer, const std::unordered_set<NodeId>& unedited,
    std::unordered_set<NodeId>& recloned,
    std::unordered_set<NodeId>& reshaped);

  /**
   * Propagates the changes laying out the repeat grids and stacks of
   * components and their instances made to the layers they hold, as part of
   * the most recent revision.
   * @param document The document changed.
   * @param changes The changes the layout made, to which the changes made
   *        here are appended.
   * @param measurer The function measuring text.
   * @param edited The layers the edit set, whose padded groups within
   *        component instances keep the padding the layout gave them as
   *        their own.
   * @param stacks The stacks laid out from their own items, whose items keep
   *        the places the layout gave them.
   * @param padded The padded groups of instances holding layers of their own
   *        whose sources the layout changed are added to this set.
   * @param fitted Set to the padded groups of instances and states holding
   *        a background of their own whose source the layout changed, and to
   *        their stacks holding items of their own or items that can't take
   *        the places the layout gave their sources.
   * @return <code>true</code> iff anything changed.
   */
  bool refresh_component_layouts(Document& document, ChangeSet& changes,
    const TextMeasurer& measurer, const std::unordered_set<NodeId>& edited,
    const std::unordered_set<NodeId>& stacks,
    std::unordered_set<NodeId>& padded, std::unordered_set<NodeId>& fitted);

  /**
   * Records which layers of their mains the layers a layout added to component
   * instances follow, as part of the most recent revision.
   * @param document The document changed.
   * @param changes The changes the layout made, to which the changes made
   *        here are appended.
   * @return <code>true</code> iff anything changed.
   */
  bool refresh_sync_maps(Document& document, ChangeSet& changes);

  /**
   * Lays out the component instances and states of a size other than the one
   * of the tree they mirror whose layout the most recent revision changed,
   * as part of that revision, as Adobe XD does: their layers take the places
   * those of the tree would take were it resized to theirs.
   * @param document The document changed.
   * @param changes The changes the most recent revision made, to which the
   *        changes made here are appended.
   * @param measurer The function measuring text.
   * @param edited The layers the edit set, of which the backgrounds of
   *        padded groups leave the copies to fit theirs to their content.
   * @param is_merged Whether the most recent revision combines several
   *        edits, of which the changes are those of the last.
   * @return <code>true</code> iff anything changed.
   */
  bool refresh_resized_instances(Document& document, ChangeSet& changes,
    const TextMeasurer& measurer, const std::unordered_set<NodeId>& edited,
    bool is_merged);

  /**
   * Gives the shapes of the masks that the most recent revision added or
   * copied ids of their own, as part of that revision, as Adobe XD gives
   * every layer of a document its own id.
   * @param document The document changed.
   * @param changes The changes the most recent revision made.
   * @return <code>true</code> iff an id changed.
   */
  bool refresh_mask_ids(Document& document, const ChangeSet& changes);

  /**
   * Updates the sizes Adobe XD records for the masters and component
   * instances containing the nodes the most recent revision changed, and
   * drops the property overrides those instances and the components'
   * states keep of layers no longer present, as part of that revision.
   * @param document The document changed.
   * @param changes The changes the most recent revision made.
   * @param measurer The function measuring text, called by one thread at a
   *        time.
   * @return <code>true</code> iff a size or override changed.
   */
  bool refresh_component_sizes(Document& document, const ChangeSet& changes,
    const TextMeasurer& measurer);
}

#endif

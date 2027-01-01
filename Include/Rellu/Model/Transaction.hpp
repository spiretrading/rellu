#ifndef RELLU_MODEL_TRANSACTION_HPP
#define RELLU_MODEL_TRANSACTION_HPP
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "Rellu/Model/Component.hpp"
#include "Rellu/Model/Document.hpp"
#include "Rellu/Model/Node.hpp"
#include "Rellu/Model/NodeHeader.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Model/Prototype.hpp"
#include "Rellu/Model/Resources.hpp"

namespace Rellu {

  /** The ways a Transaction's changes may be committed. */
  enum class TransactionPurpose {

    /** By commit, amend or commit_unrecorded. */
    ANY,

    /** By amend alone. */
    AMEND
  };

  /**
   * A group of changes to a Document that is committed as a whole. Changes
   * apply to the document as they are made, so the transaction's owner reads
   * them back through the document, but they are published to observers and
   * recorded for undo only on commit or amend. A transaction destroyed
   * without being committed reverts every change it made. Only one
   * transaction may be open on a document at a time.
   *
   * An operation that fails validation throws std::invalid_argument and
   * leaves the document unchanged; an operation on a transaction that is no
   * longer open throws std::logic_error.
   *
   * A header inserted or replaced without a 3D transform has its rotation
   * fit to its transform with fit_rotation, as Adobe XD keeps a node's
   * rotation when its transform is set. One with a 3D transform has the
   * entries of it that its transform gives set to the transform's.
   */
  class Transaction {
    public:

      /**
       * Opens a transaction, throwing std::logic_error if the document
       * already has one open.
       * @param document The document to change.
       * @param purpose The ways the changes may be committed.
       */
      explicit Transaction(Document& document,
        TransactionPurpose purpose = TransactionPurpose::ANY);

      /** Reverts every change if the transaction was not committed. */
      ~Transaction();

      /**
       * Inserts a node.
       * @param parent The parent's id, or nil to insert onto the canvas.
       * @param index The position among the parent's children.
       * @param header The node's header, whose id is generated if nil.
       * @param payload The node's payload.
       * @return The node's id.
       */
      NodeId insert(const NodeId& parent, std::size_t index, NodeHeader header,
        Payload payload);

      /**
       * Inserts a node as the topmost child of a parent.
       * @param parent The parent's id, or nil to insert onto the canvas.
       * @param header The node's header, whose id is generated if nil.
       * @param payload The node's payload.
       * @return The node's id.
       */
      NodeId append(const NodeId& parent, NodeHeader header, Payload payload);

      /**
       * Inserts a node without a parent that is not on the canvas, to serve
       * as the root of a component's master or state tree.
       * @param header The node's header, whose id is generated if nil.
       * @param payload The node's payload.
       * @return The node's id.
       */
      NodeId insert_root(NodeHeader header, Payload payload);

      /**
       * Removes a node and its descendants, along with the interactions
       * they own, any flow starting on them and the state trees of the
       * component instances among them.
       * @param id The node's id.
       */
      void remove(const NodeId& id);

      /**
       * Reparents or reorders a node.
       * @param id The node's id.
       * @param parent The new parent's id, or nil for the canvas.
       * @param index The position among the new parent's children once the
       *        node has left its current position.
       */
      void move(const NodeId& id, const NodeId& parent, std::size_t index);

      /**
       * Replaces the header of the node with the header's id.
       * @param header The new header.
       */
      void replace_header(NodeHeader header);

      /**
       * Replaces a node's payload with one of the same kind, or text with a
       * shape. When the new payload keeps a text node's stored layout, the
       * layout is discarded if the content, frame, paragraph style or the
       * fonts, spacing, case or script of the character styles change, and
       * the color it stores for a span is dropped if the span's color
       * changes.
       * @param id The node's id.
       * @param payload The new payload.
       */
      void replace_payload(const NodeId& id, Payload payload);

      /**
       * Edits the role that a group plays as an instance of a component.
       * Throws std::invalid_argument if the node isn't an instance.
       * @param id The instance's id.
       * @param edit The function changing the role.
       */
      void edit_instance(const NodeId& id,
        const std::function<void (ComponentInstance&)>& edit);

      /**
       * Replaces a node's header and payload, whose kind may differ from the
       * node's. The node keeps its position, its children and the interactions
       * it owns.
       * @param header The new header, with the id of the node to replace.
       * @param payload The new payload.
       */
      void replace_node(NodeHeader header, Payload payload);

      /**
       * Adds a component whose master and state trees are unused roots.
       * @param component The component, whose id is generated if nil.
       * @return The component's id.
       */
      ComponentId add_component(Component component);

      /**
       * Replaces the component with the same id.
       * @param component The new component.
       */
      void replace_component(Component component);

      /**
       * Edits a component in place, leaving its trees, its states' ids and
       * their number unchanged. Throws std::invalid_argument if there is no
       * such component.
       * @param id The component's id.
       * @param edit The function changing the component.
       */
      void edit_component(const ComponentId& id,
        const std::function<void (Component&)>& edit);

      /**
       * Removes a component along with its master and state trees.
       * @param id The component's id.
       */
      void remove_component(const ComponentId& id);

      /**
       * Adds an image.
       * @param image The image, whose id is generated if nil.
       * @return The image's id.
       */
      ImageId add_image(ImageResource image);

      /**
       * Removes an image.
       * @param id The image's id.
       */
      void remove_image(const ImageId& id);

      /**
       * Appends a color swatch.
       * @param swatch The swatch, whose id is generated if nil.
       * @return The swatch's id.
       */
      SwatchId add_swatch(ColorSwatch swatch);

      /**
       * Replaces the color swatch with the same id.
       * @param swatch The new swatch.
       */
      void replace_swatch(ColorSwatch swatch);

      /**
       * Removes a color swatch.
       * @param id The swatch's id.
       */
      void remove_swatch(const SwatchId& id);

      /**
       * Appends a character style.
       * @param style The style, whose id is generated if nil.
       * @return The style's id.
       */
      CharacterStyleId add_character_style(CharacterStyle style);

      /**
       * Replaces the character style with the same id.
       * @param style The new style.
       */
      void replace_character_style(CharacterStyle style);

      /**
       * Removes a character style.
       * @param id The style's id.
       */
      void remove_character_style(const CharacterStyleId& id);

      /**
       * Replaces the groups of assets.
       * @param groups The groups in library order.
       */
      void set_asset_groups(std::vector<AssetGroup> groups);

      /**
       * Replaces the grids given to artboards. The change is kept but, as
       * in Adobe XD, not recorded for undo on its own.
       * @param defaults The grids.
       */
      void set_grid_defaults(GridDefaults defaults);

      /**
       * Replaces the color profile the document's colors are managed with.
       * @param profile The profile.
       */
      void set_color_profile(ColorProfile profile);

      /**
       * Replaces the colors listed by the color picker.
       * @param swatches The colors in stored order.
       */
      void set_picker_swatches(std::vector<Color> swatches);

      /**
       * Appends an interaction owned by an existing node.
       * @param interaction The interaction, whose id is generated if nil.
       * @return The interaction's id.
       */
      InteractionId add_interaction(Interaction interaction);

      /**
       * Replaces the interaction with the same id.
       * @param interaction The new interaction.
       */
      void replace_interaction(Interaction interaction);

      /**
       * Removes an interaction.
       * @param id The interaction's id.
       */
      void remove_interaction(const InteractionId& id);

      /**
       * Returns the interactions of a set of nodes in stored order.
       * @param owners The ids of the nodes owning the interactions.
       */
      std::vector<Interaction> find_interactions(
        const std::unordered_set<NodeId>& owners);

      /**
       * Removes the interactions of a set of nodes.
       * @param owners The ids of the nodes owning the interactions.
       * @return The removed interactions in stored order.
       */
      std::vector<Interaction> take_interactions(
        const std::unordered_set<NodeId>& owners);

      /**
       * Sets the artboard the prototype starts on.
       * @param artboard The artboard's id, or nil to unset it.
       */
      void set_home_artboard(const NodeId& artboard);

      /**
       * Replaces the prototype's flows.
       * @param flows The flows, each starting on an artboard.
       */
      void set_flows(std::vector<Flow> flows);

      /**
       * Commits the changes as a new revision, recording them for undo and
       * publishing them to the document's observers if there are any.
       * Throws std::logic_error if the transaction may only amend.
       * @return <code>true</code> iff there were changes to record.
       */
      bool commit();

      /**
       * Commits the changes into the most recent revision, so that a single
       * undo reverts both, and publishes them to the document's observers if
       * there are any. The amended revision is discarded if it is left
       * without any change, and the changes are committed as a new revision
       * if there is no revision to amend.
       * @return <code>true</code> iff a revision holding the changes remains.
       */
      bool amend();

      /**
       * Commits the changes without recording them for undo, publishing
       * them to the document's observers if there are any. Throws
       * std::logic_error, leaving the transaction open, if the transaction
       * may only amend or if the changes insert, remove or move a node.
       * @return <code>true</code> iff there were changes to publish.
       */
      bool commit_unrecorded();

      /**
       * Returns the records of the nodes the transaction modified, as they
       * were before it, each paired with its node's id, a null record
       * standing for a node the transaction inserted.
       */
      const std::vector<std::pair<NodeId, std::shared_ptr<const Node>>>&
        get_original_records() const;

    private:
      struct InteractionIndex {
        std::unordered_map<InteractionId, std::size_t> m_ids;
        std::unordered_map<NodeId, std::size_t> m_owners;

        void add(const Interaction& interaction);
        void remove(const Interaction& interaction);
        std::size_t count(const std::unordered_set<NodeId>& owners) const;
      };
      Document* m_document;
      Document::Revision m_revision;
      std::uint64_t m_mark;
      std::vector<NodeId> m_removed;
      std::unordered_set<NodeId> m_removed_index;
      std::size_t m_indexed_count;
      std::vector<NodeId> m_moved;
      std::unordered_set<NodeId> m_touched_components;
      std::unordered_set<NodeId> m_touched_images;
      std::optional<InteractionIndex> m_interaction_index;
      int m_interaction_lookups;
      TransactionPurpose m_purpose;
      bool m_is_open;

      Transaction(const Transaction&) = delete;
      Transaction& operator =(const Transaction&) = delete;
      void check_open() const;
      void check_purpose() const;
      bool record();
      NodeId add(const NodeId& parent, std::size_t index, NodeHeader header,
        Payload payload);
      std::size_t find_slot(const NodeId& id) const;
      void touch(std::size_t slot);
      void touch_insertion(const NodeId& id, std::size_t slot);
      void touch_canvas();
      void touch_component(const ComponentId& id);
      void touch_image(const ImageId& id);
      void touch_swatches();
      void touch_character_styles();
      void touch_interactions();
      void touch_flows();
      std::vector<NodeId>& edit_children(const NodeId& parent);
      std::vector<NodeId>& edit_children(
        const NodeId& parent, std::size_t slot);
      bool is_used_tree(const NodeId& root, const ComponentId& owner) const;
      void validate_component(
        const Component& component, const ComponentId& owner) const;
      InteractionIndex* find_interaction_index();
      bool contains_interaction(const InteractionId& id);
      void remove_interactions(const std::unordered_set<NodeId>& owners);
      void remove_subtree(const NodeId& id);
      void remove_dangling_interactions();
      void finish();
  };

  /**
   * Returns what differs between two versions of a node.
   * @param previous The earlier version.
   * @param current The later version.
   */
  ChangeMask find_changes(const Node& previous, const Node& current);
}

#endif

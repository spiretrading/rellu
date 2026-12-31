#ifndef RELLU_MODEL_MASK_LAYERS_HPP
#define RELLU_MODEL_MASK_LAYERS_HPP
#include <memory>
#include <unordered_map>
#include <vector>
#include "Rellu/Model/NodeId.hpp"

namespace Rellu {
  struct Node;

  /** The layers within a boolean group that is used as a mask. */
  class MaskLayers {
    public:

      /** Constructs a MaskLayers without layers. */
      MaskLayers() = default;

      /**
       * Constructs a MaskLayers.
       * @param nodes The layers, each after its parent, where the layers
       *        directly within the boolean group have no parent.
       */
      explicit MaskLayers(std::vector<Node> nodes);

      /** Tests whether there are no layers. */
      bool is_empty() const;

      /** Returns the layers, each after its parent. */
      const std::vector<Node>& get_nodes() const;

      bool operator ==(const MaskLayers& layers) const;

    private:
      std::shared_ptr<const std::vector<Node>> m_nodes;
  };

  /**
   * Returns the ids of the layers of a mask and of the masks within them.
   * @param layers The layers.
   */
  std::vector<NodeId> get_ids(const MaskLayers& layers);

  /**
   * Gives the layers of a mask other ids.
   * @param layers The layers.
   * @param mapping The new id of each layer to change, to which the new ids
   *        generated for the layers it lacks are added.
   * @return The layers with their new ids.
   */
  MaskLayers renew_ids(const MaskLayers& layers,
    std::unordered_map<NodeId, NodeId>& mapping);
}

#endif

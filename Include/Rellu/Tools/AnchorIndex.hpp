#ifndef RELLU_TOOLS_ANCHOR_INDEX_HPP
#define RELLU_TOOLS_ANCHOR_INDEX_HPP
#include <compare>
#include <cstddef>

namespace Rellu {

  /** Identifies an anchor of a path by its contour and its place in it. */
  struct AnchorIndex {

    /** The index of the contour. */
    std::size_t m_contour;

    /** The index of the anchor in the contour. */
    std::size_t m_anchor;

    auto operator <=>(const AnchorIndex&) const = default;
  };
}

#endif

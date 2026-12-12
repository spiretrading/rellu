#ifndef RELLU_IO_DISCARD_HOLD_HPP
#define RELLU_IO_DISCARD_HOLD_HPP
#include <cstdint>

namespace Rellu {

  /**
   * Holds back freeing the memory that reading a document leaves behind
   * until it is released, so that freeing it does not slow the work that
   * follows the reading.
   */
  class DiscardHold {
    public:

      /** Releases every DiscardHold. */
      static void release_all();

      /** Constructs a DiscardHold that holds until it is released. */
      DiscardHold();

      /** Releases the hold. */
      ~DiscardHold();

      /** Releases the hold, if it still holds. */
      void release();

    private:
      std::uint64_t m_epoch;
      bool m_is_held;

      DiscardHold(const DiscardHold&) = delete;
      DiscardHold& operator =(const DiscardHold&) = delete;
  };
}

#endif

#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>

// Persistence has a namespace-commit boundary at renameat(). Before that boundary, failure leaves
// the destination entry unchanged by this operation. After it, the new, already file-synchronized
// index is visible even if synchronizing the directory fails.
enum class IndexSaveState : std::uint8_t {
    // renameat() was not invoked. Handled failures attempt identity-checked temporary cleanup.
    not_committed,
    // renameat() returned an error, which can be ambiguous on remote/network filesystems.
    commit_unknown,
    // renameat() succeeded, but a post-commit close or durability operation did not complete.
    committed_not_durable,
    // The file, atomic namespace replacement, and parent directory were all synchronized.
    committed_and_durable,
};

class IndexSaveError : public std::runtime_error {
  public:
    IndexSaveError(const std::string& message, IndexSaveState state)
        : std::runtime_error(message), state_(state) {}
    IndexSaveError(const IndexSaveError&) noexcept = default;

    [[nodiscard]] IndexSaveState state() const noexcept {
        return state_;
    }

  private:
    IndexSaveState state_;
};

static_assert(std::is_nothrow_copy_constructible_v<IndexSaveError>);

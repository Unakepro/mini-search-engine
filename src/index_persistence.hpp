#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>

// Before renameat(), the old index is unchanged. Afterwards, the new index may already be visible.
enum class IndexSaveState : std::uint8_t {
    // renameat() was not called.
    not_committed,
    // A failed rename can be ambiguous on network filesystems.
    commit_unknown,
    // The new index is visible, but syncing did not finish.
    committed_not_durable,
    // The file and its directory were synchronized.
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

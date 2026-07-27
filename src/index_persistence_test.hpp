#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

enum class IndexSaveCheckpoint : std::uint8_t {
    temporary_file_created,
    before_file_sync,
    before_rename,
    after_rename,
    before_directory_sync,
};

enum class IndexSaveOperation : std::uint8_t {
    synchronize_file,
    rename_commit,
    allocation_after_rename,
    close_temporary,
    synchronize_directory,
};

// Deterministic fault and race controls used only by persistence tests. Production callers use
// SearchEngine::save(), which never supplies these hooks.
struct IndexPersistenceTestHooks {
    std::vector<std::string> temporary_name_candidates;
    std::optional<IndexSaveCheckpoint> fail_at;
    std::optional<IndexSaveOperation> fail_operation;
    std::function<void(IndexSaveCheckpoint, const std::filesystem::path&, std::string_view)>
        checkpoint;
};

enum class IndexLoadCheckpoint : std::uint8_t {
    file_opened,
};

struct IndexLoadTestHooks {
    std::function<void(IndexLoadCheckpoint, const std::filesystem::path&)> checkpoint;
};

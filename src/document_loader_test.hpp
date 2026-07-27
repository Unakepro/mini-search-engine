#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>

enum class DocumentLoadCheckpoint : std::uint8_t {
    file_opened,
};

struct DocumentLoadTestHooks {
    std::function<void(DocumentLoadCheckpoint, const std::filesystem::path&)> checkpoint;
};

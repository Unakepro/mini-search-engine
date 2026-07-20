#pragma once

#include <cstddef>
#include <string>


using DocumentId = std::size_t;

struct Document {
    std::string path;
    std::string title;
    std::string body;
};
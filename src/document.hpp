#pragma once

#include <cstddef>
#include <string>


struct Document {
    std::size_t id;
    std::string path;
    std::string title;
    std::string body;
};
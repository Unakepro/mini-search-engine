#pragma once

#include "document.hpp"

#include <string>
#include <vector>

std::vector<Document> load_documents(const std::string& docs_dir);
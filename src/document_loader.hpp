#pragma once

#include "document.hpp"
#include "resource_limits.hpp"

#include <string>
#include <vector>

struct DocumentLoadTestHooks;

std::vector<Document> load_documents(const std::string& docs_dir,
                                     const ResourceLimits& limits = default_resource_limits);
std::vector<Document> load_documents_for_testing(const std::string& docs_dir,
                                                 const ResourceLimits& limits,
                                                 const DocumentLoadTestHooks& test_hooks);

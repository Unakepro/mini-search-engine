#include "resource_limits.hpp"

#include <limits>
#include <stdexcept>
#include <string>

namespace {
[[noreturn]] void throw_resource_overflow(std::string_view counter_name) {
    throw std::runtime_error("Resource accounting overflow: " + std::string(counter_name) +
                             " (observed value exceeds " +
                             std::to_string(std::numeric_limits<std::uint64_t>::max()) + ")");
}

[[noreturn]] void throw_resource_counter_overflow(std::string_view limit_name,
                                                  std::uint64_t limit) {
    throw std::runtime_error("Resource limit exceeded: " + std::string(limit_name) +
                             " (observed > " +
                             std::to_string(std::numeric_limits<std::uint64_t>::max()) +
                             ", limit " + std::to_string(limit) + "; aggregate overflow)");
}
} // namespace

void enforce_resource_limit(std::string_view limit_name, std::uint64_t observed,
                            std::uint64_t limit) {
    if (observed > limit) {
        throw std::runtime_error("Resource limit exceeded: " + std::string(limit_name) +
                                 " (observed " + std::to_string(observed) + ", limit " +
                                 std::to_string(limit) + ")");
    }
}

std::uint64_t checked_resource_sum(std::string_view counter_name, std::uint64_t left,
                                   std::uint64_t right) {
    if (right > std::numeric_limits<std::uint64_t>::max() - left) {
        throw_resource_overflow(counter_name);
    }

    return left + right;
}

std::uint64_t checked_resource_product(std::string_view counter_name, std::uint64_t left,
                                       std::uint64_t right) {
    if (left != 0 && right > std::numeric_limits<std::uint64_t>::max() / left) {
        throw_resource_overflow(counter_name);
    }

    return left * right;
}

ResourceCounter::ResourceCounter(std::string_view limit_name, std::uint64_t limit)
    : limit_name_(limit_name), limit_(limit) {}

void ResourceCounter::add(std::uint64_t amount) {
    if (amount > std::numeric_limits<std::uint64_t>::max() - value_) {
        throw_resource_counter_overflow(limit_name_, limit_);
    }

    const auto observed = value_ + amount;
    enforce_resource_limit(limit_name_, observed, limit_);
    value_ = observed;
}

void ResourceCounter::add_product(std::uint64_t count, std::uint64_t bytes_per_item) {
    if (count != 0 && bytes_per_item > std::numeric_limits<std::uint64_t>::max() / count) {
        throw_resource_counter_overflow(limit_name_, limit_);
    }

    add(count * bytes_per_item);
}

std::uint64_t ResourceCounter::value() const noexcept {
    return value_;
}

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rescomp {

inline constexpr std::size_t kResidueCount = 20;
inline constexpr std::size_t kCompositionStorage = 32;
inline constexpr std::uint16_t kMaximumContextLength = 255;

struct alignas(32) Composition {
    std::array<std::uint8_t, kCompositionStorage> counts{};
};

struct LoadResult {
    std::vector<std::vector<Composition>> length_buckets;
    std::uint64_t rows = 0;
    double seconds = 0.0;
};

struct CountStats {
    std::uint64_t qualifying_pairs = 0;
    std::uint64_t coverage_pairs = 0;
    std::uint64_t scanned_pairs = 0; // Valid pairs visited by a blocked scan.
    double prepare_seconds = 0.0;
    double count_seconds = 0.0;
};

Composition composition_from_sequence(std::string_view sequence);

LoadResult load_csv_prefix(const std::string& csv_path, std::uint64_t row_limit);

struct CountOptions {
    int thread_count = 0;
    std::uint16_t similarity_numerator = 4;
    std::uint16_t similarity_denominator = 5;
};

// Exact blocked scan of the original rows with 8-bit overlap accumulation.
CountStats count_pairs(
    std::vector<std::vector<Composition>> length_buckets,
    CountOptions options = {});

}  // namespace rescomp

#include "rescomp/rescomp.hpp"

#include <charconv>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

std::uint64_t parse_u64(std::string_view text, const char* name) {
    std::uint64_t value = 0;
    const auto end = text.data() + text.size();
    const auto [ptr, error] = std::from_chars(text.data(), end, value);
    if (error != std::errc{} || ptr != end)
        throw std::invalid_argument(std::string("Invalid ") + name + ": " + std::string(text));
    return value;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3 || argc > 6) {
        std::cerr << "Usage: " << argv[0]
                  << " CSV_PATH ROW_LIMIT [THREADS=0]"
                     " [SIMILARITY_NUMERATOR=4] [SIMILARITY_DENOMINATOR=5]\n";
        return 2;
    }
    try {
        const std::string csv_path = argv[1];
        const auto row_limit = parse_u64(argv[2], "ROW_LIMIT");
        const auto thread_count = argc >= 4 ? parse_u64(argv[3], "THREADS") : 0;
        if (thread_count > INT32_MAX) throw std::invalid_argument("Invalid thread count");
        const int threads = static_cast<int>(thread_count);
        const auto similarity_numerator = argc >= 5 ? parse_u64(argv[4], "SIMILARITY_NUMERATOR") : 4;
        const auto similarity_denominator = argc >= 6 ? parse_u64(argv[5], "SIMILARITY_DENOMINATOR") : 5;
        if (similarity_denominator > UINT16_MAX || similarity_numerator >= similarity_denominator)
            throw std::invalid_argument("Expected 0 <= numerator < denominator <= 65535");
        const auto p = static_cast<std::uint16_t>(similarity_numerator);
        const auto q = static_cast<std::uint16_t>(similarity_denominator);

        auto loaded = rescomp::load_csv_prefix(csv_path, row_limit);
        const auto stats = rescomp::count_pairs(
            std::move(loaded.length_buckets), rescomp::CountOptions{threads, p, q});

        std::cout << std::fixed << std::setprecision(6)
                  << "rows=" << loaded.rows << '\n'
                  << "algorithm=blocked" << '\n'
                  << "similarity_threshold=" << similarity_numerator << '/'
                  << similarity_denominator << '\n'
                  << "load_seconds=" << loaded.seconds << '\n'
                  << "prepare_seconds=" << stats.prepare_seconds << '\n'
                  << "count_seconds=" << stats.count_seconds << '\n'
                  << "total_seconds="
                  << loaded.seconds + stats.prepare_seconds + stats.count_seconds << '\n'
                  << "coverage_pairs=" << stats.coverage_pairs << '\n'
                  << "qualifying_pairs=" << stats.qualifying_pairs << '\n'
                  << "qualifying_fraction="
                  << (stats.coverage_pairs == 0
                          ? 0.0
                          : static_cast<double>(stats.qualifying_pairs) /
                                static_cast<double>(stats.coverage_pairs))
                  << '\n'
                  << "scanned_pairs=" << stats.scanned_pairs << '\n';
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}


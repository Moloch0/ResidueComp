#include "rescomp/rescomp.hpp"

#include <array>
#include <charconv>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace rescomp {
namespace {

using Clock = std::chrono::steady_clock;

int residue_index(char residue) noexcept {
    switch (residue) {
        case 'A': return 0;
        case 'C': return 1;
        case 'D': return 2;
        case 'E': return 3;
        case 'F': return 4;
        case 'G': return 5;
        case 'H': return 6;
        case 'I': return 7;
        case 'K': return 8;
        case 'L': return 9;
        case 'M': return 10;
        case 'N': return 11;
        case 'P': return 12;
        case 'Q': return 13;
        case 'R': return 14;
        case 'S': return 15;
        case 'T': return 16;
        case 'V': return 17;
        case 'W': return 18;
        case 'Y': return 19;
        default: return -1;
    }
}

std::array<std::string_view, 7> split_seven_csv_fields(const std::string& line) {
    std::array<std::string_view, 7> fields{};
    const std::string_view view(line);
    std::size_t begin = 0;
    for (std::size_t field = 0; field < 6; ++field) {
        const auto comma = view.find(',', begin);
        if (comma == std::string_view::npos) {
            throw std::runtime_error("CSV row has fewer than seven fields");
        }
        fields[field] = view.substr(begin, comma - begin);
        begin = comma + 1;
    }
    fields[6] = view.substr(begin);
    return fields;
}

}  // namespace

Composition composition_from_sequence(std::string_view sequence) {
    if (sequence.empty() || sequence.size() > kMaximumContextLength)
        throw std::invalid_argument("Sequence length must be in [1, 255]");
    Composition row;
    for (const char residue : sequence) {
        const int index = residue_index(residue);
        if (index < 0) throw std::invalid_argument("Expected uppercase ACDEFGHIKLMNPQRSTVWY");
        ++row.counts[index];
    }
    return row;
}

LoadResult load_csv_prefix(const std::string& csv_path, std::uint64_t row_limit) {
    const auto start = Clock::now();
    std::ifstream input(csv_path);
    if (!input) {
        throw std::runtime_error("Unable to open CSV: " + csv_path);
    }
    LoadResult result;
    result.length_buckets.resize(kMaximumContextLength + 1);
    std::string line;
    if (!std::getline(input, line)) {
        throw std::runtime_error("CSV is empty: " + csv_path);
    }
    while (result.rows < row_limit && std::getline(input, line)) {
        const auto fields = split_seven_csv_fields(line);
        unsigned int context_length = 0;
        const auto parse = std::from_chars(
            fields[5].data(), fields[5].data() + fields[5].size(), context_length);
        if (parse.ec != std::errc{} || context_length > kMaximumContextLength) {
            throw std::runtime_error("Invalid context_len on row " +
                                     std::to_string(result.rows + 2));
        }
        try {
            auto row = composition_from_sequence(fields[3]);
            if (context_length != fields[3].size())
                throw std::invalid_argument("Inconsistent context_len");
            result.length_buckets[context_length].push_back(row);
        } catch (const std::invalid_argument& error) {
            throw std::runtime_error(std::string(error.what()) + " on row " +
                                     std::to_string(result.rows + 2));
        }
        ++result.rows;
    }
    result.seconds = std::chrono::duration<double>(Clock::now() - start).count();
    return result;
}

}  // namespace rescomp

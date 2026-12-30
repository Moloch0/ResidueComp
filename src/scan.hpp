#pragma once
#include "rescomp/rescomp.hpp"
#include <functional>

namespace rescomp::detail {
using Rows = std::vector<std::vector<Composition>>;
using RowIds = std::vector<std::vector<std::uint32_t>>;
struct Output {
    std::uint32_t* targets;
    std::uint8_t* overlaps;  // Optional exact numerators.
};
struct Search {
    RowIds ids;
    std::size_t size;
    std::function<Output(const std::vector<std::uint64_t>& offsets)> allocate;
};
using Scan = CountStats(Rows&, CountOptions, Search*);
Scan scan;
}  // namespace rescomp::detail

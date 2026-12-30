#include "scan.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstring>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <utility>
#if defined(__AVX512BW__) || defined(__AVX2__)
#include <immintrin.h>
#endif
#include <omp.h>

namespace rescomp::detail::RESCOMP_VARIANT {
namespace {
using Clock = std::chrono::steady_clock;
constexpr std::size_t tile = 256;

// Keep the original row order. Each packed tile contains all 20 columns for
// 256 consecutive targets. Only the last tile of a bucket needs zero padding.
struct alignas(64) TargetTile {
    std::uint8_t data[kResidueCount * tile]{};
};

struct Bucket {
    std::vector<Composition> rows;
    std::vector<TargetTile> targets;

    void prepare(std::vector<Composition>& input) {
        rows = std::move(input);
#if defined(__AVX512BW__) || defined(__AVX2__)
        targets.resize((rows.size() + tile - 1) / tile);
        for (std::size_t i = 0; i < rows.size(); ++i) {
            auto& block = targets[i / tile];
            for (std::size_t d = 0; d < kResidueCount; ++d)
                block.data[d * tile + i % tile] = rows[i].counts[d];
        }
#endif
    }
};

#if defined(__AVX512BW__)
using Vec = __m512i;
using Mask = std::uint64_t;
// Register tile, independent of the 256-row OpenMP task. See benchmarks/report.md.
constexpr unsigned group_rows = 1, group_cols = 256;
inline Vec broadcast(std::uint8_t x) { return _mm512_set1_epi8(static_cast<char>(x)); }
inline Vec load_column(const std::uint8_t* p) { return _mm512_load_si512(p); }
inline Vec accumulate(Vec sum, Vec a, Vec b) {
    return _mm512_add_epi8(sum, _mm512_min_epu8(a, b));
}
inline Mask above(Vec sum, Vec cutoff) { return _mm512_cmpgt_epu8_mask(sum, cutoff); }
#elif defined(__AVX2__)
using Vec = __m256i;
using Mask = std::uint32_t;
constexpr unsigned group_rows = 2, group_cols = 128;
inline Vec broadcast(std::uint8_t x) { return _mm256_set1_epi8(static_cast<char>(x)); }
inline Vec load_column(const std::uint8_t* p) {
    return _mm256_load_si256(reinterpret_cast<const Vec*>(p));
}
inline Vec accumulate(Vec sum, Vec a, Vec b) {
    return _mm256_add_epi8(sum, _mm256_min_epu8(a, b));
}
inline Mask above(Vec sum, Vec cutoff) {
    const auto excess = _mm256_subs_epu8(sum, cutoff);
    return ~static_cast<Mask>(_mm256_movemask_epi8(_mm256_cmpeq_epi8(excess, _mm256_setzero_si256())));
}
#endif

#if defined(__AVX512BW__) || defined(__AVX2__)
constexpr unsigned width = sizeof(Vec);
// One register tile compares R source rows with C consecutive targets. A
// target vector is loaded once per dimension and reused across all R rows.
// Validation guarantees that partial overlaps fit in an unsigned byte.
template<unsigned R, unsigned C, bool Full, bool Write = false>
inline unsigned count_group(const Composition* rows, const std::uint8_t* target,
                            Vec cutoff, unsigned valid = C,
                            const std::uint32_t* ids = nullptr, Output output = {},
                            std::uint64_t position = 0) {
    static_assert(!Write || R == 1);
    static_assert(R > 0 && tile % C == 0 && C % width == 0 && (Full || R == 1));
    constexpr unsigned vectors = C / width;
    Vec sums[R][vectors]{};
    // Full expansion of the 20 dimensions led to slower code on the benchmark host.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC unroll 4
#endif
    for (unsigned d = 0; d < kResidueCount; ++d) {
        Vec queries[R];
        for (unsigned r = 0; r < R; ++r) queries[r] = broadcast(rows[r].counts[d]);
        for (unsigned v = 0; v < vectors; ++v) {
            const Vec column = load_column(target + d * tile + v * width);
            for (unsigned r = 0; r < R; ++r)
                sums[r][v] = accumulate(sums[r][v], queries[r], column);
        }
    }
    unsigned hits = 0;
    for (unsigned r = 0; r < R; ++r) {
        for (unsigned v = 0; v < vectors; ++v) {
            Mask mask = above(sums[r][v], cutoff);
            if constexpr (!Full) {
                if (valid < width) mask &= (Mask{1} << valid) - 1;
            }
            if constexpr (Write) {
                if (mask) {
                    std::uint8_t overlap[width];
                    std::memcpy(overlap, &sums[r][v], width);
                    do {
                        const auto lane = std::countr_zero(mask);
                        output.targets[position + hits] = ids[v * width + lane];
                        if (output.overlaps) output.overlaps[position + hits] = overlap[lane];
                        ++hits;
                        mask &= mask - 1;
                    } while (mask);
                }
            } else {
                hits += std::popcount(mask);
            }
            if constexpr (!Full) {
                if (valid <= width) return hits;
                valid -= width;
            }
        }
    }
    return hits;
}

// No per-lane validity checks in the rectangular interior.
unsigned count_rectangle(const Composition* rows, std::size_t n,
                         const std::uint8_t* target, Vec cutoff) {
    unsigned hits = 0;
    std::size_t i = 0;
    for (; i + group_rows <= n; i += group_rows)
        for (unsigned offset = 0; offset < tile; offset += group_cols)
            hits += count_group<group_rows, group_cols, true>(rows + i, target + offset, cutoff);
    for (; i < n; ++i)
        hits += count_group<1, tile, true>(rows + i, target, cutoff);
    return hits;
}
#else
inline unsigned histogram_overlap(const Composition& left, const Composition& right) {
    unsigned overlap = 0;
    for (std::size_t d = 0; d < kResidueCount; ++d)
        overlap += std::min(left.counts[d], right.counts[d]);
    return overlap;
}
#endif

struct RowBlock {
    std::size_t length;
    std::size_t begin;
};

enum class Mode { count, degrees, fill };

// Each source block owns its CSR rows for the whole pass. Only final offsets
// and output slices are shared, with no per-edge buffers or synchronization.
template<Mode mode>
void scan_blocks(const std::vector<Bucket>& buckets, const std::vector<RowBlock>& tasks,
                 CountOptions options, CountStats& stats, const RowIds* ids = nullptr,
                 std::uint64_t* offsets = nullptr, Output output = {}) {
    const auto [threads, p, q] = options;
    std::uint64_t hits = 0, examined = 0;
    // One scheduled source block traverses all compatible target buckets.
    // No task list proportional to the number of tile pairs is materialized.
#pragma omp parallel for schedule(dynamic, 1) num_threads(threads) reduction(+:hits,examined)
    for (std::size_t t = 0; t < tasks.size(); ++t) {
        const auto [y, first] = tasks[t];
        const auto& src = buckets[y];
        const auto last = std::min(first + tile, src.rows.size());
        const auto cutoff = static_cast<std::uint8_t>(p * y / q);
        const auto min_length = std::max((4*y + 4)/5, std::size_t(cutoff) + 1);
        std::uint64_t positions[mode == Mode::count ? 1 : tile];
        if constexpr (mode != Mode::count) {
            for (auto i = first; i < last; ++i)
                positions[i - first] = mode == Mode::fill ? offsets[(*ids)[y][i]] : 0;
        }
        for (std::size_t x = min_length; x <= y; ++x) {
            const auto& dst = buckets[x];
            const auto limit = x == y ? last : dst.rows.size();
            for (std::size_t j = 0; j < limit; j += tile) {
                const auto end = std::min(j + tile, limit);
                const bool diagonal = x == y && first == j;
                const auto n = last - first;
                examined += diagonal ? n * (n - 1) / 2 : n * (end - j);
#if defined(__AVX512BW__) || defined(__AVX2__)
                const auto* target = dst.targets[j / tile].data;
                const auto threshold = broadcast(cutoff);
                if constexpr (mode == Mode::count) {
                    if (!diagonal && end - j == tile) {
                        hits += count_rectangle(src.rows.data() + first, n, target, threshold);
                    } else {
                        for (auto i = first; i < last; ++i)
                            hits += count_group<1, tile, false>(&src.rows[i], target, threshold,
                                                               (diagonal ? i : end) - j);
                    }
                } else {
                    for (auto i = first; i < last; ++i) {
                        auto& pos = positions[i - first];
                        pos += count_group<1, tile, false, mode == Mode::fill>(
                            &src.rows[i], target, threshold, (diagonal ? i : end) - j,
                            (*ids)[x].data() + j, output, pos);
                    }
                }
#else
                for (auto i = first; i < last; ++i) {
                    for (auto k = j; k < (diagonal ? i : end); ++k) {
                        const auto h = histogram_overlap(src.rows[i], dst.rows[k]);
                        if (h <= cutoff) continue;
                        if constexpr (mode == Mode::count) ++hits;
                        else {
                            auto& pos = positions[i - first];
                            if constexpr (mode == Mode::fill) {
                                output.targets[pos] = (*ids)[x][k];
                                if (output.overlaps) output.overlaps[pos] = h;
                            }
                            ++pos;
                        }
                    }
                }
#endif
            }
        }
        if constexpr (mode == Mode::degrees) {
            for (auto i = first; i < last; ++i)
                offsets[std::size_t((*ids)[y][i]) + 1] = positions[i - first];
        }
    }
    stats.scanned_pairs = examined;
    if constexpr (mode == Mode::count) stats.qualifying_pairs = hits;
}

}  // namespace

CountStats scan(Rows& input, CountOptions options, Search* search) {
    auto& [threads, p, q] = options;
    if (q == 0 || p >= q) throw std::invalid_argument("Invalid similarity threshold");
    if (input.size() > kMaximumContextLength + 1)
        throw std::invalid_argument("Context length exceeds 255");
    const auto start = Clock::now();
    CountStats stats;
    std::vector<Bucket> buckets(input.size());
    std::vector<RowBlock> tasks;
    for (std::size_t y = 1; y < input.size(); ++y) {
        const std::uint64_t n = input[y].size();
        if (!n) continue;
        if (n > std::numeric_limits<std::uint32_t>::max())
            throw std::length_error("Bucket exceeds 32-bit index range");
        for (const auto& row : input[y]) {
            unsigned sum = 0;
            for (std::size_t d = 0; d < kResidueCount; ++d) sum += row.counts[d];
            if (sum != y) throw std::invalid_argument("Composition sum differs from bucket length");
        }
        // Count original samples before moving rows into the prepared bucket.
        stats.coverage_pairs += n * (n - 1) / 2;
        for (std::size_t z = y + 1; z < input.size() && 4*z <= 5*y; ++z)
            stats.coverage_pairs += n * input[z].size();
        buckets[y].prepare(input[y]);
        for (std::size_t i = 0; i < n; i += tile) tasks.push_back({y, i});
    }
    const auto prepared = Clock::now();
    stats.prepare_seconds = std::chrono::duration<double>(prepared - start).count();
    if (threads <= 0) threads = omp_get_max_threads();
    if (search == nullptr) {
        scan_blocks<Mode::count>(buckets, tasks, options, stats);
    } else {
        std::vector<std::uint64_t> offsets(search->size + 1);
        scan_blocks<Mode::degrees>(buckets, tasks, options, stats, &search->ids, offsets.data());
        std::partial_sum(offsets.begin(), offsets.end(), offsets.begin());
        stats.qualifying_pairs = offsets.back();
        const Output out = search->allocate(offsets);
        if (stats.qualifying_pairs)
            scan_blocks<Mode::fill>(buckets, tasks, options, stats, &search->ids, offsets.data(), out);
    }
    stats.count_seconds = std::chrono::duration<double>(Clock::now() - prepared).count();
    return stats;
}

}  // namespace rescomp::detail::RESCOMP_VARIANT

#include "scan.hpp"

#include <pybind11/numpy.h>
#include <pybind11/pybind11.h>
#include <algorithm>
#include <limits>
#include <numeric>

namespace py = pybind11;
namespace {
using namespace rescomp;
using namespace rescomp::detail;
using Matrix = py::array_t<std::uint8_t, py::array::c_style>;

Matrix composition(const py::sequence& sequences) {
    const auto n = py::len(sequences);
    Matrix result({n, kResidueCount});
    for (std::size_t i = 0; i < n; ++i) {
        const auto item = sequences[i];
        if (!py::isinstance<py::str>(item)) throw py::type_error("Expected a sequence of strings");
        const auto row = composition_from_sequence(item.cast<std::string>());
        std::copy_n(row.counts.data(), kResidueCount, result.mutable_data(i, 0));
    }
    return result;
}

// Output arrays may be ordinary ndarrays or writable memory-mapped .npy files.
// Never allow a dtype cast or temporary copy to redirect native writes.
template<class T>
T* buffer(py::handle obj, std::uint64_t size) {
    using Array = py::array_t<T, py::array::c_style>;
    if (!Array::check_(obj)) throw py::type_error("Incorrect output layout or dtype");
    auto a = py::reinterpret_borrow<Array>(obj);
    if (a.ndim() != 1 || std::uint64_t(a.size()) != size || !a.writeable() ||
        reinterpret_cast<std::uintptr_t>(a.data()) % alignof(T) != 0)
        throw py::value_error("Expected an aligned writable array of the requested length");
    return a.mutable_data();
}

py::object scan_pairs(const Matrix& counts, int threads, std::uint16_t p, std::uint16_t q,
                      const py::object& allocate) {
    if (counts.ndim() != 2 || counts.shape(1) != kResidueCount)
        throw py::value_error("Expected a uint8 array with shape (N, 20)");
    const auto n = static_cast<std::size_t>(counts.shape(0));
    if (n > std::numeric_limits<std::uint32_t>::max())
        throw py::value_error("Input exceeds 32-bit row index range");
    const bool index = !allocate.is_none();
    const auto* data = counts.data();
    const CountOptions options{threads, p, q};
    py::tuple arrays;
    CountStats stats;
    {
        py::gil_scoped_release release;
        Rows rows(kMaximumContextLength + 1);
        Search search{RowIds(index ? rows.size() : 0), n, {}};
        std::vector<std::uint8_t> lengths(n);
        std::array<std::size_t, kMaximumContextLength + 1> sizes{};
        for (std::size_t i = 0; i < n; ++i) {
            const auto* a = data + i * kResidueCount;
            const unsigned length = std::accumulate(a, a + kResidueCount, 0u);
            if (length == 0 || length > kMaximumContextLength)
                throw std::invalid_argument("Composition sum must be in [1, 255] at row " + std::to_string(i));
            lengths[i] = length;
            ++sizes[length];
        }
        for (std::size_t y = 1; y < sizes.size(); ++y) {
            rows[y].reserve(sizes[y]);
            if (index) search.ids[y].reserve(sizes[y]);
        }
        for (std::size_t i = 0; i < n; ++i) {
            auto& row = rows[lengths[i]].emplace_back();
            std::copy_n(data + i * kResidueCount, kResidueCount, row.counts.data());
            if (index) search.ids[lengths[i]].push_back(i);
        }
        if (!index) {
            stats = count_pairs(std::move(rows), options);
        } else {
            search.allocate = [&](const std::vector<std::uint64_t>& offsets) {
                py::gil_scoped_acquire acquire;
                const auto m = offsets.back();
                arrays = allocate(n, m).cast<py::tuple>();
                if (arrays.size() != 4) throw py::value_error("Expected four output slots");
                auto* starts = buffer<std::uint64_t>(arrays[0], n + 1);
                auto* targets = buffer<std::uint32_t>(arrays[1], m);
                auto* saved_lengths = buffer<std::uint8_t>(arrays[2], n);
                auto* overlaps = arrays[3].is_none() ? nullptr : buffer<std::uint8_t>(arrays[3], m);
                std::copy(offsets.begin(), offsets.end(), starts);
                std::copy(lengths.begin(), lengths.end(), saved_lengths);
                return Output{targets, overlaps};
            };
            scan(rows, options, &search);
        }
    }
    if (index) return arrays;
    return py::int_(stats.qualifying_pairs);
}
}  // namespace

PYBIND11_MODULE(_core, m) {
    m.def("composition", &composition);
    m.def("scan_pairs", &scan_pairs, py::arg("counts").noconvert(), py::arg("threads"),
          py::arg("numerator"), py::arg("denominator"), py::arg("allocate") = py::none());
}

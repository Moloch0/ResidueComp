#include "scan.hpp"

namespace rescomp::detail {
namespace baseline { Scan scan; }
#ifdef RESCOMP_DISPATCH
namespace avx2 { Scan scan; }
namespace avx512 { Scan scan; }
#endif

CountStats scan(Rows& rows, CountOptions options, Search* search) {
#ifdef RESCOMP_DISPATCH
    if (__builtin_cpu_supports("popcnt") && __builtin_cpu_supports("avx2")) {
        if (__builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512bw"))
            return avx512::scan(rows, options, search);
        return avx2::scan(rows, options, search);
    }
#endif
    return baseline::scan(rows, options, search);
}
}  // namespace rescomp::detail

namespace rescomp {
CountStats count_pairs(detail::Rows rows, CountOptions options) {
    return detail::scan(rows, options, nullptr);
}
}  // namespace rescomp

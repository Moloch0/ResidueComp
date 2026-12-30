# ResidueComp

ResidueComp counts or indexes unordered pairs of amino acid compositions. It
uses an OpenMP C++20 kernel and accepts NumPy arrays directly. It has no
structural alignment or cluster scheduler dependencies.

## Installation

From a source checkout with Python 3.10 or newer, a C++20 compiler and OpenMP,
run `python -m pip install .`. The build frontend installs scikit-build-core
and pybind11 in isolation. NumPy is the Python runtime dependency. Run Python
outside the source directory after a regular installation.

```python
from residuecomp import composition, count_pairs, search_pairs, PairGraph
```

## Input and selection

`composition(sequences)` takes a sequence of uppercase strings and returns a
`uint8` matrix with shape `(N, 20)`. A single string gives a vector of shape
`(20,)`. Column order is `ACDEFGHIKLMNPQRSTVWY`. Each row must sum to 1–255.
Both pair APIs also accept a precomputed `uint8` matrix in this order. A
C-contiguous matrix avoids an input copy. Row IDs are zero-based and input
order is preserved within each length bucket. Equal rows remain distinct.

For lengths `x <= y`, the overlap `H` is the sum of the 20 per-column minima.
Each pair of distinct rows is selected once if `5*x >= 4*y` and
`H/y > similarity`. The default similarity threshold is 0.8. The strict
comparison uses integer arithmetic. Decimal thresholds and `fractions.Fraction`
are accepted when the reduced fraction satisfies `0 <= p < q <= 65535`.

## Counting and indexing

- `count_pairs(counts, *, similarity=0.8, threads=0)` returns a Python integer.
  This single pass needs no edge storage.
- `search_pairs(counts, *, similarity=0.8, threads=0, output_dir=None, store_overlaps=False)`
  returns a `PairGraph`. It computes row sizes, then fills the exact output
  slices in parallel. Both passes share the prepared features. There is no
  need to call `count_pairs` first.
- `threads=0` uses the OpenMP default. Each task owns up to 256 source rows.
  On x86-64 Linux with GCC or Clang the Python extension selects AVX-512BW,
  AVX2 or the baseline kernel at runtime.

Each undirected edge is stored once, under the longer endpoint. For equal
lengths the endpoint with the larger input ID owns the edge. Row `i` contains
`graph.targets[graph.offsets[i]:graph.offsets[i+1]]`, ordered by target length
and then target ID. This is a one-sided index. A row's stored count can differ
from its full undirected degree.

| Array | Type | Entries | Meaning |
| --- | --- | ---: | --- |
| `offsets` | uint64 | N + 1 | CSR row boundaries |
| `targets` | uint32 | E | Original target IDs |
| `lengths` | uint8 | N | Original row lengths |
| `overlaps` | uint8 | E | Optional exact overlap H |

For `N` rows and `E` hits, the arrays use `8*(N+1) + N + 4*E` bytes plus
`E` bytes with `store_overlaps=True`. In that mode `graph.scores(i)` divides
stored overlaps by the source length on demand. The row limit is `2**32-1`.

By default the index lives in memory. With `output_dir` set to a new directory,
workers write directly to memory-mapped `.npy` files in a sibling staging
directory. The final directory appears after the files are flushed. The result
is reopened read-only, as with `PairGraph.open(directory)`. Allow space for
all hit arrays and file headers. Keep the original input order when reusing IDs.

## Development

To build a source distribution and a wheel from it, run `python -m build`.
For editable development install the build requirements from `pyproject.toml`,
CMake and a build tool such as Ninja in the active environment, then run

```bash
python -m pip install --no-build-isolation -e .
```

Python files are read from the checkout. Imports never start a build. After
editing an existing C++ source or header, update the installed extension in a
separate process and restart Python or the Jupyter kernel.

```bash
python -c "from importlib.util import find_spec; find_spec('residuecomp').loader.rebuild()"
```

Repeat the editable install when adding files or changing metadata or install
rules. On a shared filesystem finish the build before starting workers.

## Standalone C++

The C++ library retains `ResComp::rescomp` and `rescomp::count_pairs`.
The standalone build enables host CPU tuning by default. Set
`-DRESCOMP_NATIVE_ARCH=OFF` to disable it.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

The standalone `build/rescomp_benchmark` takes `INPUT.csv ROW_LIMIT [THREADS]
[SIM_NUM] [SIM_DEN]` and measures the count path only. See `doc/algorithm.md`
for implementation details and `benchmarks/report.md` for historical timings.

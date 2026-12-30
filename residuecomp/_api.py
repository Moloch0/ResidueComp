from __future__ import annotations

from collections.abc import Sequence
from dataclasses import dataclass
from fractions import Fraction
from operator import index
from pathlib import Path
from tempfile import TemporaryDirectory

import numpy as np

from . import _core


def composition(sequences: str | Sequence[str]) -> np.ndarray:
    """Count ACDEFGHIKLMNPQRSTVWY in one string (20,) or a batch (N, 20)."""
    if isinstance(sequences, str):
        return _core.composition([sequences])[0]
    return _core.composition(sequences)


def _arguments(counts, similarity, threads):
    counts = np.asarray(counts)
    if counts.dtype != np.uint8:
        raise TypeError("counts must have dtype uint8")
    threads = index(threads)
    if threads < 0:
        raise ValueError("threads must be nonnegative")
    ratio = Fraction(str(similarity))
    if not 0 <= ratio < 1 or ratio.denominator > 65535:
        raise ValueError("Expected 0 <= similarity < 1 with denominator <= 65535")
    return np.ascontiguousarray(counts), threads, ratio.numerator, ratio.denominator


def count_pairs(counts: np.ndarray, *, similarity: float | Fraction = 0.8, threads: int = 0) -> int:
    """Count unordered pairs with coverage >= 0.8 and composition > similarity."""
    return _core.scan_pairs(*_arguments(counts, similarity, threads))


@dataclass(frozen=True, slots=True, eq=False)
class PairGraph:
    """CSR listing each edge once, from the longer row (higher ID on ties)."""

    offsets: np.ndarray
    targets: np.ndarray
    lengths: np.ndarray
    overlaps: np.ndarray | None = None

    @classmethod
    def open(cls, directory: str | Path) -> PairGraph:
        """Open a saved index read-only without loading all edges into memory."""
        path = Path(directory)

        def load(name):
            return np.load(path / name, mmap_mode="r", allow_pickle=False)

        return cls(load("offsets.npy"), load("targets.npy"), load("lengths.npy"),
                   load("overlaps.npy") if (path / "overlaps.npy").exists() else None)

    def scores(self, row: int) -> np.ndarray:
        """Compute the composition similarities for this row's stored targets."""
        if self.overlaps is None:
            raise ValueError("Run search_pairs with store_overlaps=True to retain scores")
        row = index(row)
        if not 0 <= row < self.lengths.size:
            raise IndexError(row)
        start, stop = self.offsets[row:row + 2]
        return self.overlaps[start:stop] / self.lengths[row]


def search_pairs(counts: np.ndarray, *, similarity: float | Fraction = 0.8,
                 threads: int = 0, output_dir: str | Path | None = None,
                 store_overlaps: bool = False) -> PairGraph:
    """Build a one-sided CSR index in memory or in a new directory of .npy files.

    Coverage is fixed at >= 0.8. Similarity uses a strict lower bound. Each
    target is an original zero-based row ID. Set store_overlaps to retain the
    exact numerator of the similarity at a cost of one additional byte per edge.
    """
    args = _arguments(counts, similarity, threads)

    def build(folder):
        def array(name, dtype, size):
            if folder is None:
                return np.empty(size, dtype=dtype)
            return np.lib.format.open_memmap(folder / f"{name}.npy", mode="w+",
                                             dtype=dtype, shape=(size,))

        def allocate(n, m):
            return (array("offsets", np.uint64, n + 1), array("targets", np.uint32, m),
                    array("lengths", np.uint8, n),
                    array("overlaps", np.uint8, m) if store_overlaps else None)

        arrays = _core.scan_pairs(*args, allocate)
        if folder is not None:
            for a in arrays:
                if a is not None:
                    a.flush()
        return PairGraph(*arrays)

    if output_dir is None:
        return build(None)
    path = Path(output_dir).absolute()
    if path.exists():
        raise FileExistsError(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=path.parent, prefix=f".{path.name}-") as tmp:
        staging = Path(tmp) / "index"
        staging.mkdir()
        build(staging)
        staging.rename(path)
    return PairGraph.open(path)

"""Exact pair counting and sparse search for 20-residue compositions."""

from ._api import PairGraph, composition, count_pairs, search_pairs

__all__ = ["composition", "count_pairs", "search_pairs", "PairGraph"]

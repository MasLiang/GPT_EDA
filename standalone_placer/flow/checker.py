"""Binding for the frozen single-height integer row/site placement checker."""
import ctypes as ct
from pathlib import Path

import numpy as np

BUILD = Path(__file__).resolve().parents[1] / ".build"
FIELDS = (
    "row_origin_x", "row_origin_y", "row_height", "site_width", "row_sites",
    "row_site_type", "row_orientations", "cell_w", "cell_h", "cell_site_type",
    "cell_symmetry", "is_movable", "initial_row", "initial_orientation",
    "init_or_fixed_xy", "core_box", "blockages", "padding_sites", "net_ptr",
    "net_cells", "pin_dx", "pin_dy", "net_weights", "terminal_xy",
)
FLOATS = {"pin_dx", "pin_dy", "net_weights", "terminal_xy"}
ERRORS = {1: "row/site", 2: "orientation or rail", 3: "core", 4: "blockage", 5: "overlap"}


class Checker:
    """Use only with the hash-verified input arrays in this release."""

    def __init__(self, path):
        with np.load(path, allow_pickle=False) as data:
            self.arrays = [np.ascontiguousarray(data[k], dtype=np.float64 if k in FLOATS else np.int64)
                           for k in FIELDS]
            self.movable = data["is_movable"]
            self.dbu = int(data["dbu_per_um"])
            self.shape = (len(self.movable), int(data["num_rows"]),
                          len(data["net_ptr"]) - 1, len(data["blockages"]))
        self.entry = ct.CDLL(str(BUILD / "fast_verify.so")).verify_placement
        self.entry.argtypes = ([ct.c_int64] * 4 + [ct.c_void_p] * (1 + len(FIELDS))
                               + [ct.POINTER(ct.c_double)])
        self.entry.restype = ct.c_int

    def score(self, coords):
        if coords.shape != (self.shape[0], 3) or coords.dtype.kind not in "iu":
            raise ValueError("output shape or dtype")
        if coords.dtype.kind == "u" and coords.max(initial=0) > np.iinfo(np.int64).max:
            raise ValueError("site index overflow")
        if np.any(coords[~self.movable] != -1):
            raise ValueError("fixed-cell coordinate submission")
        pos = np.ascontiguousarray(coords, dtype=np.int64)
        hpwl = ct.c_double()
        rc = self.entry(*self.shape, pos.ctypes.data, *(v.ctypes.data for v in self.arrays),
                        ct.byref(hpwl))
        if rc:
            raise ValueError(ERRORS[rc])
        return hpwl.value / self.dbu

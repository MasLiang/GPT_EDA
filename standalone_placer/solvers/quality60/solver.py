"""Load the NPZ and stream a contiguous binary representation to the solver."""
from pathlib import Path
import subprocess
import sys
import time

import numpy as np


def main():
    started = time.monotonic()
    binary, problem, output, seconds, seed = sys.argv[1:6]
    extra = sys.argv[6:]
    if extra and (len(extra) != 2 or extra[0] != "--diag-out"):
        raise ValueError("expected optional --diag-out <diag.npz>")
    diag = Path(extra[1]) if extra else None
    if diag is not None and (diag.name.rpartition(".")[2] != "npz" or diag.exists()):
        raise ValueError("diagnostic output must be a new NPZ file")
    native_diag = diag.with_name(diag.name+"-raw") if diag is not None else None
    integers = (
        "die_box", "core_box", "row_origin_x", "row_origin_y", "row_height",
        "site_width", "row_sites", "row_site_type", "row_orientations",
        "cell_w", "cell_h", "cell_site_type", "cell_symmetry", "is_movable",
        "init_or_fixed_xy", "initial_row", "initial_orientation",
        "net_ptr", "net_cells", "blockages", "padding_sites",
    )
    reals = ("terminal_xy", "pin_dx", "pin_dy", "net_weights")
    command = [binary, output, seconds, seed, str(started)]
    if native_diag is not None:
        command.append(str(native_diag))
    with np.load(problem, allow_pickle=False) as archive:
        with subprocess.Popen(command,
                              stdin=subprocess.PIPE) as proc:
            for keys, dtype in ((integers, "<i8"), (reals, "<f8")):
                for key in keys:
                    array = np.ascontiguousarray(archive[key], dtype=dtype)
                    proc.stdin.write(array.size.to_bytes(8, "little"))
                    if array.size:
                        proc.stdin.write(memoryview(array.ravel()).cast("B"))
            proc.stdin.close()
            status = proc.wait()
    if status == 0 and diag is not None:
        with native_diag.open("rb") as f:
            n, paired, winner, optimized = np.fromfile(f, "<i8", count=4)
            hpwls = np.fromfile(f, "<f8", count=3)
            gp = np.fromfile(f, "<f8", count=2*n).reshape(n, 2)
            lg = np.fromfile(f, "<f8").reshape(-1, 2)
        if len(lg) != (n if paired else 0):
            raise ValueError("wrong diagnostic length")
        np.savez(diag, gp_xy=gp, first_lg_xy=lg, gp_candidate_id="gp" if optimized else "initial_target",
                 winning_legal_origin="target" if winner else "fallback", hpwl_dbu=hpwls)
        native_diag.unlink()
    return status


if __name__ == "__main__":
    sys.exit(main())

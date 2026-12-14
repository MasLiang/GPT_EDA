"""Load the NPZ and stream a contiguous binary representation to the solver."""
import subprocess
import sys
import time

import numpy as np


def main():
    started = time.monotonic()
    binary, problem, output, seconds, seed = sys.argv[1:]
    integers = (
        "die_box", "core_box", "row_origin_x", "row_origin_y", "row_height",
        "site_width", "row_sites", "row_site_type", "row_orientations",
        "cell_w", "cell_h", "cell_site_type", "cell_symmetry", "is_movable",
        "init_or_fixed_xy", "initial_row", "initial_orientation",
        "net_ptr", "net_cells", "blockages", "padding_sites",
    )
    reals = ("terminal_xy", "pin_dx", "pin_dy", "net_weights")
    with np.load(problem, allow_pickle=False) as archive:
        with subprocess.Popen([binary, output, seconds, seed, str(started)],
                              stdin=subprocess.PIPE) as proc:
            for keys, dtype in ((integers, "<i8"), (reals, "<f8")):
                for key in keys:
                    array = np.ascontiguousarray(archive[key], dtype=dtype)
                    proc.stdin.write(array.size.to_bytes(8, "little"))
                    if array.size:
                        proc.stdin.write(memoryview(array.ravel()).cast("B"))
            proc.stdin.close()
            return proc.wait()


if __name__ == "__main__":
    sys.exit(main())

"""Run idf.py from Git Bash / MSYS environments.

idf.py bails out when it sees MSYSTEM in the environment: it prints an
"MSys/Mingw is no longer supported" warning and then skips main(), so the
command silently does nothing.

Normally you would `unset MSYSTEM`, but on some MSYS setups the variable is
re-injected into every child process, so neither `unset` nor `env -u` works.
Dropping the key inside os.environ before handing control to idf.py does work,
because idf.py then reads the already-modified mapping.

Usage:
    python idf_run.py <idf.py args...>
"""

import os
import runpy
import sys

IDF_PY = r"C:\esp\v5.5.5\esp-idf\tools\idf.py"

if __name__ == "__main__":
    os.environ.pop("MSYSTEM", None)
    os.environ.pop("MSYSTEM_PREFIX", None)

    # Running a script normally puts its own directory on sys.path; runpy does
    # not. idf.py imports helpers from that directory, so add it back.
    sys.path.insert(0, os.path.dirname(IDF_PY))

    sys.argv = [IDF_PY, *sys.argv[1:]]
    runpy.run_path(IDF_PY, run_name="__main__")

#!/usr/bin/env python3
"""Builds tests/dsp_test.cpp with the SDK's zig (native) and runs it. Exit code 1 if anything fails.
    python tools/run_tests.py [quick] [-v]      quick = shorter tails; -v prints every line, not only failures
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))


def compiler():
    for py in (os.path.join(SDK, ".sdk-tools", "zigenv", "Scripts", "python.exe"),
               os.path.join(SDK, ".sdk-tools", "zigenv", "bin", "python")):
        if os.path.isfile(py):
            return [py, "-m", "ziglang", "c++"]
    sys.exit("No zig in %s/.sdk-tools: run `python tools/build.py examples/SimpleSynth` in the SDK once to install it." % SDK)


def main():
    os.makedirs(os.path.join(PROJ, "build"), exist_ok=True)
    exe = os.path.join(PROJ, "build", "dsp_test" + (".exe" if os.name == "nt" else ""))
    subprocess.check_call(compiler() + ["-std=c++17", "-O2", "-Wall", "-Wextra", "-Wshadow", "-Werror", "-I" + os.path.join(PROJ, "src"),
                                        "-I" + os.path.join(SDK, "framework"), os.path.join(PROJ, "tests", "dsp_test.cpp"), "-o", exe])
    r = subprocess.run([exe] + (["quick"] if "quick" in sys.argv else []), capture_output=True, text=True)
    for line in r.stdout.splitlines():
        if "-v" in sys.argv or not line.startswith("ok"):
            print(line)
    sys.exit(r.returncode)


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
import argparse
from pathlib import Path
import subprocess


def main():
    parser = argparse.ArgumentParser(description="Configure and build cangjie-jit")
    parser.add_argument("-d", action="store_true", help="build with debug information")
    parser.add_argument("--clean", action="store_true", help="clean build outputs before building")
    args = parser.parse_args()

    root = Path(__file__).resolve().parent
    build_dir = root / "build-clang"
    configuration = "Debug" if args.d else "Release"
    subprocess.run(
        ["cmake", "-S", str(root), "-B", str(build_dir), f"-DCMAKE_BUILD_TYPE={configuration}"],
        check=True,
    )
    build_command = ["cmake", "--build", str(build_dir), "--config", configuration]
    if args.clean:
        build_command.append("--clean-first")
    subprocess.run(build_command, check=True)


if __name__ == "__main__":
    main()

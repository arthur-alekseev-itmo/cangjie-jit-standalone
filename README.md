# Cangjie standalone JIT compiler
Uses existing cangjie compiler's frontend and implements Just-In-Time backend for x86-64

## Build
TODO: Environment setup

```sh
python3 build.py       # Release build
python3 build.py -d    # Debug build
python3 build.py --clean # Clean and rebuild
./build-clang/cangjie-jit
```

## CLI arguments

```sh
./build-clang/cangjie-jit [JIT options] [compiler arguments] -- [program arguments]
```

The `--` separator is optional. Before it, `--jit-runtime-path=PATH` selects the runtime library and `--jit-stack-grow` or `--jit-no-stack-grow` sets the stack-growth mode (which must match the runtime). Other `--jit-` options are rejected; non-JIT options go to the compiler. Arguments after `--` are collected but not yet passed to the running program.

Use `--jit-runtime-logging=ON` to enable native runtime logging or `--jit-runtime-logging=OFF` to disable it (the default). This does not change JIT diagnostics or program output.

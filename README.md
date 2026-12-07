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


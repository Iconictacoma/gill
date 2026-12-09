## Build and compile

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
g2m main.gill -c main
g2m main.gill -c main -Ro
```

`g2m` uses a host C++ compiler after generating temporary C++20 source.
Set `CXX` to the compiler executable when you want to override the default:

```sh
CXX=clang++ ./build/g2m main.gill -c main
```

On Windows, a `g2m` binary built with MSVC defaults to `cl`; otherwise it uses `c++`. The `CXX` value should name one executable (not a command plus extra arguments).
MSVC-style drivers (`cl` and `clang-cl`) receive MSVC flags; GCC/Clang-style drivers receive `-std=c++20` and the corresponding optimization flags. Output paths containing spaces are supported.

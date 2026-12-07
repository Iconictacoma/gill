## Build and compile

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
g2m main.gill -c main
g2m main.gill -c main -Ro
```

## Work in progress type checker

g2m now performs an initial semantic type-checking pass before C++ generation.
It validates declared type names, function parameter/return type names, variable
initializers, return expressions, and recognizable boolean conditions. Numeric
widening conversions are accepted; narrowing is rejected, with numeric
literals accepted in explicitly typed numeric declarations.
The type system i
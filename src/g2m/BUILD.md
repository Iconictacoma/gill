

## Build and compile

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
g2m main.gill -c main
g2m main.gill -c main -Ro
```
## Module resolution

Gill module paths map to `.gill` files beneath a module search directory:
- `import graphics::colors;` looks for `graphics/colors.gill`.
- The file must declare the same path with `module graphics::colors;` or `pub module graphics::colors;`.
- Imported functions are referenced by their fully qualified path, such as `graphics::colors::get_color()`.
- The importing file's directory is searched first, followed by directories supplied with `-I`, the entry source directory, and the current working directory.
- `-I directory` and `-Idirectory` add module search directories. Multiple `-I` options are supported.

Example:

```sh
g2m src/main.gill -I src/modules -c app
```

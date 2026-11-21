This compiler snapshot provides a small native runtime surface in generated C++:
- `stdlib::io`: `printn(value)` and `printfn(values...)` output helpers.
- `stdlib::math`: `sqrt(value)`, `pow(base, exponent)`, `absolute(value)`.
- `stdlib::str`: `length(value)`, `parse_i32(string)`, `parse_f64(string)`.

These helpers are currently compiler-runtime built-ins rather than independently compiled `.gill` modules.

- `stdlib::io`: `printf(format, arguments...)` and `printfn(format, arguments...)` use format identifiers. Supported identifiers in this snapshot are `%d`, `%u`, `%f`, `%c`, `%s`, `%b`, `%x`, `%o`, and `%%`; basic width and precision are accepted.
- Format argument count and type are checked by the generated runtime helper. Compile-time diagnostics for format strings are not implemented yet.
- `main` accepts no parameters, `(i32 argc, string[] argv)`, or `(i32 argc, zString* argv)` in this compiler snapshot.

- `stdlib::io` runtime helpers: `print(value)`, `printn(value)`, `read_line()`, `read_char()`, `eof()`, `write(string)`, and `writeln(string)`.
- `stdlib::str` runtime helpers: `contains(string, sequence)`, `starts_with(string, prefix)`, `ends_with(string, suffix)`, `find(string, sequence)`, `length(string)`, `parse_i32(string)`, and `parse_f64(string)`.
- `env::` exposes compile-target constants for supported operating systems, architectures, and debug/release mode. These are based on the host C++ compiler's target predefined macros.
- The intended public module for formatted output is `stdlib::io::format`; imports are not yet resolved as independent Gill modules in this prototype.

## Prototype limitations

The APIs above are compiler-generated runtime helpers in this snapshot, not a complete independently compiled standard library. `import` statements are parsed but do not yet resolve or link module files. Gill-native semantic type checking, borrow checking, complete heap/arena allocation, file I/O, concurrency, and compile-time format-string diagnostics remain future work. The compiler still translates its supported subset to temporary C++20 and invokes the host C++ compiler.

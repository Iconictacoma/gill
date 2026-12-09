## Explicit casts

Use `cast<T>(expression)` for intentional numeric conversions and pointer-to-pointer conversions. Numeric casts are emitted as C++ `static_cast`; pointer casts are emitted as C++ `reinterpret_cast`.

```rust
i64 large = 500;
i32 small = cast<i32>(large);

f64 ratio = 3.5;
i32 whole = cast<i32>(ratio);
```

The checker rejects casts between unrelated categories such as `string` and `i32`.
It does not currently permit integer-to-pointer casts.

## Pointers

Pointer declarations use the existing `T*` type spelling. The checker recognizes address-of (`&variable`), dereference (`*pointer`), pointer initializers and assignments, and rejects dereferencing a non-pointer expression.

```rust
mut i32 value = 10;
mut i32* pointer = &value;
*pointer = 20;
```

These are raw pointers in the current C++-transpiling prototype. This is not a borrow checker, lifetime checker, nullability checker, or memory-safety guarantee.

## Arrays

The checker recognizes `T[]` declarations, brace initializers, element-type compatibility, and integer indexing. Indexing a non-array/non-pointer value or using a non-integer index is rejected.

```rust
i32[] values = {10, 20, 30};
i32 second = values[1];
```

The current lowering represents `T[]` as `std::vector<T>`.

## Function arguments

Calls to declared Gill functions are checked for required argument count and
argument type compatibility. Existing widening conversions are accepted; narrowing requires `cast<T>(...)`. Variadic tail arguments are currently not type-checked.
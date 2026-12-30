# HalfOpen

HalfOpen 0.1.1 is an ISO C11 library providing an owning mutable byte buffer and
a strict UTF-8 codec. It depends one-way on the public installed interface of
Tidemark 0.1.0. The public header includes `<tidemark/memory.h>`, and CMake
requests `Tidemark 0.1.0 EXACT`. There is no fallback to a source tree or
bundled copy.

Version 0.1.1 makes `ho_buffer_append` and `ho_buffer_puts` safe when the source
bytes overlap the buffer's own storage, including when growth moves the buffer.
It excludes JSON escaping, borrowed views, product status/findings, and
product-specific formats.

## Public API

The public header is [`include/halfopen/buffer.h`](include/halfopen/buffer.h) and
the implementation is [`src/buffer.c`](src/buffer.c).

```c
typedef struct ho_buffer {
    char *data;
    size_t len;
    size_t cap;
    tdm_allocator allocator;
} ho_buffer;

bool ho_buffer_init(ho_buffer *buffer, const tdm_allocator *allocator);
void ho_buffer_free(ho_buffer *buffer);
bool ho_buffer_reserve(ho_buffer *buffer, size_t extra);
bool ho_buffer_append(ho_buffer *buffer, const void *bytes, size_t length);
bool ho_buffer_puts(ho_buffer *buffer, const char *text);
bool ho_buffer_putc(ho_buffer *buffer, char byte);
bool ho_buffer_printf(ho_buffer *buffer, const char *format, ...);
const char *ho_buffer_cstr(const ho_buffer *buffer);
bool ho_utf8_encode_one(ho_buffer *buffer, uint32_t codepoint);
bool ho_utf8_decode_one(const unsigned char *bytes, size_t length,
                        size_t *used, uint32_t *codepoint);
bool ho_utf8_valid(const unsigned char *bytes, size_t length);
```

Version macros are `HALFOPEN_VERSION_MAJOR/MINOR/PATCH` = `0/1/1` and
`HALFOPEN_VERSION_STRING` = `"0.1.1"`. The CMake project/package version is
0.1.1; consumers request `HalfOpen 0.1.1 EXACT CONFIG`.

### Semantics summary

- `ho_buffer_init`: a NULL allocator selects Tidemark's default `malloc`/`free`
  seam. A malformed seam or NULL buffer fails. On failure the object is set to
  an all-zero safe state and nothing is allocated. Successful init sets
  `data=NULL`, `len=0`, `cap=0` and stores a by-value normalized seam.
- `ho_buffer_free`: releases `data` through the stored seam and clears every
  field. It is idempotent; free after failed init is safe, and NULL buffer is a
  no-op. The buffer must be re-initialized before further mutation.
- **No implicit copying:** after init, do not bitwise copy or move the struct.
  To move, copy to a temporary and zero the source before further use. There is
  no hidden refcount. Callers must not write `data`, `len`, `cap`, or
  `allocator`, or free `data` directly.
- `ho_buffer_reserve`: ensures `cap >= len + extra + 1`. Overflow or `SIZE_MAX`
  fails without an allocator call or field/byte change. Growth uses
  allocate-new/copy/publish/release-old; failure preserves the old block and all
  fields/bytes. Exact capacities are implementation details.
- `ho_buffer_append`: appends arbitrary bytes, including embedded NULs. Empty
  append ensures the terminator and may allocate initial storage. The source
  may point into this buffer; overlapping bytes are copied to a temporary block
  before growth can publish a new block or release the old one. Any failure,
  including temporary allocation, leaves the buffer unchanged.
- `ho_buffer_puts`: appends a NUL-terminated string using `strlen`. It cannot
  express bytes after an embedded NUL. `text` may point into this buffer and
  inherits append's overlap-safe behavior.
- `ho_buffer_putc`: appends one byte, including `'\0'`.
- `ho_buffer_printf`: uses C11 `vsnprintf` semantics with no product-specific
  formats. A sizing pass happens before allocation or target writes. A negative
  result, output longer than `HO_FORMAT_MAX` (16 MiB), or size/capacity overflow
  fails before allocation. Any failure leaves the buffer byte-for-byte
  unchanged with no leaked temporary block.
- `ho_buffer_cstr`: returns `data` or `""`; it stops at the first embedded NUL.
  Use `data` + `len` for binary content.
- UTF-8 functions perform canonical 1–4 byte encoding and strict decoding,
  rejecting overlong sequences, surrogates, values above U+10FFFF, truncated
  input, and bad continuation bytes. Outputs are written only on success. Empty
  input is valid. No replacement characters, normalization, or locale folding
  are performed.

## Requirements

- ISO C11 compiler and CMake 3.16 or newer.
- An installed **Tidemark 0.1.0** package, discoverable through
  `CMAKE_PREFIX_PATH`.
- Ninja 1.12.0 is used in the documented commands but is not required.

Verified on Windows x86-64 with GCC 15.2.0, CMake 3.29.2, Ninja 1.12.0, and a
Release static build.

## Build, test, and install

First build and install Tidemark 0.1.0 into `<tidemark-prefix>` as described in
its README. Then, from the HalfOpen repository root:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=<tidemark-prefix>
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix <halfopen-prefix>
```

Install without a Tidemark package fails at configure time. A Tidemark version
other than 0.1.0 also fails the exact dependency check.

Installed files are `include/halfopen/buffer.h`, `lib/libHalfOpen.a`, and
`lib/cmake/HalfOpen/{HalfOpenConfig.cmake, HalfOpenConfigVersion.cmake,
HalfOpenTargets.cmake, HalfOpenTargets-release.cmake}`.

## Consuming installed prefixes

```cmake
find_package(HalfOpen 0.1.1 EXACT CONFIG REQUIRED)
target_link_libraries(your_target PRIVATE HalfOpen::HalfOpen)
```

Configure with both prefix locations:

```sh
cmake -S consumers/buffer-consumer -B build-consumer -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="<tidemark-prefix>;<halfopen-prefix>"
cmake --build build-consumer
ctest --test-dir build-consumer --output-on-failure
```

Installing both packages into one prefix and passing that single prefix also
works.

## Tests

CTest registers three tests:

- `halfopen.test`: `tests/test_buffer.c` covers init/free states, reserve and
  overflow, append/puts/putc and embedded NULs, printf success and strong
  failure behavior, UTF-8 validation, and multiple allocation seams.
- `halfopen.regression.self_alias`: `tests/regression-self-alias.c` exercises
  self-append through `puts` and an overlapping `append` with growth and a
  poisoning allocator.
- `halfopen.regression.alias`: `tests/test_alias_regression.c` covers self-puts,
  overlapping growth, no-growth overlap, allocation failures, and poison
  allocators.

Run all tests:

```sh
ctest --test-dir build --output-on-failure
```

Run one test:

```sh
ctest --test-dir build -R '^halfopen\.regression\.alias$' --output-on-failure
```

## Limits

- Only Windows x86-64, GCC 15.2.0, CMake 3.29.2, Ninja 1.12.0, and a Release
  static-library build have been verified. MSVC, Clang, shared libraries, other
  platforms, sanitizers, performance, and concurrent mutation are not verified.
- `HO_FORMAT_MAX` is 16 MiB per formatted addition. A deterministic libc
  internal format-error injection is not included; the implementation checks
  the return value, length, and terminator, and tests cover oversize, allocation
  failure, temporary-block failure, target-growth failure, and invalid
  arguments.
- The struct layout has no cross-compiler or shared-library ABI guarantee. The
  library is a C11 static archive.
- No JSON escaping, borrowed view type, product-specific semantics, or stable
  ABI promise beyond the documented 0.1.1 header is claimed.

## License

No license has been selected for this repository. No `LICENSE` file is included.
Publication makes the source viewable; it does not by itself grant a license to
use, copy, modify, or redistribute it. No third-party code is bundled.

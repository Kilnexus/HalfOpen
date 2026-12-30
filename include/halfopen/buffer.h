/*
 * HalfOpen 0.1.1: owning mutable byte buffer and UTF-8 codec.
 *
 * Public dependency: Tidemark 0.1.0 (tidemark/memory.h / Tidemark::Tidemark).
 * HalfOpen depends on Tidemark; Tidemark does not depend on HalfOpen.
 * No JSON escaping, borrowed view type, product status/findings, platform
 * API or private project header is part of this interface.
 */

#ifndef HALFOPEN_BUFFER_H
#define HALFOPEN_BUFFER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <tidemark/memory.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HALFOPEN_VERSION_MAJOR 0
#define HALFOPEN_VERSION_MINOR 1
#define HALFOPEN_VERSION_PATCH 1
#define HALFOPEN_VERSION_STRING "0.1.1"

/*
 * Maximum byte length of one ho_buffer_printf formatted addition.  Larger
 * results are rejected by the preflight check before any allocation/write.
 * This is a public contract, not a product setting.
 */
#define HO_FORMAT_MAX ((size_t)16777216u)

/*
 * Owning byte buffer.  Field order is data, len, cap, allocator.  The fields
 * are library-managed: callers may read data/len/cap (for example to inspect
 * bytes or pass data to a length-aware consumer) but must not write any field,
 * free data themselves, or inspect object padding/offsets.
 *
 * After a successful ho_buffer_init:
 * - the object must not be copied bitwise (memcpy/struct assignment).  To
 *   transfer ownership, copy the object to a temporary and zero the source
 *   object before further use; the zeroed source can be passed to
 *   ho_buffer_free as a no-op.  There is no hidden reference count and no
 *   move function in this version.
 * - allocator is a by-value copy normalized through
 *   tdm_allocator_normalize; allocator.context remains caller-owned and must
 *   stay valid for the whole lifetime of the buffer.
 * - ho_buffer_free is idempotent, releases owned data through allocator, then
 *   clears all fields (including allocator).  A buffer must be initialized
 *   again before further mutations; free after failed init is safe.
 *
 * Initialized empty state: data==NULL, len==0, cap==0.  After any successful
 * mutation that leaves data != NULL, data[len] == '\0'; len counts payload
 * bytes (including embedded NULs) and excludes that terminator.  cap is the
 * byte capacity including terminator space.  ho_buffer_cstr() returns a
 * non-NULL empty string when data is NULL, but a C-string view stops at the
 * first embedded NUL; use data+len for binary content.
 */
typedef struct ho_buffer {
    char *data;
    size_t len;
    size_t cap;
    tdm_allocator allocator;
} ho_buffer;

/*
 * Initialize an uninitialized buffer.  allocator == NULL selects Tidemark's
 * default malloc/free seam; a non-NULL allocator must be normalizable
 * (both callbacks non-NULL).  Returns false for buffer == NULL or a malformed
 * seam.  On any failure *buffer is set to a safe all-zero state and no
 * allocation is attempted; on success data/len/cap are NULL/0/0 and no
 * memory is allocated.  init must not be called on an already initialized
 * buffer without first calling ho_buffer_free.
 */
bool ho_buffer_init(ho_buffer *buffer, const tdm_allocator *allocator);

/*
 * Release owned storage through the stored seam and clear every field.
 * Idempotent; buffer == NULL is a no-op.  Passing a non-zeroed uninitialized
 * or corrupted object is a caller error.  A freed buffer must be initialized
 * again before mutation.
 */
void ho_buffer_free(ho_buffer *buffer);

/*
 * Ensure capacity for at least len + extra + 1 bytes.  Overflow of
 * len + extra + 1 is rejected without invoking the allocator or changing
 * any field/byte.  Growth uses the stored seam (allocate new storage, copy
 * old bytes, publish, then release the old block); initial capacity is 128
 * bytes and growth doubles until sufficient, or falls back to the exact need
 * when doubling would overflow.  Exact cap values are implementation
 * details, not a stable contract.  Returns false on invalid state,
 * overflow or allocation failure, leaving the whole buffer unchanged; on
 * success it returns true with data != NULL, data[len] == '\0', and
 * cap > len.  An empty initialized buffer has data == NULL.
 */
bool ho_buffer_reserve(ho_buffer *buffer, size_t extra);

/*
 * Append length arbitrary bytes.  length == 0 with bytes == NULL is valid
 * and, like any empty append, ensures the NUL
 * terminator and may allocate initial storage; if bytes != NULL and length
 * is nonzero the bytes are copied verbatim (embedded NULs are ordinary
 * payload, bounded by len).  bytes MAY point into this buffer's own data
 * (self-append, a substring, or the result of ho_buffer_cstr): overlapping
 * source bytes are copied to a temporary block through the stored seam
 * before reserve can publish a new block or release the old one, so growth
 * cannot invalidate the source and no overlapping memcpy is performed.
 * On any failure (invalid buffer/argument, overflow or allocation failure,
 * including temporary-block failure) data/len/cap, all bytes and the
 * data[len] terminator remain exactly as before the call and any temporary
 * block is released.  On success len += length and data[len] == '\0'.  No
 * byte after len is part of the published content.
 */
bool ho_buffer_append(ho_buffer *buffer, const void *bytes, size_t length);

/*
 * Append a NUL-terminated C string using strlen.  text may point into this
 * buffer's own data (for example ho_buffer_cstr(buffer)); it inherits
 * ho_buffer_append's overlap-safe temporary-copy behavior.  This API cannot
 * express bytes after an embedded NUL; use ho_buffer_append for binary
 * content.  text == NULL fails unchanged.  Empty text behaves like an empty
 * append (may allocate initial storage, ensures terminator).  Returns false
 * on failure with the whole buffer unchanged and temporary storage released.
 */
bool ho_buffer_puts(ho_buffer *buffer, const char *text);

/*
 * Append exactly one byte (any byte value, including '\0', becomes payload).
 * Returns false on invalid buffer or allocation failure with the whole
 * buffer unchanged.
 */
bool ho_buffer_putc(ho_buffer *buffer, char byte);

/*
 * Append a formatted string.  Uses only C11 <stdarg.h>/<stdio.h> vsnprintf
 * semantics; no product-specific format, status/name lookup, JSON, findings
 * or platform meaning.  Format results are locale-dependent and untrusted
 * format strings remain the caller's responsibility.
 *
 * Preflight (before any allocation or target write): a sizing pass computes
 * the required byte length.  Negative/error sizing, a length greater than
 * HO_FORMAT_MAX, or a length/capacity overflow is rejected immediately with
 * the buffer unchanged and no allocation.  For a nonempty result the
 * formatted text is built in a temporary block from the stored seam and only
 * then reserved/copied into the target; the temporary block is released on
 * every path.  Empty formatted output uses the empty-append semantics
 * (ensure terminator, possibly allocate initial storage).
 *
 * Failure guarantee: on ANY failure (invalid buffer/format, sizing/formatting
 * error or truncation, oversize result, allocation failure, target-growth
 * failure) data, len, cap, every capacity byte and the data[len] terminator
 * remain exactly as before the call; no partial formatted bytes, no lost old
 * block, and no leaked temporary block.  Success publishes the complete
 * formatted bytes, advances len, and writes data[len] == '\0'.
 */
bool ho_buffer_printf(ho_buffer *buffer, const char *format, ...);

/*
 * Return a C-string view: buffer->data when non-NULL, otherwise "".  Does not
 * allocate or modify the buffer.  The view stops at the first embedded NUL;
 * use data/len for binary content.  The returned pointer is valid until the
 * next mutation, free or move of this buffer.
 */
const char *ho_buffer_cstr(const ho_buffer *buffer);

/*
 * UTF-8 codec.  No normalization, case folding, replacement characters,
 * JSON escaping or locale translation is performed.
 *
 * ho_utf8_encode_one appends the canonical UTF-8 encoding of codepoint
 * (1-4 bytes; U+0000 becomes one embedded NUL byte).  Surrogate values and
 * values above U+10FFFF are rejected.  On any failure the buffer is
 * unchanged.
 *
 * ho_utf8_decode_one reads exactly one code point.  It rejects empty/NULL
 * input, truncated sequences, overlong encodings, surrogate values, values
 * above U+10FFFF and invalid continuation bytes.  *used and *codepoint are
 * written only on success; they are untouched on failure.
 *
 * ho_utf8_valid checks a complete byte sequence.  An empty sequence is valid
 * (including bytes==NULL, length==0); NULL with length>0 and any invalid
 * sequence are invalid.  No U+FFFD replacement is performed.
 */
bool ho_utf8_encode_one(ho_buffer *buffer, uint32_t codepoint);
bool ho_utf8_decode_one(const unsigned char *bytes, size_t length,
                        size_t *used, uint32_t *codepoint);
bool ho_utf8_valid(const unsigned char *bytes, size_t length);

#ifdef __cplusplus
}
#endif

#endif /* HALFOPEN_BUFFER_H */

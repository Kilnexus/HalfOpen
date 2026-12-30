#include "halfopen/buffer.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int ho_state_valid(const ho_buffer *buffer)
{
    if (buffer == NULL) return 0;
    if (buffer->allocator.allocate == NULL ||
        buffer->allocator.deallocate == NULL) return 0;
    if (buffer->data == NULL) {
        return buffer->len == 0 && buffer->cap == 0;
    }
    return buffer->cap > 0 && buffer->len < buffer->cap;
}

static void ho_zero(ho_buffer *buffer)
{
    memset(buffer, 0, sizeof *buffer);
}

static int ho_source_overlaps(const ho_buffer *buffer, const void *bytes,
                              size_t length)
{
    if (buffer->data == NULL || buffer->cap == 0u ||
        bytes == NULL || length == 0u) {
        return 0;
    }
    uintptr_t buffer_start = (uintptr_t)(const void *)buffer->data;
    uintptr_t source_start = (uintptr_t)bytes;
    if (source_start >= buffer_start) {
        return (source_start - buffer_start) < (uintptr_t)buffer->cap;
    }
    if (source_start > UINTPTR_MAX - (uintptr_t)length) return 0;
    return source_start + (uintptr_t)length > buffer_start;
}

bool ho_buffer_init(ho_buffer *buffer, const tdm_allocator *allocator)
{
    if (buffer == NULL) return false;
    ho_zero(buffer);
    if (!tdm_allocator_normalize(allocator, &buffer->allocator)) {
        ho_zero(buffer);
        return false;
    }
    return true;
}

void ho_buffer_free(ho_buffer *buffer)
{
    if (buffer == NULL) return;
    if (buffer->data != NULL && buffer->allocator.deallocate != NULL) {
        tdm_deallocate(&buffer->allocator, buffer->data);
    }
    ho_zero(buffer);
}

bool ho_buffer_reserve(ho_buffer *buffer, size_t extra)
{
    if (!ho_state_valid(buffer)) return false;
    if (buffer->len == SIZE_MAX) return false;
    if (extra > SIZE_MAX - buffer->len - 1u) return false;

    size_t need = buffer->len + extra + 1u;
    if (need <= buffer->cap) return true;

    size_t new_cap = buffer->cap ? buffer->cap : (size_t)128u;
    while (new_cap < need) {
        if (new_cap > SIZE_MAX / 2u) {
            new_cap = need;
            break;
        }
        new_cap *= 2u;
    }

    char *fresh = (char *)tdm_allocate(&buffer->allocator, new_cap);
    if (fresh == NULL) return false;
    if (buffer->len > 0) memcpy(fresh, buffer->data, buffer->len);
    fresh[buffer->len] = '\0';

    char *old = buffer->data;
    buffer->data = fresh;
    buffer->cap = new_cap;
    if (old != NULL) tdm_deallocate(&buffer->allocator, old);
    return true;
}

bool ho_buffer_append(ho_buffer *buffer, const void *bytes, size_t length)
{
    if (!ho_state_valid(buffer)) return false;
    if (length != 0 && bytes == NULL) return false;
    if (buffer->len == SIZE_MAX ||
        length > SIZE_MAX - buffer->len - 1u) {
        return false;
    }

    /*
     * bytes may point into this buffer's own allocation (self-append or an
     * overlapping substring).  reserve may publish a new block and release
     * the old one, so preserve the source bytes in a temporary block first.
     * The temporary block is released on every path and the target buffer is
     * untouched until reserve succeeds.
     */
    if (length != 0u && ho_source_overlaps(buffer, bytes, length)) {
        char *temporary = (char *)tdm_allocate(&buffer->allocator, length);
        if (temporary == NULL) return false;
        memcpy(temporary, bytes, length);
        if (!ho_buffer_reserve(buffer, length)) {
            tdm_deallocate(&buffer->allocator, temporary);
            return false;
        }
        memcpy(buffer->data + buffer->len, temporary, length);
        buffer->len += length;
        buffer->data[buffer->len] = '\0';
        tdm_deallocate(&buffer->allocator, temporary);
        return true;
    }

    if (!ho_buffer_reserve(buffer, length)) return false;
    if (length != 0) memcpy(buffer->data + buffer->len, bytes, length);
    buffer->len += length;
    buffer->data[buffer->len] = '\0';
    return true;
}

bool ho_buffer_puts(ho_buffer *buffer, const char *text)
{
    if (text == NULL || !ho_state_valid(buffer)) return false;
    return ho_buffer_append(buffer, text, strlen(text));
}

bool ho_buffer_putc(ho_buffer *buffer, char byte)
{
    if (!ho_state_valid(buffer)) return false;
    return ho_buffer_append(buffer, &byte, (size_t)1u);
}

bool ho_buffer_printf(ho_buffer *buffer, const char *format, ...)
{
    if (!ho_state_valid(buffer) || format == NULL) return false;

    va_list args;
    va_start(args, format);
    va_list measure;
    va_copy(measure, args);
    int needed = vsnprintf(NULL, 0, format, measure);
    va_end(measure);
    if (needed < 0) {
        va_end(args);
        return false;
    }

    size_t length = (size_t)needed;
    if (length == SIZE_MAX || length > HO_FORMAT_MAX ||
        buffer->len == SIZE_MAX ||
        length > SIZE_MAX - buffer->len - 1u) {
        va_end(args);
        return false;
    }

    if (length == 0) {
        int ok = ho_buffer_reserve(buffer, 0u);
        va_end(args);
        return ok != 0;
    }

    char *temporary = (char *)tdm_allocate(&buffer->allocator, length + 1u);
    if (temporary == NULL) {
        va_end(args);
        return false;
    }

    int written = vsnprintf(temporary, length + 1u, format, args);
    va_end(args);
    if (written < 0 || (size_t)written != length || temporary[length] != '\0') {
        tdm_deallocate(&buffer->allocator, temporary);
        return false;
    }

    if (!ho_buffer_reserve(buffer, length)) {
        tdm_deallocate(&buffer->allocator, temporary);
        return false;
    }

    memcpy(buffer->data + buffer->len, temporary, length);
    buffer->len += length;
    buffer->data[buffer->len] = '\0';
    tdm_deallocate(&buffer->allocator, temporary);
    return true;
}

const char *ho_buffer_cstr(const ho_buffer *buffer)
{
    return (buffer != NULL && buffer->data != NULL) ? buffer->data : "";
}

bool ho_utf8_encode_one(ho_buffer *buffer, uint32_t codepoint)
{
    unsigned char bytes[4];
    size_t n;

    if (!ho_state_valid(buffer)) return false;
    if (codepoint <= 0x7Fu) {
        bytes[0] = (unsigned char)codepoint;
        n = 1u;
    } else if (codepoint <= 0x7FFu) {
        bytes[0] = (unsigned char)(0xC0u | (codepoint >> 6));
        bytes[1] = (unsigned char)(0x80u | (codepoint & 0x3Fu));
        n = 2u;
    } else if (codepoint <= 0xFFFFu) {
        if (codepoint >= 0xD800u && codepoint <= 0xDFFFu) return false;
        bytes[0] = (unsigned char)(0xE0u | (codepoint >> 12));
        bytes[1] = (unsigned char)(0x80u | ((codepoint >> 6) & 0x3Fu));
        bytes[2] = (unsigned char)(0x80u | (codepoint & 0x3Fu));
        n = 3u;
    } else if (codepoint <= 0x10FFFFu) {
        bytes[0] = (unsigned char)(0xF0u | (codepoint >> 18));
        bytes[1] = (unsigned char)(0x80u | ((codepoint >> 12) & 0x3Fu));
        bytes[2] = (unsigned char)(0x80u | ((codepoint >> 6) & 0x3Fu));
        bytes[3] = (unsigned char)(0x80u | (codepoint & 0x3Fu));
        n = 4u;
    } else {
        return false;
    }
    return ho_buffer_append(buffer, bytes, n);
}

bool ho_utf8_decode_one(const unsigned char *bytes, size_t length,
                        size_t *used, uint32_t *codepoint)
{
    if (bytes == NULL || used == NULL || codepoint == NULL || length == 0) {
        return false;
    }

    unsigned char lead = bytes[0];
    if (lead < 0x80u) {
        *used = 1u;
        *codepoint = (uint32_t)lead;
        return true;
    }

    size_t n;
    uint32_t value;
    uint32_t minimum;
    if ((lead & 0xE0u) == 0xC0u) {
        n = 2u;
        value = (uint32_t)(lead & 0x1Fu);
        minimum = 0x80u;
    } else if ((lead & 0xF0u) == 0xE0u) {
        n = 3u;
        value = (uint32_t)(lead & 0x0Fu);
        minimum = 0x800u;
    } else if ((lead & 0xF8u) == 0xF0u) {
        n = 4u;
        value = (uint32_t)(lead & 0x07u);
        minimum = 0x10000u;
    } else {
        return false;
    }
    if (length < n) return false;
    for (size_t i = 1u; i < n; ++i) {
        unsigned char continuation = bytes[i];
        if ((continuation & 0xC0u) != 0x80u) return false;
        value = (value << 6) | (uint32_t)(continuation & 0x3Fu);
    }
    if (value < minimum || value > 0x10FFFFu ||
        (value >= 0xD800u && value <= 0xDFFFu)) {
        return false;
    }
    *used = n;
    *codepoint = value;
    return true;
}

bool ho_utf8_valid(const unsigned char *bytes, size_t length)
{
    if (bytes == NULL) return length == 0;
    size_t pos = 0u;
    while (pos < length) {
        size_t used = 0u;
        uint32_t codepoint = 0u;
        if (!ho_utf8_decode_one(bytes + pos, length - pos, &used, &codepoint) ||
            used == 0u) {
            return false;
        }
        pos += used;
    }
    return true;
}

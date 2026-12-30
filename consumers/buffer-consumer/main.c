#include <halfopen/buffer.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks = 0;
static int failures = 0;

#define CHECK(condition) do {                                                 \
    ++checks;                                                                 \
    if (!(condition)) {                                                       \
        ++failures;                                                           \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);  \
    }                                                                         \
} while (0)

typedef struct consumer_allocator {
    int allocations;
    int deallocations;
} consumer_allocator;

static void *consumer_allocate(void *context, size_t size)
{
    consumer_allocator *counts = (consumer_allocator *)context;
    ++counts->allocations;
    return malloc(size);
}

static void consumer_deallocate(void *context, void *memory)
{
    consumer_allocator *counts = (consumer_allocator *)context;
    ++counts->deallocations;
    free(memory);
}

int main(void)
{
    CHECK(HALFOPEN_VERSION_MAJOR == 0);
    CHECK(HALFOPEN_VERSION_MINOR == 1);
    CHECK(HALFOPEN_VERSION_PATCH == 1);
    CHECK(strcmp(HALFOPEN_VERSION_STRING, "0.1.1") == 0);

    ho_buffer buffer;
    CHECK(ho_buffer_init(&buffer, NULL));
    CHECK(strcmp(ho_buffer_cstr(&buffer), "") == 0);
    CHECK(ho_buffer_append(&buffer, "abc", 3u));
    CHECK(ho_buffer_printf(&buffer, ":%d", 7));
    CHECK(buffer.len == 5u);
    CHECK(buffer.data != NULL && strcmp(buffer.data, "abc:7") == 0);
    CHECK(buffer.data[buffer.len] == '\0');

    static const unsigned char binary[] = {'x', 0u, 'y'};
    CHECK(ho_buffer_append(&buffer, binary, sizeof binary));
    CHECK(buffer.len == 8u);
    CHECK(buffer.data[5] == 'x' && buffer.data[6] == '\0' &&
          buffer.data[7] == 'y' && buffer.data[8] == '\0');
    ho_buffer_free(&buffer);
    CHECK(buffer.data == NULL && buffer.len == 0u && buffer.cap == 0u);
    ho_buffer_free(&buffer);

    consumer_allocator counts = {0};
    tdm_allocator requested = {&counts, consumer_allocate, consumer_deallocate};
    ho_buffer custom;
    CHECK(ho_buffer_init(&custom, &requested));
    CHECK(ho_buffer_printf(&custom, "%s=%d", "answer", 42));
    CHECK(strcmp(ho_buffer_cstr(&custom), "answer=42") == 0);
    CHECK(counts.allocations == 2);
    CHECK(counts.deallocations == 1);
    ho_buffer_free(&custom);
    CHECK(counts.deallocations == 2);
    CHECK(counts.allocations == counts.deallocations);

    static const unsigned char good[] = {0xE2u, 0x82u, 0xACu};
    CHECK(ho_utf8_valid(good, sizeof good));
    CHECK(!ho_utf8_valid((const unsigned char *)"\xC0\x80", 2u));
    CHECK(ho_utf8_valid(NULL, 0u));
    CHECK(ho_buffer_init(&buffer, NULL));
    CHECK(ho_utf8_encode_one(&buffer, 0x20ACu));
    CHECK(buffer.len == 3u && memcmp(buffer.data, good, 3u) == 0);
    size_t used = 0u;
    uint32_t codepoint = 0u;
    CHECK(ho_utf8_decode_one(good, sizeof good, &used, &codepoint));
    CHECK(used == 3u && codepoint == 0x20ACu);
    ho_buffer_free(&buffer);

    printf("HALFOPEN_CONSUMER version=0.1.1 checks=%d failures=%d\n",
           checks, failures);
    return failures ? 1 : 0;
}

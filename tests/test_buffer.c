#include <halfopen/buffer.h>

#include <stddef.h>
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

typedef struct test_allocator_state {
    int allocations;
    int failed_allocations;
    int deallocations;
    int fail_on_alloc;
    size_t allocation_limit;
    size_t last_size;
    void *last_freed;
} test_allocator_state;

static void *test_allocate(void *context, size_t size)
{
    test_allocator_state *state = (test_allocator_state *)context;

    ++state->allocations;
    state->last_size = size;
    if (state->fail_on_alloc > 0 &&
        state->allocations == state->fail_on_alloc) {
        ++state->failed_allocations;
        return NULL;
    }
    if (state->allocation_limit != 0u &&
        size > state->allocation_limit) {
        ++state->failed_allocations;
        return NULL;
    }
    return malloc(size);
}

static void test_deallocate(void *context, void *memory)
{
    test_allocator_state *state = (test_allocator_state *)context;

    ++state->deallocations;
    state->last_freed = memory;
    free(memory);
}

static tdm_allocator make_seam(test_allocator_state *state)
{
    tdm_allocator seam;
    seam.context = state;
    seam.allocate = test_allocate;
    seam.deallocate = test_deallocate;
    return seam;
}

typedef struct buffer_image {
    char *data;
    size_t len;
    size_t cap;
    tdm_allocator allocator;
    unsigned char *bytes;
} buffer_image;

static void image_take(const ho_buffer *buffer, buffer_image *image)
{
    memset(image, 0, sizeof *image);
    image->data = buffer->data;
    image->len = buffer->len;
    image->cap = buffer->cap;
    image->allocator = buffer->allocator;
    if (buffer->cap > 0u) {
        image->bytes = (unsigned char *)malloc(buffer->cap);
        if (image->bytes != NULL && buffer->data != NULL) {
            memcpy(image->bytes, buffer->data, buffer->cap);
        }
    }
}

static int image_matches(const ho_buffer *buffer, const buffer_image *image)
{
    if (buffer->data != image->data || buffer->len != image->len ||
        buffer->cap != image->cap) {
        return 0;
    }
    if (buffer->allocator.context != image->allocator.context ||
        buffer->allocator.allocate != image->allocator.allocate ||
        buffer->allocator.deallocate != image->allocator.deallocate) {
        return 0;
    }
    if (image->cap > 0u && image->bytes != NULL) {
        return memcmp(buffer->data, image->bytes, image->cap) == 0;
    }
    return 1;
}

static void image_free(buffer_image *image)
{
    free(image->bytes);
    image->bytes = NULL;
}

static int buffer_equals(const ho_buffer *buffer, const char *expected,
                         size_t expected_len)
{
    if (buffer->len != expected_len) return 0;
    if (expected_len == 0u) return buffer->data == NULL || buffer->data[0] == '\0';
    return buffer->data != NULL &&
           memcmp(buffer->data, expected, expected_len) == 0 &&
           buffer->data[expected_len] == '\0';
}

#define CHECK_PRINTF(fmt, ...) do {                                           \
    ho_buffer printf_buffer;                                                  \
    char printf_expected[1024];                                               \
    int printf_expected_len = snprintf(printf_expected,                       \
                                       sizeof printf_expected, fmt,           \
                                       __VA_ARGS__);                          \
    CHECK(printf_expected_len >= 0 &&                                         \
          (size_t)printf_expected_len < sizeof printf_expected);              \
    CHECK(ho_buffer_init(&printf_buffer, NULL));                              \
    CHECK(ho_buffer_printf(&printf_buffer, fmt, __VA_ARGS__));                \
    CHECK(buffer_equals(&printf_buffer, printf_expected,                      \
                        (size_t)printf_expected_len));                        \
    ho_buffer_free(&printf_buffer);                                           \
} while (0)

static void test_init_free_states(void)
{
    ho_buffer buffer;
    tdm_allocator malformed_allocate = {NULL, test_allocate, NULL};
    tdm_allocator malformed_deallocate = {NULL, NULL, test_deallocate};

    CHECK(!ho_buffer_init(NULL, NULL));

    memset(&buffer, 0xA5, sizeof buffer);
    CHECK(!ho_buffer_init(&buffer, &malformed_allocate));
    CHECK(buffer.data == NULL && buffer.len == 0u && buffer.cap == 0u);
    CHECK(buffer.allocator.context == NULL);
    CHECK(buffer.allocator.allocate == NULL);
    CHECK(buffer.allocator.deallocate == NULL);
    ho_buffer_free(&buffer);
    ho_buffer_free(NULL);

    memset(&buffer, 0xA5, sizeof buffer);
    CHECK(!ho_buffer_init(&buffer, &malformed_deallocate));
    CHECK(buffer.data == NULL && buffer.len == 0u && buffer.cap == 0u);
    CHECK(buffer.allocator.allocate == NULL &&
          buffer.allocator.deallocate == NULL);
    ho_buffer_free(&buffer);

    CHECK(ho_buffer_init(&buffer, NULL));
    CHECK(buffer.data == NULL && buffer.len == 0u && buffer.cap == 0u);
    CHECK(buffer.allocator.context == NULL);
    CHECK(buffer.allocator.allocate != NULL);
    CHECK(buffer.allocator.deallocate != NULL);
    CHECK(strcmp(ho_buffer_cstr(&buffer), "") == 0);
    ho_buffer_free(&buffer);
    CHECK(buffer.data == NULL && buffer.len == 0u && buffer.cap == 0u);
    CHECK(buffer.allocator.allocate == NULL &&
          buffer.allocator.deallocate == NULL);
    ho_buffer_free(&buffer);
    CHECK(strcmp(ho_buffer_cstr(&buffer), "") == 0);

    ho_buffer zero;
    memset(&zero, 0, sizeof zero);
    CHECK(!ho_buffer_reserve(&zero, 1u));
    CHECK(!ho_buffer_append(&zero, "x", 1u));
    CHECK(!ho_buffer_puts(&zero, ""));
    CHECK(!ho_buffer_putc(&zero, 'x'));
    CHECK(!ho_buffer_printf(&zero, "%s", "x"));
    CHECK(zero.data == NULL && zero.len == 0u && zero.cap == 0u);
    CHECK(zero.allocator.allocate == NULL && zero.allocator.deallocate == NULL);
    CHECK(strcmp(ho_buffer_cstr(&zero), "") == 0);

    test_allocator_state state = {0};
    tdm_allocator seam = make_seam(&state);
    CHECK(ho_buffer_init(&buffer, &seam));
    CHECK(buffer.allocator.context == &state);
    CHECK(buffer.allocator.allocate == test_allocate);
    CHECK(buffer.allocator.deallocate == test_deallocate);
    CHECK(ho_buffer_append(&buffer, "abc", 3u));
    CHECK(state.allocations == 1 && state.deallocations == 0);
    char *owned = buffer.data;
    CHECK(owned != NULL);
    ho_buffer_free(&buffer);
    CHECK(state.deallocations == 1 && state.last_freed == owned);
    CHECK(buffer.data == NULL && buffer.len == 0u && buffer.cap == 0u);
    ho_buffer_free(&buffer);
    CHECK(state.deallocations == 1);

    CHECK(ho_buffer_init(&buffer, &seam));
    CHECK(ho_buffer_append(&buffer, "again", 5u));
    char *owned_again = buffer.data;
    CHECK(owned_again != NULL);
    ho_buffer_free(&buffer);
    CHECK(state.allocations == 2 && state.deallocations == 2);
    CHECK(state.last_freed == owned_again);

    test_allocator_state move_state = {0};
    tdm_allocator move_seam = make_seam(&move_state);
    CHECK(ho_buffer_init(&buffer, &move_seam));
    CHECK(ho_buffer_append(&buffer, "move", 4u));
    ho_buffer moved = buffer;
    memset(&buffer, 0, sizeof buffer);
    CHECK(moved.data != NULL && moved.len == 4u);
    ho_buffer_free(&moved);
    CHECK(move_state.allocations == 1 && move_state.deallocations == 1);
    ho_buffer_free(&buffer);
    CHECK(move_state.deallocations == 1);
    CHECK(strcmp(ho_buffer_cstr(&buffer), "") == 0);
}

static void test_reserve_growth_and_overflow(void)
{
    ho_buffer buffer;
    CHECK(ho_buffer_init(&buffer, NULL));
    CHECK(ho_buffer_reserve(&buffer, 0u));
    CHECK(buffer.data != NULL && buffer.len == 0u && buffer.cap >= 1u);
    CHECK(buffer.data[0] == '\0');

    unsigned char expected[512];
    size_t expected_len = 0u;
    memset(expected, 'A', 127u);
    CHECK(ho_buffer_append(&buffer, expected, 127u));
    expected_len = 127u;
    CHECK(buffer_equals(&buffer, (const char *)expected, expected_len));
    CHECK(ho_buffer_append(&buffer, "B", 1u));
    expected[expected_len++] = 'B';
    CHECK(buffer_equals(&buffer, (const char *)expected, expected_len));
    memset(expected + expected_len, 'C', 200u);
    CHECK(ho_buffer_append(&buffer, expected + expected_len, 200u));
    expected_len += 200u;
    CHECK(buffer_equals(&buffer, (const char *)expected, expected_len));
    CHECK(buffer.cap >= expected_len + 1u);
    ho_buffer_free(&buffer);

    test_allocator_state state = {0};
    tdm_allocator seam = make_seam(&state);
    CHECK(ho_buffer_init(&buffer, &seam));
    CHECK(ho_buffer_reserve(&buffer, 0u));
    CHECK(state.allocations == 1 && state.deallocations == 0);
    CHECK(buffer.data != NULL && buffer.cap >= 1u);
    char *first_block = buffer.data;
    CHECK(ho_buffer_append(&buffer, expected, 200u));
    CHECK(state.allocations == 2 && state.deallocations == 1);
    CHECK(state.last_freed == first_block);
    CHECK(buffer_equals(&buffer, (const char *)expected, 200u));

    buffer_image image;
    image_take(&buffer, &image);
    int deallocs_before = state.deallocations;
    state.fail_on_alloc = state.allocations + 1;
    CHECK(!ho_buffer_reserve(&buffer, 10000u));
    CHECK(image_matches(&buffer, &image));
    CHECK(state.deallocations == deallocs_before);
    state.fail_on_alloc = 0;
    image_free(&image);
    CHECK(ho_buffer_reserve(&buffer, 10000u));
    CHECK(buffer.cap >= buffer.len + 10000u + 1u);
    ho_buffer_free(&buffer);
    CHECK(state.allocations == state.deallocations + state.failed_allocations);

    test_allocator_state overflow_state = {0};
    tdm_allocator overflow_seam = make_seam(&overflow_state);
    CHECK(ho_buffer_init(&buffer, &overflow_seam));
    CHECK(ho_buffer_append(&buffer, "seed", 4u));
    int allocs_before = overflow_state.allocations;
    int deallocs_before2 = overflow_state.deallocations;
    image_take(&buffer, &image);
    CHECK(!ho_buffer_reserve(&buffer, SIZE_MAX));
    CHECK(overflow_state.allocations == allocs_before);
    CHECK(overflow_state.deallocations == deallocs_before2);
    CHECK(image_matches(&buffer, &image));
    image_free(&image);
    ho_buffer_free(&buffer);

    test_allocator_state huge_state = {0};
    huge_state.allocation_limit = (size_t)1024u * 1024u;
    tdm_allocator huge_seam = make_seam(&huge_state);
    CHECK(ho_buffer_init(&buffer, &huge_seam));
    image_take(&buffer, &image);
    CHECK(!ho_buffer_reserve(&buffer, SIZE_MAX - 1u));
    CHECK(huge_state.allocations == 1);
    CHECK(huge_state.last_size == SIZE_MAX);
    CHECK(huge_state.deallocations == 0);
    CHECK(image_matches(&buffer, &image));
    image_free(&image);
    ho_buffer_free(&buffer);
}

static void test_append_puts_putc_and_nul(void)
{
    static const unsigned char binary[] = {'A', 0u, 'B', 0u, 'C'};
    ho_buffer buffer;

    CHECK(ho_buffer_init(&buffer, NULL));
    CHECK(ho_buffer_append(&buffer, NULL, 0u));
    CHECK(buffer.data != NULL && buffer.len == 0u && buffer.cap > 0u);
    CHECK(buffer.data[0] == '\0');
    CHECK(ho_buffer_puts(&buffer, ""));
    CHECK(buffer.len == 0u && buffer.data[0] == '\0');
    CHECK(strcmp(ho_buffer_cstr(&buffer), "") == 0);
    CHECK(!ho_buffer_append(&buffer, NULL, 1u));
    CHECK(buffer_equals(&buffer, "", 0u));
    CHECK(!ho_buffer_puts(&buffer, NULL));
    CHECK(buffer_equals(&buffer, "", 0u));

    CHECK(ho_buffer_append(&buffer, binary, sizeof binary));
    CHECK(buffer.len == sizeof binary);
    CHECK(memcmp(buffer.data, binary, sizeof binary) == 0);
    CHECK(buffer.data[buffer.len] == '\0');
    CHECK(strcmp(ho_buffer_cstr(&buffer), "A") == 0);

    CHECK(ho_buffer_putc(&buffer, '\0'));
    CHECK(buffer.len == sizeof binary + 1u);
    CHECK(buffer.data[sizeof binary] == '\0');
    CHECK(buffer.data[buffer.len] == '\0');
    CHECK(ho_buffer_putc(&buffer, 'Z'));
    CHECK(buffer.len == sizeof binary + 2u);
    CHECK(buffer.data[buffer.len - 1u] == 'Z');
    CHECK(buffer.data[buffer.len] == '\0');

    size_t before = buffer.len;
    CHECK(ho_buffer_puts(&buffer, "x\0y"));
    CHECK(buffer.len == before + 1u);
    CHECK(buffer.data[before] == 'x');
    CHECK(buffer.data[before + 1u] == '\0');
    CHECK(buffer.data[buffer.len] == '\0');
    ho_buffer_free(&buffer);

    test_allocator_state empty_state = {0};
    tdm_allocator empty_seam = make_seam(&empty_state);
    CHECK(ho_buffer_init(&buffer, &empty_seam));
    empty_state.fail_on_alloc = empty_state.allocations + 1;
    buffer_image empty_image;
    image_take(&buffer, &empty_image);
    CHECK(!ho_buffer_append(&buffer, NULL, 0u));
    CHECK(image_matches(&buffer, &empty_image));
    CHECK(empty_state.allocations == 1 && empty_state.deallocations == 0);
    image_free(&empty_image);
    empty_state.fail_on_alloc = 0;
    CHECK(ho_buffer_append(&buffer, NULL, 0u));
    CHECK(buffer.data != NULL && buffer.len == 0u);
    ho_buffer_free(&buffer);

    test_allocator_state growth_state = {0};
    tdm_allocator growth_seam = make_seam(&growth_state);
    CHECK(ho_buffer_init(&buffer, &growth_seam));
    char block[127];
    memset(block, 'x', sizeof block);
    CHECK(ho_buffer_append(&buffer, block, sizeof block));
    buffer_image growth_image;
    image_take(&buffer, &growth_image);
    int frees_before = growth_state.deallocations;
    growth_state.fail_on_alloc = growth_state.allocations + 1;
    CHECK(!ho_buffer_putc(&buffer, 'y'));
    CHECK(image_matches(&buffer, &growth_image));
    CHECK(growth_state.deallocations == frees_before);
    image_free(&growth_image);
    growth_state.fail_on_alloc = 0;
    CHECK(ho_buffer_putc(&buffer, 'y'));
    CHECK(buffer.len == 128u && buffer.data[127] == 'y' &&
          buffer.data[128] == '\0');
    ho_buffer_free(&buffer);
    CHECK(growth_state.allocations ==
          growth_state.deallocations + growth_state.failed_allocations);
}

static void test_printf_success(void)
{
    ho_buffer buffer;
    buffer_image image;
    CHECK(ho_buffer_init(&buffer, NULL));
    CHECK(ho_buffer_printf(&buffer, "hello"));
    CHECK(buffer_equals(&buffer, "hello", 5u));
    ho_buffer_free(&buffer);

    CHECK_PRINTF("%d", -42);
    CHECK_PRINTF("%s", "abc");
    CHECK_PRINTF("%08d/%s/%x", 42, "abc", 255u);
    CHECK_PRINTF("%-6s|%+d|%%", "xy", 7);
    CHECK_PRINTF("%*.*s", 8, 3, "abcdef");
    CHECK_PRINTF("%c", 'Q');
    CHECK_PRINTF("%.3f", 1.25);

    CHECK(ho_buffer_init(&buffer, NULL));
    CHECK(ho_buffer_printf(&buffer, ""));
    CHECK(buffer.data != NULL && buffer.len == 0u && buffer.data[0] == '\0');
    CHECK(ho_buffer_printf(&buffer, "%s", ""));
    CHECK(buffer.len == 0u && buffer.data[0] == '\0');
    CHECK(ho_buffer_printf(&buffer, "%s", "tail"));
    CHECK(buffer_equals(&buffer, "tail", 4u));
    ho_buffer_free(&buffer);

    CHECK(ho_buffer_init(&buffer, NULL));
    CHECK(ho_buffer_append(&buffer, "prefix", 6u));
    size_t before = buffer.len;
    CHECK(ho_buffer_printf(&buffer, "%c", 0));
    CHECK(buffer.len == before + 1u);
    CHECK(buffer.data[before] == '\0');
    CHECK(buffer.data[buffer.len] == '\0');
    CHECK(strcmp(ho_buffer_cstr(&buffer), "prefix") == 0);
    CHECK(ho_buffer_printf(&buffer, "X"));
    CHECK(buffer.data[buffer.len] == '\0');
    CHECK(memcmp(buffer.data, "prefix", 6u) == 0);
    CHECK(buffer.data[before + 1u] == 'X');
    ho_buffer_free(&buffer);

    static const int widths[] = {1, 126, 127, 128, 129, 1000};
    for (size_t i = 0u; i < sizeof widths / sizeof widths[0]; ++i) {
        int width = widths[i];
        char expected[2048];
        int expected_len = snprintf(expected, sizeof expected, "%*s", width, "x");
        CHECK(expected_len >= 0 && (size_t)expected_len < sizeof expected);
        CHECK(ho_buffer_init(&buffer, NULL));
        CHECK(ho_buffer_printf(&buffer, "%*s", width, "x"));
        CHECK(buffer_equals(&buffer, expected, (size_t)expected_len));
        CHECK(buffer.cap >= buffer.len + 1u);
        ho_buffer_free(&buffer);
    }

    CHECK(HO_FORMAT_MAX == (size_t)16777216u);
    CHECK(ho_buffer_init(&buffer, NULL));
    CHECK(ho_buffer_printf(&buffer, "%*s", (int)HO_FORMAT_MAX, "x"));
    CHECK(buffer.len == HO_FORMAT_MAX);
    CHECK(buffer.data != NULL && buffer.cap >= buffer.len + 1u);
    if (buffer.data != NULL) {
        CHECK(buffer.data[0] == ' ');
        CHECK(buffer.data[buffer.len - 1u] == 'x');
        CHECK(buffer.data[buffer.len] == '\0');
    }
    ho_buffer_free(&buffer);

    CHECK(ho_buffer_init(&buffer, NULL));
    image_take(&buffer, &image);
    CHECK(!ho_buffer_printf(&buffer, NULL));
    CHECK(image_matches(&buffer, &image));
    CHECK(!ho_buffer_printf(NULL, "%s", "x"));
    image_free(&image);
    ho_buffer_free(&buffer);
}

static void test_printf_failure_contract(void)
{
    ho_buffer buffer;
    buffer_image image;

    test_allocator_state state = {0};
    tdm_allocator seam = make_seam(&state);
    CHECK(ho_buffer_init(&buffer, &seam));
    CHECK(ho_buffer_append(&buffer, "old", 3u));
    image_take(&buffer, &image);
    int allocs_before = state.allocations;
    state.fail_on_alloc = state.allocations + 1;
    CHECK(!ho_buffer_printf(&buffer, "%s", "new"));
    CHECK(image_matches(&buffer, &image));
    CHECK(state.allocations == allocs_before + 1);
    CHECK(state.deallocations == 0);
    image_free(&image);
    state.fail_on_alloc = 0;
    CHECK(ho_buffer_printf(&buffer, "%s", "new"));
    CHECK(buffer_equals(&buffer, "oldnew", 6u));
    ho_buffer_free(&buffer);
    CHECK(state.allocations == state.deallocations + state.failed_allocations);

    test_allocator_state growth_state = {0};
    tdm_allocator growth_seam = make_seam(&growth_state);
    CHECK(ho_buffer_init(&buffer, &growth_seam));
    CHECK(ho_buffer_append(&buffer, "old", 3u));
    image_take(&buffer, &image);
    int growth_allocs_before = growth_state.allocations;
    int growth_frees_before = growth_state.deallocations;
    growth_state.fail_on_alloc = growth_state.allocations + 2;
    CHECK(!ho_buffer_printf(&buffer, "%*s", 200, "x"));
    CHECK(image_matches(&buffer, &image));
    CHECK(growth_state.allocations == growth_allocs_before + 2);
    CHECK(growth_state.deallocations == growth_frees_before + 1);
    image_free(&image);
    growth_state.fail_on_alloc = 0;
    CHECK(ho_buffer_printf(&buffer, "%*s", 200, "x"));
    CHECK(buffer.len >= 203u);
    CHECK(memcmp(buffer.data, "old", 3u) == 0);
    CHECK(buffer.data[buffer.len] == '\0');
    ho_buffer_free(&buffer);
    CHECK(growth_state.allocations ==
          growth_state.deallocations + growth_state.failed_allocations);

    test_allocator_state empty_state = {0};
    tdm_allocator empty_seam = make_seam(&empty_state);
    CHECK(ho_buffer_init(&buffer, &empty_seam));
    empty_state.fail_on_alloc = empty_state.allocations + 1;
    image_take(&buffer, &image);
    CHECK(!ho_buffer_printf(&buffer, ""));
    CHECK(image_matches(&buffer, &image));
    CHECK(empty_state.allocations == 1 && empty_state.deallocations == 0);
    image_free(&image);
    ho_buffer_free(&buffer);

    test_allocator_state limit_state = {0};
    limit_state.allocation_limit = (size_t)1024u * 1024u;
    tdm_allocator limit_seam = make_seam(&limit_state);
    CHECK(ho_buffer_init(&buffer, &limit_seam));
    image_take(&buffer, &image);
    int limit_allocations_before = limit_state.allocations;
    int too_large = (int)(HO_FORMAT_MAX + 1u);
    CHECK(!ho_buffer_printf(&buffer, "%*s", too_large, "x"));
    CHECK(limit_state.allocations == limit_allocations_before);
    CHECK(limit_state.deallocations == 0);
    CHECK(image_matches(&buffer, &image));
    image_free(&image);
    ho_buffer_free(&buffer);
}

static void test_utf8(void)
{
    struct valid_case {
        uint32_t codepoint;
        unsigned char bytes[4];
        size_t length;
    };
    static const struct valid_case valid[] = {
        {0x0000u, {0x00u}, 1u},
        {0x007Fu, {0x7Fu}, 1u},
        {0x0080u, {0xC2u, 0x80u}, 2u},
        {0x07FFu, {0xDFu, 0xBFu}, 2u},
        {0x0800u, {0xE0u, 0xA0u, 0x80u}, 3u},
        {0xFFFFu, {0xEFu, 0xBFu, 0xBFu}, 3u},
        {0x10000u, {0xF0u, 0x90u, 0x80u, 0x80u}, 4u},
        {0x10FFFFu, {0xF4u, 0x8Fu, 0xBFu, 0xBFu}, 4u}
    };
    static const unsigned char invalid[][4] = {
        {0xC0u, 0x80u, 0u, 0u}, {0xC1u, 0xBFu, 0u, 0u},
        {0xE0u, 0x80u, 0x80u, 0u}, {0xF0u, 0x80u, 0x80u, 0x80u},
        {0xEDu, 0xA0u, 0x80u, 0u}, {0xEDu, 0xBFu, 0xBFu, 0u},
        {0xF4u, 0x90u, 0x80u, 0x80u}, {0xF5u, 0x80u, 0x80u, 0x80u},
        {0x80u, 0u, 0u, 0u}, {0xC2u, 0u, 0u, 0u},
        {0xE2u, 0x82u, 0u, 0u}, {0xF0u, 0x9Fu, 0x98u, 0u},
        {0xC2u, 0x20u, 0u, 0u}, {0xE2u, 0x28u, 0xA1u, 0u},
        {0xF0u, 0x28u, 0x8Cu, 0xBCu}
    };
    static const size_t invalid_lengths[] = {
        2u, 2u, 3u, 4u, 3u, 3u, 4u, 4u, 1u, 1u, 2u, 3u, 2u, 3u, 4u
    };

    ho_buffer buffer;
    for (size_t i = 0u; i < sizeof valid / sizeof valid[0]; ++i) {
        CHECK(ho_buffer_init(&buffer, NULL));
        CHECK(ho_utf8_encode_one(&buffer, valid[i].codepoint));
        CHECK(buffer.len == valid[i].length);
        CHECK(buffer.data != NULL);
        if (buffer.data != NULL) {
            CHECK(memcmp(buffer.data, valid[i].bytes, valid[i].length) == 0);
            CHECK(buffer.data[buffer.len] == '\0');
        }
        CHECK(ho_utf8_valid(valid[i].bytes, valid[i].length));
        size_t used = 99u;
        uint32_t codepoint = 0u;
        CHECK(ho_utf8_decode_one(valid[i].bytes, valid[i].length,
                                 &used, &codepoint));
        CHECK(used == valid[i].length && codepoint == valid[i].codepoint);
        ho_buffer_free(&buffer);
    }

    CHECK(ho_utf8_valid(NULL, 0u));
    CHECK(!ho_utf8_valid(NULL, 1u));
    CHECK(ho_utf8_valid((const unsigned char *)"", 0u));
    {
        static const unsigned char with_nul[] = {0x00u, 'A'};
        CHECK(ho_utf8_valid(with_nul, sizeof with_nul));
    }

    for (size_t i = 0u; i < sizeof invalid_lengths / sizeof invalid_lengths[0];
         ++i) {
        size_t used = 99u;
        uint32_t codepoint = 0xDEADBEEFu;
        CHECK(!ho_utf8_decode_one(invalid[i], invalid_lengths[i],
                                  &used, &codepoint));
        CHECK(used == 99u && codepoint == 0xDEADBEEFu);
        CHECK(!ho_utf8_valid(invalid[i], invalid_lengths[i]));
    }

    CHECK(!ho_utf8_decode_one(NULL, 1u, NULL, NULL));
    {
        size_t used = 7u;
        uint32_t cp = 8u;
        CHECK(!ho_utf8_decode_one((const unsigned char *)"", 0u, &used, &cp));
        CHECK(used == 7u && cp == 8u);
    }

    CHECK(ho_buffer_init(&buffer, NULL));
    CHECK(ho_buffer_append(&buffer, "x", 1u));
    buffer_image image;
    image_take(&buffer, &image);
    CHECK(!ho_utf8_encode_one(&buffer, 0xD800u));
    CHECK(image_matches(&buffer, &image));
    CHECK(!ho_utf8_encode_one(&buffer, 0xDFFFu));
    CHECK(image_matches(&buffer, &image));
    CHECK(!ho_utf8_encode_one(&buffer, 0x110000u));
    CHECK(image_matches(&buffer, &image));
    image_free(&image);
    ho_buffer_free(&buffer);

    test_allocator_state state = {0};
    tdm_allocator seam = make_seam(&state);
    CHECK(ho_buffer_init(&buffer, &seam));
    state.fail_on_alloc = state.allocations + 1;
    image_take(&buffer, &image);
    CHECK(!ho_utf8_encode_one(&buffer, 'A'));
    CHECK(image_matches(&buffer, &image));
    CHECK(state.allocations == 1 && state.deallocations == 0);
    image_free(&image);
    state.fail_on_alloc = 0;
    CHECK(ho_utf8_encode_one(&buffer, 'A'));
    CHECK(buffer.len == 1u && buffer.data[0] == 'A');
    ho_buffer_free(&buffer);
    CHECK(state.allocations == state.deallocations + state.failed_allocations);
}

static void test_multiple_seams_and_zero_state(void)
{
    test_allocator_state first_state = {0};
    test_allocator_state second_state = {0};
    tdm_allocator first_seam = make_seam(&first_state);
    tdm_allocator second_seam = make_seam(&second_state);
    ho_buffer first;
    ho_buffer second;
    CHECK(ho_buffer_init(&first, &first_seam));
    CHECK(ho_buffer_init(&second, &second_seam));
    CHECK(ho_buffer_append(&first, "first", 5u));
    CHECK(ho_buffer_putc(&second, 's'));
    CHECK(ho_buffer_printf(&second, "-%d", 2));
    CHECK(first_state.allocations == 1 && second_state.allocations == 2);
    CHECK(first_state.deallocations == 0 && second_state.deallocations == 1);
    CHECK(first_state.last_freed == NULL);
    ho_buffer_free(&first);
    CHECK(first_state.deallocations == 1);
    CHECK(second_state.deallocations == 1);
    ho_buffer_free(&second);
    CHECK(second_state.deallocations == 2);
    CHECK(first_state.allocations ==
          first_state.deallocations + first_state.failed_allocations);
    CHECK(second_state.allocations ==
          second_state.deallocations + second_state.failed_allocations);
    CHECK(strcmp(ho_buffer_cstr(&first), "") == 0);
    CHECK(strcmp(ho_buffer_cstr(&second), "") == 0);
}

int main(void)
{
    test_init_free_states();
    test_reserve_growth_and_overflow();
    test_append_puts_putc_and_nul();
    test_printf_success();
    test_printf_failure_contract();
    test_utf8();
    test_multiple_seams_and_zero_state();

    printf("halfopen_test: checks=%d failures=%d\n", checks, failures);
    return failures ? 1 : 0;
}

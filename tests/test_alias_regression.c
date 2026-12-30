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

typedef union alias_header {
    max_align_t alignment;
    size_t size;
} alias_header;

typedef struct alias_state {
    int allocations;
    int failures;
    int deallocations;
    int fail_on_allocation;
} alias_state;

static void *alias_allocate(void *context, size_t size)
{
    alias_state *state = (alias_state *)context;
    ++state->allocations;
    if (state->fail_on_allocation > 0 &&
        state->allocations == state->fail_on_allocation) {
        ++state->failures;
        return NULL;
    }
    alias_header *header = (alias_header *)malloc(sizeof *header + size);
    if (header == NULL) {
        ++state->failures;
        return NULL;
    }
    header->size = size;
    return (void *)(header + 1);
}

static void alias_deallocate(void *context, void *memory)
{
    alias_state *state = (alias_state *)context;
    if (memory == NULL) return;
    alias_header *header = ((alias_header *)memory) - 1;
    ++state->deallocations;
    memset(memory, 0xA5, header->size);
    free(header);
}

static tdm_allocator make_alias_seam(alias_state *state)
{
    tdm_allocator seam;
    seam.context = state;
    seam.allocate = alias_allocate;
    seam.deallocate = alias_deallocate;
    return seam;
}

static int all_bytes_equal(const char *data, size_t from, size_t length,
                           char expected)
{
    for (size_t i = 0u; i < length; ++i) {
        if (data[from + i] != expected) return 0;
    }
    return 1;
}

static void test_self_puts_growth(void)
{
    alias_state state = {0};
    tdm_allocator seam = make_alias_seam(&state);
    ho_buffer buffer;
    char fill[100];
    memset(fill, 'A', sizeof fill);

    CHECK(ho_buffer_init(&buffer, &seam));
    CHECK(ho_buffer_append(&buffer, fill, sizeof fill));
    CHECK(buffer.len == 100u && buffer.cap == 128u);

    CHECK(ho_buffer_puts(&buffer, buffer.data));
    CHECK(buffer.len == 200u);
    CHECK(buffer.cap >= 256u);
    CHECK(all_bytes_equal(buffer.data, 0u, 100u, 'A'));
    CHECK(all_bytes_equal(buffer.data, 100u, 100u, 'A'));
    CHECK(buffer.data[buffer.len] == '\0');
    ho_buffer_free(&buffer);
    CHECK(state.allocations == state.deallocations);
    CHECK(state.allocations == 3);
}

static void test_overlapping_append_growth(void)
{
    alias_state state = {0};
    tdm_allocator seam = make_alias_seam(&state);
    ho_buffer buffer;
    char fill[100];
    memset(fill, 'B', sizeof fill);

    CHECK(ho_buffer_init(&buffer, &seam));
    CHECK(ho_buffer_append(&buffer, fill, sizeof fill));
    CHECK(ho_buffer_append(&buffer, buffer.data + 10u, 50u));
    CHECK(buffer.len == 150u);
    CHECK(buffer.cap >= 256u);
    CHECK(all_bytes_equal(buffer.data, 0u, 100u, 'B'));
    CHECK(all_bytes_equal(buffer.data, 100u, 50u, 'B'));
    CHECK(buffer.data[buffer.len] == '\0');
    ho_buffer_free(&buffer);
    CHECK(state.allocations == state.deallocations);
    CHECK(state.allocations == 3);
}

static void test_self_puts_no_growth_and_overlap(void)
{
    ho_buffer buffer;
    CHECK(ho_buffer_init(&buffer, NULL));
    CHECK(ho_buffer_append(&buffer, "abc", 3u));
    CHECK(ho_buffer_puts(&buffer, ho_buffer_cstr(&buffer)));
    CHECK(buffer.len == 6u);
    CHECK(memcmp(buffer.data, "abcabc", 6u) == 0);
    CHECK(buffer.data[buffer.len] == '\0');

    static const unsigned char expected[] = {
        'a', 'b', 'c', 'a', 'b', 'c', 'c', 'a', 'b', 'c', '\0'
    };
    CHECK(ho_buffer_append(&buffer, buffer.data + 2u, 5u));
    CHECK(buffer.len == 11u);
    CHECK(memcmp(buffer.data, expected, sizeof expected) == 0);
    CHECK(buffer.data[buffer.len] == '\0');
    ho_buffer_free(&buffer);
}

static void test_self_puts_failure_at_temporary(void)
{
    alias_state state = {0};
    tdm_allocator seam = make_alias_seam(&state);
    ho_buffer buffer;
    char fill[100];
    memset(fill, 'C', sizeof fill);
    unsigned char snapshot[128];

    CHECK(ho_buffer_init(&buffer, &seam));
    CHECK(ho_buffer_append(&buffer, fill, sizeof fill));
    CHECK(buffer.len == 100u && buffer.cap == 128u);
    char *old_data = buffer.data;
    memcpy(snapshot, buffer.data, buffer.cap);
    int allocations_before = state.allocations;
    int deallocations_before = state.deallocations;

    state.fail_on_allocation = state.allocations + 1;
    CHECK(!ho_buffer_puts(&buffer, buffer.data));
    CHECK(buffer.data == old_data && buffer.len == 100u && buffer.cap == 128u);
    CHECK(memcmp(buffer.data, snapshot, 128u) == 0);
    CHECK(buffer.data[buffer.len] == '\0');
    CHECK(state.allocations == allocations_before + 1);
    CHECK(state.deallocations == deallocations_before);

    state.fail_on_allocation = 0;
    CHECK(ho_buffer_puts(&buffer, buffer.data));
    CHECK(buffer.len == 200u);
    CHECK(all_bytes_equal(buffer.data, 100u, 100u, 'C'));
    CHECK(buffer.data[buffer.len] == '\0');
    ho_buffer_free(&buffer);
    CHECK(state.allocations == state.deallocations + state.failures);
}

static void test_overlapping_append_failure_at_growth(void)
{
    alias_state state = {0};
    tdm_allocator seam = make_alias_seam(&state);
    ho_buffer buffer;
    char fill[100];
    memset(fill, 'D', sizeof fill);
    unsigned char snapshot[128];

    CHECK(ho_buffer_init(&buffer, &seam));
    CHECK(ho_buffer_append(&buffer, fill, sizeof fill));
    CHECK(buffer.len == 100u && buffer.cap == 128u);
    char *old_data = buffer.data;
    memcpy(snapshot, buffer.data, buffer.cap);
    int allocations_before = state.allocations;
    int deallocations_before = state.deallocations;

    /* Temp allocation succeeds; target-growth allocation then fails. */
    state.fail_on_allocation = state.allocations + 2;
    CHECK(!ho_buffer_append(&buffer, buffer.data + 10u, 50u));
    CHECK(buffer.data == old_data && buffer.len == 100u && buffer.cap == 128u);
    CHECK(memcmp(buffer.data, snapshot, 128u) == 0);
    CHECK(buffer.data[buffer.len] == '\0');
    CHECK(state.allocations == allocations_before + 2);
    CHECK(state.deallocations == deallocations_before + 1);

    state.fail_on_allocation = 0;
    CHECK(ho_buffer_append(&buffer, buffer.data + 10u, 50u));
    CHECK(buffer.len == 150u);
    CHECK(all_bytes_equal(buffer.data, 100u, 50u, 'D'));
    CHECK(buffer.data[buffer.len] == '\0');
    ho_buffer_free(&buffer);
    CHECK(state.allocations == state.deallocations + state.failures);
}

int main(void)
{
    test_self_puts_growth();
    test_overlapping_append_growth();
    test_self_puts_no_growth_and_overlap();
    test_self_puts_failure_at_temporary();
    test_overlapping_append_failure_at_growth();

    printf("HALFOPEN_ALIAS_REGRESSION checks=%d failures=%d\n", checks, failures);
    return failures ? 1 : 0;
}

/* Regression for self-referential and overlapping ho_buffer_puts/append calls
 * whose source bytes are inside buffer->data.  A custom allocator poisons
 * storage on deallocate so a stale-source read is deterministic. */
#include <halfopen/buffer.h>

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef union poison_header {
    max_align_t align;
    size_t size;
} poison_header;

static int allocations;

static void *poison_allocate(void *context, size_t size)
{
    (void)context;
    ++allocations;
    poison_header *header = (poison_header *)malloc(sizeof *header + size);
    if (header == NULL) return NULL;
    header->size = size;
    return (void *)(header + 1);
}

static void poison_deallocate(void *context, void *memory)
{
    (void)context;
    if (memory == NULL) return;
    poison_header *header = ((poison_header *)memory) - 1;
    memset(memory, 0xA5, header->size);
    free(header);
}

static size_t count_wrong(const char *data, size_t from, size_t length, char expected)
{
    size_t wrong = 0u;
    for (size_t i = 0u; i < length; ++i)
        if (data[from + i] != expected) ++wrong;
    return wrong;
}

int main(void)
{
    tdm_allocator allocator = { NULL, poison_allocate, poison_deallocate };
    char fill[100];
    memset(fill, 'A', sizeof fill);
    int defects = 0;

    ho_buffer b;
    if (!ho_buffer_init(&b, &allocator)) return 2;
    if (!ho_buffer_append(&b, fill, 100u)) return 2;
    /* First failure: self-append through puts; growth frees the source block. */
    if (!ho_buffer_puts(&b, b.data)) return 2;
    size_t wrong_puts = count_wrong(b.data, 100u, 100u, 'A');
    printf("self-alias puts: len=%zu cap=%zu terminator_ok=%d wrong_after_100=%zu\n",
           b.len, b.cap, b.data[b.len] == '\0', wrong_puts);
    if (b.len != 200u || wrong_puts != 0u) ++defects;
    ho_buffer_free(&b);

    if (!ho_buffer_init(&b, &allocator)) return 2;
    if (!ho_buffer_append(&b, fill, 100u)) return 2;
    /* Second failure: overlapping source inside the buffer; growth frees it. */
    if (!ho_buffer_append(&b, b.data + 10u, 50u)) return 2;
    size_t wrong_append = count_wrong(b.data, 100u, 50u, 'A');
    printf("self-alias append: len=%zu cap=%zu terminator_ok=%d wrong_after_100=%zu\n",
           b.len, b.cap, b.data[b.len] == '\0', wrong_append);
    if (b.len != 150u || wrong_append != 0u) ++defects;
    ho_buffer_free(&b);

    printf("self-alias failures=%d allocations=%d\n", defects, allocations);
    return defects ? 1 : 0;
}


#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>

#define ALIGNMENT 16
#define MIN_SPLIT_SIZE 16
#define MIN_REGION_SIZE (64 * 1024)

typedef union __attribute__((aligned(16))) header {
    struct {
        size_t size;
        unsigned is_free;
        union header *next;
        void *region_base;
        size_t region_size;
    } s;
} header_t;

header_t *head = NULL;
header_t *tail = NULL;

CRITICAL_SECTION global_malloc_lock;

size_t align_size(size_t size)
{
    if (size > SIZE_MAX - (ALIGNMENT - 1))
        return 0;

    return (size + ALIGNMENT - 1) & ~(size_t)(ALIGNMENT - 1);
}

size_t get_region_size(size_t required)
{
    SYSTEM_INFO info;
    size_t page_size;
    size_t region_size;

    GetSystemInfo(&info);

    page_size = info.dwPageSize;

    if (page_size == 0 ||
        required > SIZE_MAX - (page_size - 1))
        return 0;

    region_size =
        ((required + page_size - 1) / page_size) * page_size;

    if (region_size < MIN_REGION_SIZE)
        region_size = MIN_REGION_SIZE;

    return region_size;
}

header_t *find_block_locked(void *ptr)
{
    header_t *curr = head;

    while (curr) {
        if ((void *)(curr + 1) == ptr)
            return curr;

        curr = curr->s.next;
    }

    return NULL;
}

header_t *get_free_block(size_t size)
{
    header_t *curr = head;

    while (curr) {
        if (curr->s.is_free && curr->s.size >= size)
            return curr;

        curr = curr->s.next;
    }

    return NULL;
}

void split_block(header_t *block, size_t size)
{
    header_t *new_block;

    if (block->s.size < size)
        return;

    if (block->s.size - size <
        sizeof(header_t) + MIN_SPLIT_SIZE)
        return;

    new_block = (header_t *)
        ((unsigned char *)(block + 1) + size);

    new_block->s.size =
        block->s.size - size - sizeof(header_t);

    new_block->s.is_free = 1;
    new_block->s.next = block->s.next;
    new_block->s.region_base = block->s.region_base;
    new_block->s.region_size = block->s.region_size;

    block->s.size = size;
    block->s.next = new_block;
}

header_t *create_region(size_t size)
{
    size_t required;
    size_t region_size;

    void *memory;
    header_t *header;

    if (size > SIZE_MAX - sizeof(header_t))
        return NULL;

    required = sizeof(header_t) + size;

    region_size = get_region_size(required);

    if (!region_size || region_size < required)
        return NULL;

    memory = VirtualAlloc(
        NULL,
        region_size,
        MEM_RESERVE | MEM_COMMIT,
        PAGE_READWRITE
    );

    if (!memory)
        return NULL;

    header = (header_t *)memory;

    header->s.size = region_size - sizeof(header_t);
    header->s.is_free = 1;
    header->s.next = NULL;
    header->s.region_base = memory;
    header->s.region_size = region_size;

    if (!head)
        head = header;

    if (tail)
        tail->s.next = header;

    tail = header;

    return header;
}

void coalesce_blocks()
{
    header_t *curr = head;
    header_t *next;

    while (curr && curr->s.next) {

        next = curr->s.next;

        if (curr->s.is_free &&
            next->s.is_free &&
            curr->s.region_base == next->s.region_base &&
            (unsigned char *)(curr + 1) + curr->s.size ==
                (unsigned char *)next) {

            curr->s.size +=
                sizeof(header_t) + next->s.size;

            curr->s.next = next->s.next;
        }
        else {
            curr = curr->s.next;
        }
    }
}

void release_empty_regions()
{
    header_t **curr = &head;
    header_t *block;
    header_t *next_block;

    while (*curr) {

        block = *curr;
        next_block = block->s.next;

        if (block->s.is_free &&
            block == (header_t *)block->s.region_base &&
            block->s.size + sizeof(header_t) ==
                block->s.region_size) {

            if (VirtualFree(
                block->s.region_base,
                0,
                MEM_RELEASE
            )) {
                *curr = next_block;
                continue;
            }
        }

        curr = &block->s.next;
    }

    tail = NULL;

    block = head;

    while (block) {
        tail = block;
        block = block->s.next;
    }
}

void *mm_malloc_locked(size_t size)
{
    header_t *header;

    header = get_free_block(size);

    if (!header) {
        header = create_region(size);

        if (!header)
            return NULL;
    }

    split_block(header, size);

    header->s.is_free = 0;

    return (void *)(header + 1);
}

void *mm_malloc(size_t size)
{
    size_t aligned_size;
    void *block;

    if (!size)
        return NULL;

    aligned_size = align_size(size);

    if (!aligned_size)
        return NULL;

    EnterCriticalSection(&global_malloc_lock);

    block = mm_malloc_locked(aligned_size);

    LeaveCriticalSection(&global_malloc_lock);

    return block;
}

int mm_free_locked(void *ptr)
{
    header_t *header;

    if (!ptr)
        return 1;

    header = find_block_locked(ptr);

    if (!header)
        return 0;

    if (header->s.is_free)
        return 0;

    header->s.is_free = 1;

    coalesce_blocks();

    release_empty_regions();

    return 1;
}

void mm_free(void *ptr)
{
    if (!ptr)
        return;

    EnterCriticalSection(&global_malloc_lock);

    if (!mm_free_locked(ptr))
        printf("Warning: Invalid or already freed pointer: %p\n", ptr);

    LeaveCriticalSection(&global_malloc_lock);
}

void *mm_calloc(size_t num, size_t nsize)
{
    size_t size;
    void *block;

    if (!num || !nsize)
        return NULL;

    if (num > SIZE_MAX / nsize)
        return NULL;

    size = num * nsize;

    block = mm_malloc(size);

    if (!block)
        return NULL;

    memset(block, 0, size);

    return block;
}

void *mm_realloc(void *ptr, size_t size)
{
    header_t *header;
    header_t *next;

    size_t aligned_size;
    size_t old_size;

    void *new_block;

    if (!ptr)
        return mm_malloc(size);

    if (!size) {
        mm_free(ptr);
        return NULL;
    }

    aligned_size = align_size(size);

    if (!aligned_size)
        return NULL;

    EnterCriticalSection(&global_malloc_lock);

    header = find_block_locked(ptr);

    if (!header || header->s.is_free) {
        LeaveCriticalSection(&global_malloc_lock);
        return NULL;
    }

    old_size = header->s.size;

    if (aligned_size <= old_size) {

        split_block(header, aligned_size);

        coalesce_blocks();

        LeaveCriticalSection(&global_malloc_lock);

        return ptr;
    }

    while (header->s.next) {

        next = header->s.next;

        if (!next->s.is_free ||
            next->s.region_base != header->s.region_base ||
            (unsigned char *)(header + 1) + header->s.size !=
                (unsigned char *)next)
            break;

        header->s.size +=
            sizeof(header_t) + next->s.size;

        header->s.next = next->s.next;

        if (header->s.size >= aligned_size)
            break;
    }

    if (header->s.size >= aligned_size) {

        split_block(header, aligned_size);

        LeaveCriticalSection(&global_malloc_lock);

        return ptr;
    }

    new_block = mm_malloc_locked(aligned_size);

    if (!new_block) {
        LeaveCriticalSection(&global_malloc_lock);
        return NULL;
    }

    memcpy(new_block, ptr, old_size);

    mm_free_locked(ptr);

    LeaveCriticalSection(&global_malloc_lock);

    return new_block;
}

void print_mem_list()
{
    header_t *curr;

    size_t count = 0;
    size_t free_blocks = 0;
    size_t allocated_blocks = 0;

    EnterCriticalSection(&global_malloc_lock);

    curr = head;

    printf("\n========== MEMORY LIST ==========\n");

    printf("Head = %p\n", (void *)head);
    printf("Tail = %p\n\n", (void *)tail);

    while (curr) {

        printf("Block Address = %p\n", (void *)curr);
        printf("Data Address = %p\n", (void *)(curr + 1));

        printf("Size = %zu bytes\n", curr->s.size);

        printf("Status = %s\n",
            curr->s.is_free ? "FREE" : "ALLOCATED");

        printf("Region Base = %p\n", curr->s.region_base);
        printf("Region Size = %zu bytes\n", curr->s.region_size);

        printf("Next = %p\n\n", (void *)curr->s.next);

        count++;

        if (curr->s.is_free)
            free_blocks++;
        else
            allocated_blocks++;

        curr = curr->s.next;
    }

    printf("Total Blocks = %zu\n", count);
    printf("Free Blocks = %zu\n", free_blocks);
    printf("Allocated Blocks = %zu\n", allocated_blocks);

    printf("=================================\n");

    LeaveCriticalSection(&global_malloc_lock);
}

int main()
{
    void *ptr1 = NULL;
    void *ptr2 = NULL;
    void *ptr3 = NULL;
    void *ptr4 = NULL;
    void *new_ptr = NULL;

    int *arr = NULL;

    InitializeCriticalSection(&global_malloc_lock);

    printf("CUSTOM MEMORY ALLOCATOR - WINDOWS\n");

    printf("\n1. Testing memory allocation...\n");

    ptr1 = mm_malloc(256);
    ptr2 = mm_malloc(512);
    ptr3 = mm_malloc(128);

    if (!ptr1 || !ptr2 || !ptr3) {
        printf("Memory allocation failed.\n");
        goto cleanup;
    }

    print_mem_list();

    printf("\n2. Testing block splitting...\n");

    printf("Allocated 256, 512 and 128 byte blocks.\n");

    print_mem_list();

    printf("\n3. Testing block coalescing...\n");

    mm_free(ptr1);
    ptr1 = NULL;

    mm_free(ptr2);
    ptr2 = NULL;

    printf("Freed two adjacent blocks.\n");

    print_mem_list();

    printf("\n4. Testing reuse of merged memory...\n");

    ptr4 = mm_malloc(600);

    if (!ptr4) {
        printf("Allocation failed.\n");
        goto cleanup;
    }

    printf("Allocated 600 bytes.\n");

    print_mem_list();

    printf("\n5. Testing calloc...\n");

    arr = (int *)mm_calloc(5, sizeof(int));

    if (!arr) {
        printf("Calloc failed.\n");
        goto cleanup;
    }

    printf("Array values: ");

    for (int i = 0; i < 5; i++)
        printf("%d ", arr[i]);

    printf("\n");

    printf("\n6. Testing realloc...\n");

    new_ptr = mm_realloc(ptr3, 400);

    if (new_ptr) {
        ptr3 = new_ptr;
        printf("Successfully resized memory to 400 bytes.\n");
    }
    else {
        printf("Realloc failed. Original block retained.\n");
        goto cleanup;
    }

    print_mem_list();

    printf("\n7. Testing realloc shrink...\n");

    new_ptr = mm_realloc(ptr3, 64);

    if (new_ptr) {
        ptr3 = new_ptr;
        printf("Successfully reduced allocation to 64 bytes.\n");
    }

    print_mem_list();

    printf("\n8. Testing memory release...\n");

cleanup:

    mm_free(ptr1);
    mm_free(ptr2);
    mm_free(ptr3);
    mm_free(ptr4);
    mm_free(arr);

    ptr1 = NULL;
    ptr2 = NULL;
    ptr3 = NULL;
    ptr4 = NULL;
    arr = NULL;

    printf("\nFinal memory state:\n");

    print_mem_list();

    if (head == NULL && tail == NULL)
        printf("\nAll memory regions returned to Windows.\n");
    else
        printf("\nSome memory regions remain allocated.\n");

    printf("\nALL TESTS COMPLETED.\n");

    DeleteCriticalSection(&global_malloc_lock);

    return 0;
}
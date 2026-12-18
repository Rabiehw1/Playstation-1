/*

MIT License

Copyright (c) 2025 PCSX-Redux authors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

*/

#include "scarabbios/kernel/alloc.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/psxlibc/string.h"

// Scarab's private kernel heap uses the allocator from psyqo.

#define ALIGN_MASK ((2 * sizeof(void *)) - 1)
#define ALIGN_TO(x) (((uintptr_t)(x) + ALIGN_MASK) & ~ALIGN_MASK)

typedef struct empty_block_ {
    struct empty_block_ *next;
    size_t size;
} empty_block;

typedef struct allocated_block_ {
    uintptr_t dummy;
    size_t size;
} allocated_block;

_Static_assert(sizeof(empty_block) == (2 * sizeof(void *)), "empty_block is of the wrong size");
_Static_assert(sizeof(allocated_block) == (2 * sizeof(void *)), "allocated_block is of the wrong size");

static empty_block *kern_heap_head = NULL;

static empty_block marker = {.next = NULL, .size = 0};

__attribute__((section(".ramtext"))) void *kern_malloc(size_t size_) {
    empty_block *curr = kern_heap_head;
    empty_block *prev = NULL;
    empty_block *best_fit = NULL;
    empty_block *best_fit_prev = NULL;

    size_t size = ALIGN_TO(size_ + sizeof(allocated_block));

    size_t curr_size = 0;
    while ((curr_size != size) && (curr != &marker)) {
        curr_size = curr->size;
        if (curr_size >= size) {
            if ((best_fit == NULL) || (curr_size < best_fit->size)) {
                best_fit = curr;
                best_fit_prev = prev;
            }
        }
        prev = curr;
        curr = curr->next;
        // The free list is sorted by address. A link going backwards means the
        // caller wrote over a free block, so stop at the blocks seen so far.
        if ((curr != &marker) && (curr <= prev)) break;
    }

    if (best_fit == NULL) {
        return NULL;
    }

    size_t best_fit_size = best_fit->size;
    allocated_block *ptr = (allocated_block *)best_fit;

    if (best_fit_size == size) {
        if (best_fit_prev == NULL) {
            kern_heap_head = best_fit->next;
        } else {
            best_fit_prev->next = best_fit->next;
        }
    } else {
        empty_block *new_block = (empty_block *)((char *)best_fit + size);
        new_block->next = best_fit->next;
        new_block->size = best_fit_size - size;
        if (best_fit_prev == NULL) {
            kern_heap_head = new_block;
        } else {
            best_fit_prev->next = new_block;
        }
    }

    ptr->size = size;
    ptr++;
    return ptr;
}

__attribute__((section(".ramtext"))) void kern_free(void *ptr_) {
    if (ptr_ == NULL) {
        return;
    }

    empty_block *block = (empty_block *)ptr_;
    block--;
    size_t size = block->size;
    empty_block *const head = kern_heap_head;

    if (head == &marker) {
        kern_heap_head = block;
        block->next = &marker;
        return;
    }

    if (head == NULL) {
        return;
    }

    if (head > block) {
        if (((char *)block + size) == (char *)head) {
            block->size = head->size + size;
            block->next = head->next;
        } else {
            block->next = head;
        }
        kern_heap_head = block;
        return;
    }

    empty_block *curr = head;
    empty_block *next = NULL;
    while ((next = curr->next) != &marker) {
        // Same as in kern_malloc: a backward link means a free block was
        // overwritten. WipEout (USA) does that and still frees memory, so leak
        // the block instead of walking the damaged list forever.
        if (next <= curr) return;
        if (next <= block) {
            curr = next;
            continue;
        }
        if (((char *)curr + curr->size) == (char *)block) {
            curr->size += size;
            if (((char *)curr + curr->size) == (char *)next) {
                curr->size += next->size;
                curr->next = next->next;
            }
        } else if (((char *)block + size) == (char *)next) {
            block->next = next->next;
            block->size = size + next->size;
            curr->next = block;
        } else {
            block->next = next;
            curr->next = block;
        }
        return;
    }

    if (((char *)curr + curr->size) == (char *)block) {
        curr->size += size;
    } else {
        block->next = &marker;
        curr->next = block;
    }
}

__attribute__((section(".ramtext"))) void *kern_realloc(void *ptr_, size_t size_) {
    if (ptr_ == NULL) {
        return kern_malloc(size_);
    }

    if (size_ == 0) {
        kern_free(ptr_);
        return NULL;
    }

    size_t size = ALIGN_TO(size_ + sizeof(empty_block));
    empty_block *block = (empty_block *)ptr_;
    size_t old_size = (--block)->size;

    if (size == old_size) {
        return ptr_;
    }

    empty_block *const head = kern_heap_head;
    if (head == &marker) {
        if (size < old_size) {
            empty_block *new_block = (empty_block *)((char *)block + size);
            new_block->next = &marker;
            new_block->size = old_size - size;
            kern_heap_head = new_block;
            block->size = size;
            return ptr_;
        }
        return NULL;
    }

    if (block < head) {
        if (size < old_size) {
            empty_block *new_block = (empty_block *)((char *)block + size);
            if (head == (empty_block *)((char *)block + old_size)) {
                new_block->next = head->next;
                new_block->size = head->size + (old_size - size);
            } else {
                new_block->next = head;
                new_block->size = old_size - size;
            }
            kern_heap_head = new_block;
            block->size = size;
            return ptr_;
        }
        if (((char *)block + old_size) == (char *)head) {
            size_t delta = size - old_size;
            if (head->size >= delta) {
                // If it has exactly the right amount of space, we can just remove
                // the first block from the list.
                if (head->size == delta) {
                    kern_heap_head = head->next;
                } else {
                    // Otherwise, we need to create a new empty block after what we are re-allocating.
                    empty_block *new_block = (empty_block *)((char *)block + size);
                    new_block->next = head->next;
                    new_block->size = head->size - delta;
                    kern_heap_head = new_block;
                }
                block->size = size;
                return ptr_;
            }
        }
    } else {
        empty_block *curr = head;
        empty_block *next = NULL;
        while ((next = curr->next) != NULL) {
            if ((next <= block) && (next != &marker)) {
                curr = next;
            } else {
                break;
            }
        }

        if (size < old_size) {
            empty_block *new_block = (empty_block *)((char *)block + size);
            if ((next != &marker) && (((char *)block + old_size) == (char *)next)) {
                new_block->next = next->next;
                new_block->size = old_size - size + next->size;
            } else {
                new_block->next = next;
                new_block->size = old_size - size;
            }
            curr->next = new_block;
            block->size = size;
            return ptr_;
        }

        size_t delta = size - old_size;
        if ((next != &marker) && (((char *)block + old_size) == (char *)next) && (next->size >= delta)) {
            if (next->size == delta) {
                curr->next = next->next;
            } else {
                empty_block *new_block = (empty_block *)((char *)block + size);
                new_block->next = next->next;
                new_block->size = next->size - delta;
                curr->next = new_block;
            }
            block->size = size;
            return ptr_;
        }
    }

    void *new_ptr = kern_malloc(size_);
    if (new_ptr == NULL) {
        return NULL;
    }
    uint32_t *src = (uint32_t *)ptr_;
    uint32_t *dst = (uint32_t *)new_ptr;
    uint32_t size_to_copy = old_size - sizeof(empty_block);
    while (size_to_copy > 0) {
        *dst++ = *src++;
        size_to_copy -= sizeof(uint32_t);
    }
    kern_free(ptr_);
    return new_ptr;
}

/* A0 user allocation is an ABI separate from the kernel's private heap.
 * The PlayStation uses word alignment and a single size/free word directly
 * before the returned pointer. Software can observe both. */
#define USER_HEAP_FREE UINT32_C(1)
#define USER_HEAP_MASK UINT32_C(3)
#define USER_HEAP_HEADER sizeof(uint32_t)

static uint8_t *s_userHeapStart;
static uint8_t *s_userHeapEnd;
static bool s_userHeapReady;

static __attribute__((section(".ramtext"))) uint32_t *user_block(void *ptr) {
    uintptr_t address = (uintptr_t)ptr;
    if (!s_userHeapReady || (address & USER_HEAP_MASK) ||
        address < (uintptr_t)s_userHeapStart + USER_HEAP_HEADER || address >= (uintptr_t)s_userHeapEnd)
        return NULL;

    uint32_t *header = (uint32_t *)ptr - 1;
    uint32_t size = *header;
    if ((size & USER_HEAP_MASK) || size < USER_HEAP_HEADER ||
        size > (size_t)(s_userHeapEnd - (uint8_t *)ptr))
        return NULL;
    return header;
}

__attribute__((section(".ramtext"))) void *user_malloc(size_t size) {
    if (!s_userHeapStart || size > UINT32_MAX - USER_HEAP_MASK) return NULL;
    size = (size + USER_HEAP_MASK) & ~USER_HEAP_MASK;
    if (!size) size = USER_HEAP_HEADER;

    // InitHeap records the range. Startup code may still use its first word
    // until malloc turns that storage into an actual heap.
    if (!s_userHeapReady) {
        size_t capacity = (size_t)(s_userHeapEnd - s_userHeapStart) - USER_HEAP_HEADER;
        if (size > capacity) return NULL;
        *(uint32_t *)s_userHeapStart = capacity | USER_HEAP_FREE;
        s_userHeapReady = true;
    }

    uint8_t *cursor = s_userHeapStart;
    while ((size_t)(s_userHeapEnd - cursor) >= 2 * USER_HEAP_HEADER) {
        uint32_t *header = (uint32_t *)cursor;
        uint32_t flags = *header & USER_HEAP_MASK;
        size_t available = *header & ~USER_HEAP_MASK;
        if (available < USER_HEAP_HEADER ||
            available > (size_t)(s_userHeapEnd - cursor) - USER_HEAP_HEADER)
            return NULL;

        if (flags & USER_HEAP_FREE) {
            uint8_t *next = cursor + USER_HEAP_HEADER + available;
            while ((size_t)(s_userHeapEnd - next) >= 2 * USER_HEAP_HEADER) {
                uint32_t adjacent = *(uint32_t *)next;
                if (!(adjacent & USER_HEAP_FREE)) break;
                size_t payload = adjacent & ~USER_HEAP_MASK;
                if (payload < USER_HEAP_HEADER ||
                    payload > (size_t)(s_userHeapEnd - next) - USER_HEAP_HEADER)
                    return NULL;
                available += USER_HEAP_HEADER + payload;
                next += USER_HEAP_HEADER + payload;
            }
            *header = available | USER_HEAP_FREE;

            if (available >= size) {
                if (available - size >= 2 * USER_HEAP_HEADER) {
                    *(uint32_t *)(cursor + USER_HEAP_HEADER + size) = (available - size - USER_HEAP_HEADER) | USER_HEAP_FREE;
                    available = size;
                }
                *header = available;
                return header + 1;
            }
        }
        cursor += USER_HEAP_HEADER + available;
    }
    return NULL;
}

__attribute__((section(".ramtext"))) void user_free(void *ptr) {
    uint32_t *header = user_block(ptr);
    if (header) *header |= USER_HEAP_FREE;
}

__attribute__((section(".ramtext"))) void *user_realloc(void *ptr, size_t size) {
    if (!ptr) return user_malloc(size);
    if (!size) {
        user_free(ptr);
        return NULL;
    }

    uint32_t *header = user_block(ptr);
    if (!header) return NULL;
    void *result = user_malloc(size);
    if (result) {
        size_t old_size = *header;
        size_t copy_size = size < old_size ? size : old_size;
        uint8_t *dst = result;
        const uint8_t *src = ptr;
        while (copy_size--) *dst++ = *src++;
        *header |= USER_HEAP_FREE;
    }
    return result;
}

__attribute__((section(".ramtext"))) void user_initheap(void *base, size_t size) {
    uintptr_t start = (uintptr_t)base;
    size_t padding = (0u - start) & USER_HEAP_MASK;
    s_userHeapStart = NULL;
    s_userHeapEnd = NULL;
    s_userHeapReady = false;
    if (!base || size <= padding || start > UINTPTR_MAX - size) return;

    size = (size - padding) & ~USER_HEAP_MASK;
    if (size < 2 * USER_HEAP_HEADER) return;
    s_userHeapStart = (uint8_t *)(start + padding);
    s_userHeapEnd = s_userHeapStart + size;
}

__attribute__((section(".ramtext"))) void kern_initheap(void *base, size_t size) {
    kern_heap_head = (empty_block *)ALIGN_TO(base);
    kern_heap_head->next = &marker;
    kern_heap_head->size = ALIGN_TO(size - sizeof(empty_block));
}

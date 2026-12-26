#include <stdlib.h>
#include <string.h>
#include "arena.h"

static ArenaBlock* arena_block_create(size_t capacity)
{
	if (capacity > SIZE_MAX - sizeof(ArenaBlock)) {
		return NULL;
	}
	ArenaBlock* block = (ArenaBlock*)malloc(sizeof(ArenaBlock) + capacity);
	if (!block) {
		return NULL;
	}
	block->next = NULL;
	block->used = 0;
	block->capacity = capacity;
	return block;
}

static void* arena_block_try_alloc(ArenaBlock* block, size_t size, size_t align)
{
	uintptr_t mask = (uintptr_t)(align - 1);
	uintptr_t base = (uintptr_t)block->data;
	uintptr_t current = base + block->used;
	if (current > UINTPTR_MAX - mask) {
		return NULL;
	}
	uintptr_t aligned = (current + mask) & ~mask;
	size_t new_used = (size_t)(aligned - base);
	if (new_used > block->capacity || size > block->capacity - new_used) {
		return NULL;
	}
	block->used = new_used + size;
	return (void*)aligned;
}

bool arena_init(Arena* arena, size_t default_block_size)
{
	if (!arena) return false;
	if (default_block_size == 0) {
		default_block_size = ARENA_DEFAULT_BLOCK_SIZE;
	}
	ArenaBlock* first = arena_block_create(default_block_size);
	if (!first) {
		arena->head = NULL;
		arena->current = NULL;
		arena->default_block_size = 0;
		arena->last_alloc = NULL;
		arena->last_alloc_size = 0;
		return false;
	}
	arena->head = first;
	arena->current = first;
	arena->default_block_size = default_block_size;
	arena->last_alloc = NULL;
	arena->last_alloc_size = 0;
	return true;
}

void* arena_alloc_aligned(Arena* arena, size_t size, size_t align)
{
	if (!arena || !arena->current || size == 0 || align == 0) {
		return NULL;
	}
	if ((align & (align - 1)) != 0) {
		return NULL;
	}
	void* ptr = arena_block_try_alloc(arena->current, size, align);
	if (ptr) {
		arena->last_alloc = ptr;
		arena->last_alloc_size = size;
		return ptr;
	}
	// Reuse any existing blocks further down the chain (after reset/rewind)
	ArenaBlock* tail = arena->current;
	while (tail->next != NULL) {
		tail = tail->next;
		ptr = arena_block_try_alloc(tail, size, align);
		if (ptr) {
			arena->current = tail;
			arena->last_alloc = ptr;
			arena->last_alloc_size = size;
			return ptr;
		}
	}
	if (size > SIZE_MAX - (align - 1)) {
		return NULL;
	}
	size_t min_cap = size + (align - 1);
	size_t block_cap = (min_cap > arena->default_block_size) ? min_cap : arena->default_block_size;
	ArenaBlock* next_block = arena_block_create(block_cap);
	if (!next_block) {
		return NULL;
	}
	tail->next = next_block;
	arena->current = next_block;
	ptr = arena_block_try_alloc(arena->current, size, align);
	if (ptr) {
		arena->last_alloc = ptr;
		arena->last_alloc_size = size;
	}
	return ptr;
}

void* arena_alloc(Arena* arena, size_t size)
{
	return arena_alloc_aligned(arena, size, _Alignof(max_align_t));
}

void* arena_realloc_aligned(
	Arena* arena,
	void* old_ptr,
	size_t old_size,
	size_t new_size,
	size_t align
)
{
	if (!arena || !arena->current || new_size == 0 || align == 0) {
		return NULL;
	}
	if ((align & (align - 1)) != 0) {
		return NULL;
	}
	if (!old_ptr) {
		return arena_alloc_aligned(arena, new_size, align);
	}
	if (new_size <= old_size && ((uintptr_t)old_ptr & (uintptr_t)(align - 1)) == 0) {
		return old_ptr;
	}
	if (old_ptr == arena->last_alloc && old_size == arena->last_alloc_size &&
		((uintptr_t)old_ptr & (uintptr_t)(align - 1)) == 0) {
		size_t extra = new_size - old_size;
		if (extra <= arena->current->capacity - arena->current->used) {
			arena->current->used += extra;
			arena->last_alloc_size = new_size;
			return old_ptr;
		}
	}
	void* new_ptr = arena_alloc_aligned(arena, new_size, align);
	if (!new_ptr) {
		return NULL;
	}
	size_t copy_size = (old_size < new_size) ? old_size : new_size;
	memcpy(new_ptr, old_ptr, copy_size);
	return new_ptr;
}

ArenaMark arena_mark(const Arena* arena)
{
	ArenaMark mark = {
		NULL,
		0
	};
	if (!arena || !arena->current) {
		return mark;
	}
	mark.block = arena->current;
	mark.used = arena->current->used;
	return mark;
}

void arena_rewind(Arena* arena, ArenaMark mark)
{
	if (!arena || !mark.block || mark.used > mark.block->capacity) {
		return;
	}
	mark.block->used = mark.used;
	for (ArenaBlock* b = mark.block->next; b != NULL; b = b->next) {
		b->used = 0;
	}
	arena->current = mark.block;
	arena->last_alloc = NULL;
	arena->last_alloc_size = 0;
}

void arena_reset(Arena* arena)
{
	if (!arena || !arena->head) return;
	for (ArenaBlock* b = arena->head; b != NULL; b = b->next) {
		b->used = 0;
	}
	arena->current = arena->head;
	arena->last_alloc = NULL;
	arena->last_alloc_size = 0;
}

void arena_free(Arena* arena)
{
	if (!arena) return;
	ArenaBlock* b = arena->head;
	while (b != NULL) {
		ArenaBlock* next = b->next;
		free(b);
		b = next;
	}
	arena->head = NULL;
	arena->current = NULL;
	arena->default_block_size = 0;
	arena->last_alloc = NULL;
	arena->last_alloc_size = 0;
}

void* arena_alloc_array_aligned(Arena* arena, size_t count, size_t elem_size, size_t align)
{
	if (count == 0 || elem_size == 0) {
		return NULL;
	}
	if (count > SIZE_MAX / elem_size) {
		return NULL;
	}
	return arena_alloc_aligned(arena, count * elem_size, align);
}


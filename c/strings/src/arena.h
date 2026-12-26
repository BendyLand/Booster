#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ARENA_DEFAULT_BLOCK_SIZE (64 * 1024)

typedef struct ArenaBlock
{
	struct ArenaBlock* next;
	size_t used;
	size_t capacity;
	uint8_t data[];
} ArenaBlock;

typedef struct Arena
{
	ArenaBlock* head;
	ArenaBlock* current;
	size_t default_block_size;
	void* last_alloc;
	size_t last_alloc_size;
} Arena;

typedef struct ArenaMark
{
	ArenaBlock* block;
	size_t used;
} ArenaMark;

bool arena_init(Arena* arena, size_t default_block_size);
void* arena_alloc_aligned(Arena* arena, size_t size, size_t align);
void* arena_alloc(Arena* arena, size_t size);
void* arena_realloc_aligned(
	Arena* arena,
	void* old_ptr,
	size_t old_size,
	size_t new_size,
	size_t align
);
ArenaMark arena_mark(const Arena* arena);
void arena_rewind(Arena* arena, ArenaMark mark);
void arena_reset(Arena* arena);
void arena_free(Arena* arena);
void* arena_alloc_array_aligned(Arena* arena, size_t count, size_t elem_size, size_t align);

#define ARENA_PUSH_ARRAY(arena, T, count)                                                          \
	((T*)arena_alloc_array_aligned((arena), (count), sizeof(T), _Alignof(T)))

#define ARENA_PUSH(arena, T)                                                                       \
	((T*)arena_alloc_aligned((arena), sizeof(T), _Alignof(T)))


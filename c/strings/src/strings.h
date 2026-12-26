#pragma once

#include <stdint.h>
#include <stdlib.h>
#include "arena.h"

#define STR_DEFAULT_CAP 10
#define STR_SSO_CAPACITY 31

typedef enum STR_ERROR
{
	STR_OK = 0,
	STR_MALLOC_FAILURE = 1,
	STR_INVALID_CAPACITY = 2,
	STR_REALLOC_FAILURE = 3,
	STR_INVALID_FREE = 4,
	STR_INVALID_MOVE = 5,
	STR_INVALID_SLICE = 6,
	STR_INVALID_CONTAINER = 7,
	STR_TOO_LONG = 8,
	STR_INVALID_INPUT = 9,
	STR_INVALID_ARENA = 10,
} STR_ERROR;

typedef enum STR_STORAGE_TYPE
{
	STR_STORAGE_INVALID = 0,
	STR_STORAGE_SMALL = 1,
	STR_STORAGE_HEAP = 2,
	STR_STORAGE_ARENA = 3,
} STR_STORAGE_TYPE;

typedef struct String
{
	union
	{
		struct
		{
			char* data;
			size_t length;
			size_t capacity;
		} heap;
		struct
		{
			char data[STR_SSO_CAPACITY];
			uint8_t length;
		} small;
		struct
		{
			char* data;
			size_t length;
			size_t capacity;
			Arena* arena;
		} arena;
	} storage;
	STR_STORAGE_TYPE type;
} String;

// Accessors
const char* string_data(const String* str);
size_t string_length(const String* str);
size_t string_capacity(const String* str);

// Setup (SSO / Heap)
STR_ERROR string_init_empty(String* str);
STR_ERROR string_init_from(String* str, const char* text);
STR_ERROR string_init_w_cap(String* str, size_t cap);

// Setup (Arena-backed buffer for existing String)
STR_ERROR string_arena_init_empty(String* str, Arena* arena);
STR_ERROR string_arena_init_from(String* str, Arena* arena, const char* text);
STR_ERROR string_arena_init_w_cap(String* str, Arena* arena, size_t cap);
STR_ERROR string_arena_duplicate(const String* src, String* dst, Arena* arena);

// Setup (Both String struct and buffer allocated in Arena)
String* string_arena_new_empty(Arena* arena);
String* string_arena_new_from(Arena* arena, const char* text);
String* string_arena_new_w_cap(Arena* arena, size_t cap);

// Maintenance
STR_ERROR string_grow_capacity(String* str, size_t cap);
STR_ERROR string_duplicate(const String* src, String* dst);
STR_ERROR string_move(String* src, String* dst);

// Manipulation
STR_ERROR string_append(String* str, const char* text);
STR_ERROR string_clear(String* str);
STR_ERROR string_slice_to(String* str, size_t to);
STR_ERROR string_slice_from(String* str, size_t from);
STR_ERROR string_slice(String* str, size_t from, size_t to);

// Teardown
STR_ERROR string_free(String* str);

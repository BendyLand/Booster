#include <stdint.h>
#include <string.h>
#include "strings.h"

static int string_is_valid(const String* str)
{
	if (!str) return 0;
	if (str->type == STR_STORAGE_SMALL) return 1;
	if (str->type == STR_STORAGE_HEAP) return str->storage.heap.data != NULL;
	if (str->type == STR_STORAGE_ARENA) {
		return str->storage.arena.arena != NULL &&
			str->storage.arena.arena->head != NULL &&
			str->storage.arena.data != NULL &&
			str->storage.arena.capacity > 0;
	}
	return 0;
}

static char* string_buf_mut(String* str)
{
	if (str->type == STR_STORAGE_SMALL) {
		return str->storage.small.data;
	}
	if (str->type == STR_STORAGE_ARENA) {
		return str->storage.arena.data;
	}
	return str->storage.heap.data;
}

static void string_set_length(String* str, size_t len)
{
	if (str->type == STR_STORAGE_SMALL) {
		str->storage.small.length = (uint8_t)len;
	}
	else if (str->type == STR_STORAGE_ARENA) {
		str->storage.arena.length = len;
	}
	else {
		str->storage.heap.length = len;
	}
}

const char* string_data(const String* str)
{
	if (!string_is_valid(str)) return NULL;
	if (str->type == STR_STORAGE_SMALL) {
		return str->storage.small.data;
	}
	if (str->type == STR_STORAGE_ARENA) {
		return str->storage.arena.data;
	}
	return str->storage.heap.data;
}

size_t string_length(const String* str)
{
	if (!string_is_valid(str)) return 0;
	if (str->type == STR_STORAGE_SMALL) {
		return (size_t)str->storage.small.length;
	}
	if (str->type == STR_STORAGE_ARENA) {
		return str->storage.arena.length;
	}
	return str->storage.heap.length;
}

size_t string_capacity(const String* str)
{
	if (!string_is_valid(str)) return 0;
	if (str->type == STR_STORAGE_SMALL) {
		return STR_SSO_CAPACITY;
	}
	if (str->type == STR_STORAGE_ARENA) {
		return str->storage.arena.capacity;
	}
	return str->storage.heap.capacity;
}

STR_ERROR string_init_empty(String* str)
{
	if (!str) return STR_INVALID_CONTAINER;
	str->type = STR_STORAGE_SMALL;
	str->storage.small.data[0] = '\0';
	str->storage.small.length = 0;
	return STR_OK;
}

STR_ERROR string_init_from(String* str, const char* text)
{
	if (!str) return STR_INVALID_CONTAINER;
	if (!text) return STR_INVALID_INPUT;
	size_t len = strlen(text);
	if (len < STR_SSO_CAPACITY) {
		str->type = STR_STORAGE_SMALL;
		memcpy(str->storage.small.data, text, len);
		str->storage.small.data[len] = '\0';
		str->storage.small.length = (uint8_t)len;
		return STR_OK;
	}
	if (len > SIZE_MAX / 2) {
		str->type = STR_STORAGE_INVALID;
		return STR_TOO_LONG;
	}
	size_t cap = len * 2;
	char* buf = (char*)malloc(cap);
	if (!buf) {
		str->type = STR_STORAGE_INVALID;
		str->storage.heap.data = NULL;
		return STR_MALLOC_FAILURE;
	}
	memcpy(buf, text, len);
	buf[len] = '\0';
	str->type = STR_STORAGE_HEAP;
	str->storage.heap.data = buf;
	str->storage.heap.length = len;
	str->storage.heap.capacity = cap;
	return STR_OK;
}

STR_ERROR string_init_w_cap(String* str, size_t cap)
{
	if (!str) return STR_INVALID_CONTAINER;
	if (cap == 0) return STR_INVALID_CAPACITY;
	if (cap <= STR_SSO_CAPACITY) {
		str->type = STR_STORAGE_SMALL;
		str->storage.small.data[0] = '\0';
		str->storage.small.length = 0;
		return STR_OK;
	}
	char* buf = (char*)malloc(cap);
	if (!buf) {
		str->type = STR_STORAGE_INVALID;
		str->storage.heap.data = NULL;
		return STR_MALLOC_FAILURE;
	}
	buf[0] = '\0';
	str->type = STR_STORAGE_HEAP;
	str->storage.heap.data = buf;
	str->storage.heap.length = 0;
	str->storage.heap.capacity = cap;
	return STR_OK;
}

STR_ERROR string_arena_init_empty(String* str, Arena* arena)
{
	return string_arena_init_w_cap(str, arena, STR_DEFAULT_CAP);
}

STR_ERROR string_arena_init_w_cap(String* str, Arena* arena, size_t cap)
{
	if (!str) return STR_INVALID_CONTAINER;
	if (!arena || !arena->head) return STR_INVALID_ARENA;
	if (cap == 0) return STR_INVALID_CAPACITY;
	char* buf = (char*)arena_alloc_aligned(arena, cap, 1);
	if (!buf) {
		str->type = STR_STORAGE_INVALID;
		str->storage.arena.data = NULL;
		return STR_MALLOC_FAILURE;
	}
	buf[0] = '\0';
	str->type = STR_STORAGE_ARENA;
	str->storage.arena.data = buf;
	str->storage.arena.length = 0;
	str->storage.arena.capacity = cap;
	str->storage.arena.arena = arena;
	return STR_OK;
}

STR_ERROR string_arena_init_from(String* str, Arena* arena, const char* text)
{
	if (!str) return STR_INVALID_CONTAINER;
	if (!arena || !arena->head) return STR_INVALID_ARENA;
	if (!text) return STR_INVALID_INPUT;
	size_t len = strlen(text);
	if (len == SIZE_MAX) {
		str->type = STR_STORAGE_INVALID;
		return STR_TOO_LONG;
	}
	size_t cap = len + 1;
	char* buf = (char*)arena_alloc_aligned(arena, cap, 1);
	if (!buf) {
		str->type = STR_STORAGE_INVALID;
		str->storage.arena.data = NULL;
		return STR_MALLOC_FAILURE;
	}
	memcpy(buf, text, len);
	buf[len] = '\0';
	str->type = STR_STORAGE_ARENA;
	str->storage.arena.data = buf;
	str->storage.arena.length = len;
	str->storage.arena.capacity = cap;
	str->storage.arena.arena = arena;
	return STR_OK;
}

STR_ERROR string_arena_duplicate(const String* src, String* dst, Arena* arena)
{
	if (!string_is_valid(src) || !dst) return STR_INVALID_CONTAINER;
	if (!arena || !arena->head) return STR_INVALID_ARENA;
	if (src == dst) return STR_OK;
	size_t len = string_length(src);
	const char* src_buf = string_data(src);
	size_t cap = len + 1;
	char* buf = (char*)arena_alloc_aligned(arena, cap, 1);
	if (!buf) {
		dst->type = STR_STORAGE_INVALID;
		dst->storage.arena.data = NULL;
		return STR_MALLOC_FAILURE;
	}
	memcpy(buf, src_buf, len + 1);
	dst->type = STR_STORAGE_ARENA;
	dst->storage.arena.data = buf;
	dst->storage.arena.length = len;
	dst->storage.arena.capacity = cap;
	dst->storage.arena.arena = arena;
	return STR_OK;
}

String* string_arena_new_empty(Arena* arena)
{
	if (!arena || !arena->head) return NULL;
	ArenaMark mark = arena_mark(arena);
	String* str = ARENA_PUSH(arena, String);
	if (!str) return NULL;
	if (string_arena_init_empty(str, arena) != STR_OK) {
		arena_rewind(arena, mark);
		return NULL;
	}
	return str;
}

String* string_arena_new_from(Arena* arena, const char* text)
{
	if (!arena || !arena->head || !text) return NULL;
	ArenaMark mark = arena_mark(arena);
	String* str = ARENA_PUSH(arena, String);
	if (!str) return NULL;
	if (string_arena_init_from(str, arena, text) != STR_OK) {
		arena_rewind(arena, mark);
		return NULL;
	}
	return str;
}

String* string_arena_new_w_cap(Arena* arena, size_t cap)
{
	if (!arena || !arena->head || cap == 0) return NULL;
	ArenaMark mark = arena_mark(arena);
	String* str = ARENA_PUSH(arena, String);
	if (!str) return NULL;
	if (string_arena_init_w_cap(str, arena, cap) != STR_OK) {
		arena_rewind(arena, mark);
		return NULL;
	}
	return str;
}

STR_ERROR string_grow_capacity(String* str, size_t cap)
{
	if (!string_is_valid(str)) return STR_INVALID_CONTAINER;
	if (str->type == STR_STORAGE_SMALL) {
		if (cap <= STR_SSO_CAPACITY) {
			return STR_INVALID_CAPACITY;
		}
		size_t len = str->storage.small.length;
		char* temp = (char*)malloc(cap);
		if (!temp) {
			return STR_MALLOC_FAILURE;
		}
		memcpy(temp, str->storage.small.data, len + 1);
		str->type = STR_STORAGE_HEAP;
		str->storage.heap.data = temp;
		str->storage.heap.length = len;
		str->storage.heap.capacity = cap;
		return STR_OK;
	}
	if (str->type == STR_STORAGE_ARENA) {
		if (cap <= str->storage.arena.capacity) {
			return STR_INVALID_CAPACITY;
		}
		char* temp = (char*)arena_realloc_aligned(
			str->storage.arena.arena,
			str->storage.arena.data,
			str->storage.arena.capacity,
			cap,
			1
		);
		if (!temp) {
			return STR_MALLOC_FAILURE;
		}
		str->storage.arena.data = temp;
		str->storage.arena.capacity = cap;
		return STR_OK;
	}
	if (cap <= str->storage.heap.capacity) {
		return STR_INVALID_CAPACITY;
	}
	char* temp = (char*)realloc(str->storage.heap.data, cap);
	if (!temp) {
		return STR_REALLOC_FAILURE;
	}
	str->storage.heap.data = temp;
	str->storage.heap.capacity = cap;
	return STR_OK;
}

STR_ERROR string_duplicate(const String* src, String* dst)
{
	if (!string_is_valid(src) || !dst) return STR_INVALID_CONTAINER;
	if (src == dst) return STR_OK;
	size_t len = string_length(src);
	const char* src_buf = string_data(src);
	if (len < STR_SSO_CAPACITY) {
		dst->type = STR_STORAGE_SMALL;
		memcpy(dst->storage.small.data, src_buf, len);
		dst->storage.small.data[len] = '\0';
		dst->storage.small.length = (uint8_t)len;
		return STR_OK;
	}
	size_t cap = string_capacity(src);
	char* buf = (char*)malloc(cap);
	if (!buf) {
		dst->type = STR_STORAGE_INVALID;
		dst->storage.heap.data = NULL;
		return STR_MALLOC_FAILURE;
	}
	memcpy(buf, src_buf, len);
	buf[len] = '\0';
	dst->type = STR_STORAGE_HEAP;
	dst->storage.heap.data = buf;
	dst->storage.heap.length = len;
	dst->storage.heap.capacity = cap;
	return STR_OK;
}

STR_ERROR string_move(String* src, String* dst)
{
	if (!string_is_valid(src) || !dst) return STR_INVALID_MOVE;
	if (src == dst) return STR_OK;
	if (src->type == STR_STORAGE_SMALL) {
		uint8_t len = src->storage.small.length;
		dst->type = STR_STORAGE_SMALL;
		memcpy(dst->storage.small.data, src->storage.small.data, len + 1);
		dst->storage.small.length = len;
		src->type = STR_STORAGE_INVALID;
		src->storage.small.data[0] = '\0';
		src->storage.small.length = 0;
	}
	else if (src->type == STR_STORAGE_ARENA) {
		dst->type = STR_STORAGE_ARENA;
		dst->storage.arena = src->storage.arena;
		src->type = STR_STORAGE_INVALID;
		src->storage.arena.data = NULL;
		src->storage.arena.length = 0;
		src->storage.arena.capacity = 0;
		src->storage.arena.arena = NULL;
	}
	else {
		dst->type = STR_STORAGE_HEAP;
		dst->storage.heap.data = src->storage.heap.data;
		dst->storage.heap.length = src->storage.heap.length;
		dst->storage.heap.capacity = src->storage.heap.capacity;
		src->type = STR_STORAGE_INVALID;
		src->storage.heap.data = NULL;
		src->storage.heap.length = 0;
		src->storage.heap.capacity = 0;
	}
	return STR_OK;
}

STR_ERROR string_free(String* str)
{
	if (!string_is_valid(str)) {
		return STR_INVALID_FREE;
	}
	if (str->type == STR_STORAGE_HEAP) {
		free(str->storage.heap.data);
		str->storage.heap.data = NULL;
		str->storage.heap.length = 0;
		str->storage.heap.capacity = 0;
	}
	else if (str->type == STR_STORAGE_ARENA) {
		str->storage.arena.data = NULL;
		str->storage.arena.length = 0;
		str->storage.arena.capacity = 0;
		str->storage.arena.arena = NULL;
	}
	else {
		str->storage.small.data[0] = '\0';
		str->storage.small.length = 0;
	}
	str->type = STR_STORAGE_INVALID;
	return STR_OK;
}

STR_ERROR string_append(String* str, const char* text)
{
	if (!string_is_valid(str)) return STR_INVALID_CONTAINER;
	if (!text) return STR_INVALID_INPUT;
	size_t cur_len = string_length(str);
	size_t suffix_len = strlen(text);
	if (suffix_len > SIZE_MAX - cur_len) return STR_TOO_LONG;
	size_t new_len = cur_len + suffix_len;

	if (str->type == STR_STORAGE_SMALL) {
		if (new_len < STR_SSO_CAPACITY) {
			memmove(str->storage.small.data + cur_len, text, suffix_len);
			str->storage.small.data[new_len] = '\0';
			str->storage.small.length = (uint8_t)new_len;
			return STR_OK;
		}
		if (new_len >= SIZE_MAX / 2) return STR_TOO_LONG;
		size_t new_cap = (new_len + 1) * 2;
		char* temp = (char*)malloc(new_cap);
		if (!temp) {
			return STR_MALLOC_FAILURE;
		}
		memcpy(temp, str->storage.small.data, cur_len);
		memcpy(temp + cur_len, text, suffix_len);
		temp[new_len] = '\0';
		str->type = STR_STORAGE_HEAP;
		str->storage.heap.data = temp;
		str->storage.heap.length = new_len;
		str->storage.heap.capacity = new_cap;
		return STR_OK;
	}

	if (str->type == STR_STORAGE_ARENA) {
		if (new_len >= str->storage.arena.capacity) {
			if (new_len >= SIZE_MAX / 2) return STR_TOO_LONG;
			size_t new_cap = (new_len + 1) * 2;
			char* temp = (char*)arena_realloc_aligned(
				str->storage.arena.arena,
				str->storage.arena.data,
				str->storage.arena.capacity,
				new_cap,
				1
			);
			if (!temp) {
				return STR_MALLOC_FAILURE;
			}
			str->storage.arena.data = temp;
			str->storage.arena.capacity = new_cap;
		}
		memmove(str->storage.arena.data + cur_len, text, suffix_len);
		str->storage.arena.data[new_len] = '\0';
		str->storage.arena.length = new_len;
		return STR_OK;
	}

	if (new_len >= str->storage.heap.capacity) {
		if (new_len >= SIZE_MAX / 2) return STR_TOO_LONG;
		uintptr_t text_addr = (uintptr_t)text;
		uintptr_t buf_start = (uintptr_t)str->storage.heap.data;
		uintptr_t buf_end = buf_start + str->storage.heap.capacity;
		int is_self = (text_addr >= buf_start && text_addr < buf_end);
		size_t text_offset = is_self ? (size_t)(text_addr - buf_start) : 0;
		size_t new_cap = (new_len + 1) * 2;
		char* temp = (char*)realloc(str->storage.heap.data, new_cap);
		if (!temp) {
			return STR_REALLOC_FAILURE;
		}
		str->storage.heap.data = temp;
		str->storage.heap.capacity = new_cap;
		if (is_self) {
			text = str->storage.heap.data + text_offset;
		}
	}
	memmove(str->storage.heap.data + cur_len, text, suffix_len);
	str->storage.heap.data[new_len] = '\0';
	str->storage.heap.length = new_len;
	return STR_OK;
}

STR_ERROR string_clear(String* str)
{
	if (!string_is_valid(str)) return STR_INVALID_CONTAINER;
	string_buf_mut(str)[0] = '\0';
	string_set_length(str, 0);
	return STR_OK;
}

STR_ERROR string_slice_to(String* str, size_t to)
{
	if (!string_is_valid(str)) return STR_INVALID_CONTAINER;
	if (to > string_length(str)) {
		return STR_INVALID_SLICE;
	}
	string_buf_mut(str)[to] = '\0';
	string_set_length(str, to);
	return STR_OK;
}

STR_ERROR string_slice_from(String* str, size_t from)
{
	if (!string_is_valid(str)) return STR_INVALID_CONTAINER;
	size_t len = string_length(str);
	if (from > len) {
		return STR_INVALID_SLICE;
	}
	size_t new_len = len - from;
	char* buf = string_buf_mut(str);
	memmove(buf, buf + from, new_len);
	buf[new_len] = '\0';
	string_set_length(str, new_len);
	return STR_OK;
}

STR_ERROR string_slice(String* str, size_t from, size_t to)
{
	if (!string_is_valid(str)) return STR_INVALID_CONTAINER;
	size_t len = string_length(str);
	if (from > to || to > len) {
		return STR_INVALID_SLICE;
	}
	size_t new_len = to - from;
	char* buf = string_buf_mut(str);
	memmove(buf, buf + from, new_len);
	buf[new_len] = '\0';
	string_set_length(str, new_len);
	return STR_OK;
}


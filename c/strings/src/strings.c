#include <stdint.h>
#include <string.h>
#include "strings.h"

STR_ERROR string_init_empty(String* str)
{
	if (!str) return STR_INVALID_CONTAINER;
	str->data = (char*)malloc(STR_DEFAULT_CAP);
	if (!str->data) {
		return STR_MALLOC_FAILURE;
	}
	str->data[0] = '\0';
	str->length = 0;
	str->capacity = STR_DEFAULT_CAP;
	return STR_OK;
}

STR_ERROR string_init_from(String* str, const char* text)
{
	if (!str) return STR_INVALID_CONTAINER;
	if (!text) return STR_INVALID_INPUT;
	size_t len = strlen(text);
	size_t cap;
	if (len <= SIZE_MAX / 2) {
		cap = len > 0 ? len * 2 : STR_DEFAULT_CAP;
	}
	else return STR_TOO_LONG;
	str->data = (char*)malloc(cap);
	if (!str->data) {
		return STR_MALLOC_FAILURE;
	}
	memcpy(str->data, text, len);
	str->data[len] = '\0';
	str->length = len;
	str->capacity = cap;
	return STR_OK;
}

STR_ERROR string_init_w_cap(String* str, size_t cap)
{
	if (!str) return STR_INVALID_CONTAINER;
	if (cap == 0) return STR_INVALID_CAPACITY;
	str->data = (char*)malloc(cap);
	if (!str->data) {
		return STR_MALLOC_FAILURE;
	}
	str->data[0] = '\0';
	str->length = 0;
	str->capacity = cap;
	return STR_OK;
}

STR_ERROR string_grow_capacity(String* str, size_t cap)
{
	if (!str || !str->data) return STR_INVALID_CONTAINER;
	if (cap <= str->capacity) {
		return STR_INVALID_CAPACITY;
	}
	char* temp = (char*)realloc(str->data, cap);
	if (!temp) {
		return STR_REALLOC_FAILURE;
	}
	str->data = temp;
	str->capacity = cap;
	return STR_OK;
}

STR_ERROR string_duplicate(const String* src, String* dst)
{
	if (!src || !src->data || !dst) return STR_INVALID_CONTAINER;
	if (src == dst) return STR_OK;
	dst->data = (char*)malloc(src->capacity);
	if (!dst->data) {
		return STR_MALLOC_FAILURE;
	}
	memcpy(dst->data, src->data, src->length);
	dst->data[src->length] = '\0';
	dst->capacity = src->capacity;
	dst->length = src->length;
	return STR_OK;
}

STR_ERROR string_move(String* src, String* dst)
{
	if (!src || !src->data || !dst) return STR_INVALID_MOVE;
	if (src == dst) return STR_OK;
	dst->data = src->data;
	dst->capacity = src->capacity;
	dst->length = src->length;
	src->length = 0;
	src->capacity = 0;
	src->data = NULL;
	return STR_OK;
}

STR_ERROR string_free(String* str)
{
	if (str && str->data) {
		free(str->data);
		str->data = NULL;
		str->length = 0;
		str->capacity = 0;
		return STR_OK;
	}
	return STR_INVALID_FREE;
}

STR_ERROR string_append(String* str, const char* text)
{
	if (!str || !str->data) return STR_INVALID_CONTAINER;
	if (!text) return STR_INVALID_INPUT;
	size_t suffix_len = strlen(text);
	if (suffix_len > SIZE_MAX - str->length) return STR_TOO_LONG;
	size_t new_len = str->length + suffix_len;
	if (new_len >= str->capacity) {
		if (new_len >= SIZE_MAX / 2) return STR_TOO_LONG;
		uintptr_t text_addr = (uintptr_t)text;
		uintptr_t buf_start = (uintptr_t)str->data;
		uintptr_t buf_end = buf_start + str->capacity;
		int is_self = (text_addr >= buf_start && text_addr < buf_end);
		size_t text_offset = is_self ? (size_t)(text_addr - buf_start) : 0;
		size_t new_cap = (new_len + 1) * 2;
		char* temp = (char*)realloc(str->data, new_cap);
		if (!temp) {
			return STR_REALLOC_FAILURE;
		}
		str->data = temp;
		str->capacity = new_cap;
		if (is_self) {
			text = str->data + text_offset;
		}
	}
	memcpy(str->data + str->length, text, suffix_len);
	str->data[new_len] = '\0';
	str->length = new_len;
	return STR_OK;
}

STR_ERROR string_clear(String* str)
{
	if (!str || !str->data) return STR_INVALID_CONTAINER;
	str->data[0] = '\0';
	str->length = 0;
	return STR_OK;
}

STR_ERROR string_slice_to(String* str, size_t to)
{
	if (!str || !str->data) return STR_INVALID_CONTAINER;
	if (to > str->length) {
		return STR_INVALID_SLICE;
	}
	str->data[to] = '\0';
	str->length = to;
	return STR_OK;
}

STR_ERROR string_slice_from(String* str, size_t from)
{
	if (!str || !str->data) return STR_INVALID_CONTAINER;
	if (from > str->length) {
		return STR_INVALID_SLICE;
	}
	size_t new_len = str->length - from;
	memmove(str->data, str->data + from, new_len);
	str->data[new_len] = '\0';
	str->length = new_len;
	return STR_OK;
}

STR_ERROR string_slice(String* str, size_t from, size_t to)
{
	if (!str || !str->data) return STR_INVALID_CONTAINER;
	if (from > to || to > str->length) {
		return STR_INVALID_SLICE;
	}
	size_t new_len = to - from;
	memmove(str->data, str->data + from, new_len);
	str->data[new_len] = '\0';
	str->length = new_len;
	return STR_OK;
}


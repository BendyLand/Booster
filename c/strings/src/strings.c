#include <string.h>
#include "strings.h"

STR_ERROR string_init_empty(String* str)
{
	str->data = (char*)malloc(DEFAULT_CAP);
	if (!str->data) {
		return MALLOC_FAILURE;
	}
	str->data[0] = '\0';
	str->length = 0;
	str->capacity = DEFAULT_CAP;
	return OK;
}

STR_ERROR string_init_from(String* str, const char* text)
{
	size_t len = strlen(text);
	size_t cap = len > 0 ? len * 2 : DEFAULT_CAP;
	str->data = (char*)malloc(cap);
	if (!str->data) {
		return MALLOC_FAILURE;
	}
	memcpy(str->data, text, len);
	str->data[len] = '\0';
	str->length = len;
	str->capacity = cap;
	return OK;
}

STR_ERROR string_init_w_cap(String* str, size_t cap)
{
	if (cap == 0) return INVALID_CAPACITY;
	str->data = (char*)malloc(cap);
	if (!str->data) {
		return MALLOC_FAILURE;
	}
	str->data[0] = '\0';
	str->length = 0;
	str->capacity = cap;
	return OK;
}

STR_ERROR string_grow_capacity(String* str, size_t cap)
{
	if (cap <= str->capacity) {
		return INVALID_CAPACITY;
	}
	char* temp = (char*)realloc(str->data, cap);
	if (!temp) {
		return REALLOC_FAILURE;
	}
	str->data = temp;
	temp = NULL;
	str->capacity = cap;
	return OK;
}

STR_ERROR string_duplicate(String* src, String* dst)
{
	dst->data = (char*)malloc(src->capacity);
	if (!dst->data) {
		return MALLOC_FAILURE;
	}
	strncpy(dst->data, src->data, src->length);
	dst->data[src->length] = '\0';
	dst->capacity = src->capacity;
	dst->length = src->length;
	return OK;
}

STR_ERROR string_move(String* src, String* dst)
{
	if (!src || !src->data || !dst) return INVALID_MOVE;
	if (src == dst) return OK;
	dst->data = src->data;
	dst->capacity = src->capacity;
	dst->length = src->length;
	src->length = 0;
	src->capacity = 0;
	src->data = NULL;
	src = NULL;
	return OK;
}

STR_ERROR string_free(String* str)
{
	if (str && str->data) {
		free(str->data);
		str->data = NULL;
		str->length = 0;
		str->capacity = 0;
		return OK;
	}
	return INVALID_FREE;
}

STR_ERROR string_append(String* str, const char* text)
{
	size_t suffix_len = strlen(text);
	size_t new_len = str->length + suffix_len;
	if (new_len >= str->capacity) {
		size_t new_cap = (new_len + 1) * 2;
		char* temp = (char*)realloc(str->data, new_cap);
		if (!temp) {
			return REALLOC_FAILURE;
		}
		str->data = temp;
		str->capacity = new_cap;
	}
	memcpy(str->data + str->length, text, suffix_len);
	str->data[new_len] = '\0';
	str->length = new_len;
	return OK;
}

STR_ERROR string_clear(String* str)
{
	str->data[0] = '\0';
	str->length = 0;
	return OK;
}

STR_ERROR string_slice_to(String* str, size_t to)
{
	if (to > str->length) {
		return INVALID_SLICE;
	}
	str->data[to] = '\0';
	str->length = to;
	return OK;
}

STR_ERROR string_slice_from(String* str, size_t from)
{
	if (from > str->length) {
		return INVALID_SLICE;
	}
	size_t new_len = str->length - from;
	memmove(str->data, str->data + from, new_len);
	str->data[new_len] = '\0';
	str->length = new_len;
	return OK;
}

STR_ERROR string_slice(String* str, size_t from, size_t to)
{
	if (from > to || to > str->length) {
		return INVALID_SLICE;
	}
	size_t new_len = to - from;
	memmove(str->data, str->data + from, new_len);
	str->data[new_len] = '\0';
	str->length = new_len;
	return OK;
}


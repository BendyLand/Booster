#include <stdint.h>
#include <string.h>
#include "strings.h"

static int string_is_valid(const String* str)
{
	if (!str) return 0;
	if (str->type == STR_STORAGE_SMALL) return 1;
	if (str->type == STR_STORAGE_HEAP) return str->storage.heap.data != NULL;
	return 0;
}

static char* string_buf_mut(String* str)
{
	return (str->type == STR_STORAGE_SMALL) ? str->storage.small.data : str->storage.heap.data;
}

static void string_set_length(String* str, size_t len)
{
	if (str->type == STR_STORAGE_SMALL) {
		str->storage.small.length = (uint8_t)len;
	}
	else {
		str->storage.heap.length = len;
	}
}

const char* string_data(const String* str)
{
	if (!string_is_valid(str)) return NULL;
	return (str->type == STR_STORAGE_SMALL) ? str->storage.small.data : str->storage.heap.data;
}

size_t string_length(const String* str)
{
	if (!string_is_valid(str)) return 0;
	return (str->type == STR_STORAGE_SMALL) ? (size_t)str->storage.small.length : str->storage.heap.length;
}

size_t string_capacity(const String* str)
{
	if (!string_is_valid(str)) return 0;
	return (str->type == STR_STORAGE_SMALL) ? STR_SSO_CAPACITY : str->storage.heap.capacity;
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
	size_t cap = src->storage.heap.capacity;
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


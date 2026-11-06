#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>

typedef struct PangeaInspectorJSON
{
	char* bytes;
	size_t capacity, length;
	bool overflow;
} PangeaInspectorJSON;

static inline void InspectorJSON_Append(PangeaInspectorJSON* json, const char* format, ...)
{
	if (json->overflow || json->length >= json->capacity) return;
	va_list arguments;
	va_start(arguments, format);
	int count = vsnprintf(json->bytes + json->length, json->capacity - json->length, format, arguments);
	va_end(arguments);
	if (count < 0 || (size_t)count >= json->capacity - json->length) { json->overflow = true; return; }
	json->length += (size_t)count;
}

static inline void InspectorJSON_String(PangeaInspectorJSON* json, const char* text)
{
	InspectorJSON_Append(json, "\"");
	for (const unsigned char* at = (const unsigned char*)(text ? text : ""); *at; at++)
	{
		if (*at == '"' || *at == '\\') InspectorJSON_Append(json, "\\%c", *at);
		else if (*at < 32) InspectorJSON_Append(json, "\\u%04x", *at);
		else InspectorJSON_Append(json, "%c", *at);
	}
	InspectorJSON_Append(json, "\"");
}

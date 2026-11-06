#pragma once

static inline int ParseDirectPlayerCount(const char* text)
{
	return text && text[0] == '2' && text[1] == '\0' ? 2 : 1;
}

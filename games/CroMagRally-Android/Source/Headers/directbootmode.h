#pragma once

static inline int CroMagDirectBootMode(const char* mode)
{
	if (!mode) return GAME_MODE_PRACTICE;
	if (strcmp(mode, "race") == 0) return GAME_MODE_MULTIPLAYERRACE;
	if (strcmp(mode, "tag1") == 0) return GAME_MODE_TAG1;
	if (strcmp(mode, "tag2") == 0) return GAME_MODE_TAG2;
	if (strcmp(mode, "survival") == 0) return GAME_MODE_SURVIVAL;
	if (strcmp(mode, "capture") == 0) return GAME_MODE_CAPTUREFLAG;
	return GAME_MODE_PRACTICE;
}

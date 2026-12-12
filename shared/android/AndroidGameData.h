#ifndef PANGEA_ANDROID_GAME_DATA_H
#define PANGEA_ANDROID_GAME_DATA_H

#include "CompilerSupport/filesystem.h"

#ifdef __ANDROID__
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_system.h>
#include <SDL3/SDL_stdinc.h>
#endif

inline void PangeaConfigureAndroid()
{
#ifdef __ANDROID__
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    if (const char* storage = SDL_GetAndroidInternalStoragePath())
        SDL_setenv_unsafe("XDG_CONFIG_HOME", storage, 1);
#endif
}

inline fs::path PangeaBundledDataPath()
{
#ifdef __ANDROID__
    if (const char* storage = SDL_GetAndroidInternalStoragePath())
        return fs::path(storage) / "BundledGameData";
#endif
    return "Data";
}

#endif

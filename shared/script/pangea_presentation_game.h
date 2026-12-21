#pragma once

#ifdef PANGEA_ENABLE_SCRIPTING
#include "pangea_presentation.h"
#define SCRIPT_CUSTOM_SOUND_REFERENCE (-1)
void ScriptPresentation_Configure(void);
void ScriptPresentation_Draw(void);
int ScriptPresentation_PlaySound(int effect, const PangeaPresentationOptions* options);
bool ScriptPresentation_SoundPlaying(int channel, int effect);
void ScriptPresentation_StopSound(int channel, int effect);
void ScriptPresentation_PositionSound(int channel, int effect, float x, float y, float z);
void ScriptPresentation_ChannelStarted(int channel);
uint32_t ScriptPresentation_ChannelVersion(int channel);
PangeaPresentationStatus ScriptPresentation_PlayCustomSound(const char* id, const PangeaPresentationOptions* options, int* voice);
void ScriptPresentation_StopCustomSound(int voice);
bool ScriptPresentation_CustomSoundPlaying(int voice);
uint32_t ScriptPresentation_CustomSoundVersion(int voice);
void ScriptPresentation_PositionCustomSound(int voice, float x, float y, float z);
void ScriptPresentation_PauseCustomSounds(bool paused);
void ScriptPresentation_StopCustomSounds(void);
#else
static inline void ScriptPresentation_Configure(void) {}
static inline void ScriptPresentation_Draw(void) {}
static inline void ScriptPresentation_PauseCustomSounds(bool paused) { (void)paused; }
static inline void ScriptPresentation_StopCustomSounds(void) {}
#endif

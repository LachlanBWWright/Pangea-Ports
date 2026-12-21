#include "pangea_presentation_wav.inc"

#define SCRIPT_CUSTOM_SOUND_VOICES 8

typedef struct ScriptCustomSound
{
	SndChannelPtr channel;
	unsigned char* data;
	PangeaPresentationOptions options;
	uint32_t appliedVolume;
} ScriptCustomSound;

static ScriptCustomSound gScriptCustomSounds[SCRIPT_CUSTOM_SOUND_VOICES];
static uint32_t gScriptCustomSoundVersions[SCRIPT_CUSTOM_SOUND_VOICES];
static bool gScriptCustomSoundsPaused;

static bool IsCustomSoundId(const char* id)
{
	const char* first = id;
	for (; *id; id++)
	{
		bool alphanumeric = (*id >= 'a' && *id <= 'z') || (*id >= '0' && *id <= '9');
		if (alphanumeric || (id != first && (*id == '-' || *id == '_'))) continue;
		return false;
	}
	return id > first && id-first <= 48;
}

static uint32_t ScriptCustomSoundVolume(const PangeaPresentationOptions* options)
{
	uint32_t left = 256 * options->volume;
	uint32_t right = left;
#if defined(SCRIPT_CUSTOM_SOUND_SPATIAL)
	if (options->positional)
	{
		SCRIPT_AUDIO_POINT where = {options->x,options->y,options->z};
		SCRIPT_CUSTOM_SOUND_SPATIAL(&where,options->volume,&left,&right);
	}
#endif
	return ((uint32_t)(right * SCRIPT_CUSTOM_SOUND_GAIN) << 16) | (uint32_t)(left * SCRIPT_CUSTOM_SOUND_GAIN);
}

static void UpdateCustomSoundVolume(ScriptCustomSound* voice)
{
	uint32_t volume = ScriptCustomSoundVolume(&voice->options);
	if (voice->appliedVolume == volume) return;
	SndCommand command = {.cmd=volumeCmd,.param2=volume};
	SndDoImmediate(voice->channel,&command);
	voice->appliedVolume = volume;
}

PangeaPresentationStatus ScriptPresentation_PlayCustomSound(const char* id, const PangeaPresentationOptions* options, int* voice)
{
	if (!IsCustomSoundId(id)) return PANGEA_PRESENTATION_BAD_ARGUMENT;
	int slot = 0;
	while (slot<SCRIPT_CUSTOM_SOUND_VOICES && gScriptCustomSounds[slot].channel) slot++;
	if (slot==SCRIPT_CUSTOM_SOUND_VOICES) return PANGEA_PRESENTATION_CAPACITY;

	char path[96];
	SDL_snprintf(path,sizeof(path),":Scripts:assets:audio:%s.wav",id);
	unsigned char* data = LoadScriptWav(path,options->loop);
	if (!data) return PANGEA_PRESENTATION_ASSET_NOT_LOADED;
	SndChannelPtr channel = NULL;
	if (SndNewChannel(&channel,sampledSynth,initStereo,NULL) != noErr)
	{
		SDL_free(data);
		return PANGEA_PRESENTATION_CAPACITY;
	}
	gScriptCustomSounds[slot] = (ScriptCustomSound){.channel=channel,.data=data,.options=*options,.appliedVolume=UINT32_MAX};
	if (++gScriptCustomSoundVersions[slot]==0) ++gScriptCustomSoundVersions[slot];
	SndCommand start = {.cmd=bufferCmd,.ptr=(Ptr)data};
	if (SndDoImmediate(channel,&start) != noErr)
	{
		ScriptPresentation_StopCustomSound(slot);
		return PANGEA_PRESENTATION_CAPACITY;
	}
	SndCommand rate = {.cmd=rateMultiplierCmd,.param2=65536.0f*options->pitch};
	SndDoImmediate(channel,&rate);
	UpdateCustomSoundVolume(&gScriptCustomSounds[slot]);
	if (gScriptCustomSoundsPaused)
	{
		SndCommand pause = {.cmd=pommePausePlaybackCmd};
		SndDoImmediate(channel,&pause);
	}
	*voice = slot;
	return PANGEA_PRESENTATION_OK;
}

void ScriptPresentation_StopCustomSound(int voice)
{
	ScriptCustomSound* sound = &gScriptCustomSounds[voice];
	if (!sound->channel) return;
	SndDisposeChannel(sound->channel,true);
	SDL_free(sound->data);
	*sound = (ScriptCustomSound){0};
}

bool ScriptPresentation_CustomSoundPlaying(int voice)
{
	ScriptCustomSound* sound = &gScriptCustomSounds[voice];
	SCStatus status;
	if (!sound->channel) return false;
	if (SndChannelStatus(sound->channel,sizeof(status),&status) != noErr || !status.scChannelBusy)
	{
		ScriptPresentation_StopCustomSound(voice);
		return false;
	}
	if (!sound->options.positional) UpdateCustomSoundVolume(sound);
	return true;
}

uint32_t ScriptPresentation_CustomSoundVersion(int voice)
{
	return gScriptCustomSoundVersions[voice];
}

void ScriptPresentation_PositionCustomSound(int voice, float x, float y, float z)
{
	ScriptCustomSound* sound = &gScriptCustomSounds[voice];
	if (!sound->channel) return;
	sound->options.x=x;
	sound->options.y=y;
	sound->options.z=z;
	UpdateCustomSoundVolume(sound);
}

void ScriptPresentation_PauseCustomSounds(bool paused)
{
	gScriptCustomSoundsPaused = paused;
	SndCommand command = {.cmd=paused ? pommePausePlaybackCmd : pommeResumePlaybackCmd};
	for (int i=0; i<SCRIPT_CUSTOM_SOUND_VOICES; i++)
	{
		if (gScriptCustomSounds[i].channel) SndDoImmediate(gScriptCustomSounds[i].channel,&command);
	}
}

void ScriptPresentation_StopCustomSounds(void)
{
	for (int i=0; i<SCRIPT_CUSTOM_SOUND_VOICES; i++) ScriptPresentation_StopCustomSound(i);
}

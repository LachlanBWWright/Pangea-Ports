struct PangeaScriptPreparedModule
{
	PangeaScriptBackend *candidate,*previous;
	char path[PANGEA_SCRIPT_PATH_CAPACITY];
	uint32_t fingerprint;
};

void PangeaScript_DiscardStartupScript(PangeaScriptPreparedModule* prepared)
{
	if (!prepared) return;
	if (prepared->candidate) PangeaScriptBackend_Destroy(prepared->candidate);
	free(prepared);
}

PangeaScriptStatus PangeaScript_PrepareStartupScript(const char* path,PangeaScriptPreparedModule** output)
{
	if (!output) return PANGEA_SCRIPT_BAD_ARGUMENT;
	*output=NULL;
	if (!gInitialized || !gBackend) return PANGEA_SCRIPT_NOT_ENABLED;
	if (!path || !is_safe_script_path(path) || strlen(path)>=PANGEA_SCRIPT_PATH_CAPACITY) return PANGEA_SCRIPT_BAD_ARGUMENT;
	long size=0; char* source=read_text_file(path,&size);
	if (!source || size<=0) { free(source); set_diagnostic_error(PANGEA_SCRIPT_FILE_NOT_FOUND,"Prepared script is missing or empty"); return PANGEA_SCRIPT_FILE_NOT_FOUND; }
	PangeaScriptPreparedModule* next=calloc(1,sizeof(*next));
	if (!next) { free(source); return PANGEA_SCRIPT_BUDGET_EXCEEDED; }
	char error[PANGEA_SCRIPT_ERROR_CAPACITY]={0};
	PangeaScriptStatus status=PangeaScriptBackend_Stage(gBackend,source,&next->candidate,error,sizeof(error));
	if (status==PANGEA_SCRIPT_OK)
	{
		next->previous=gBackend;
		next->fingerprint=compute_runtime_fingerprint(gGameInfo.gameId,(const unsigned char*)source,(size_t)size);
		copy_string(next->path,sizeof(next->path),path);
		*output=next;
	}
	else { PangeaScript_DiscardStartupScript(next); set_diagnostic_error(status,error); }
	free(source); return status;
}

PangeaScriptStatus PangeaScript_CommitStartupScript(PangeaScriptPreparedModule* prepared)
{
	if (!prepared || !prepared->candidate || prepared->previous!=gBackend || gHasCurrentCallbackFrame) return PANGEA_SCRIPT_BAD_ARGUMENT;
	PangeaScriptFrameContext frame=gHasLastFrameContext ? gLastFrameContext : (PangeaScriptFrameContext){0};
	if (gScriptLoaded) { reset_level_config_objects(&frame); reset_scripted_objects(); }
	PangeaScriptBackend* previous=gBackend;
	gBackend=prepared->candidate; prepared->candidate=NULL;
	PangeaScriptBackend_Activate(gBackend,previous); PangeaScriptBackend_Destroy(previous);
	copy_string(gStartupScriptPath,sizeof(gStartupScriptPath),prepared->path);
	copy_string(gActiveScriptPath,sizeof(gActiveScriptPath),prepared->path);
	gRuntimeFingerprint=prepared->fingerprint;
	gScriptLoaded=true; gScriptsDisabled=false; gConsecutiveHookFailures=0;
	gLastError[0]='\0'; gLastRuntimeError[0]='\0';
	PangeaScript_DiscardStartupScript(prepared);
	set_error(PANGEA_SCRIPT_OK,""); return PANGEA_SCRIPT_OK;
}

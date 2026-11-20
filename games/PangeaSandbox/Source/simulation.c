#include "sandbox.h"
#include "animation.h"
#include "effects.h"
#include "input.h"
#include "attachments.h"
#include <stdio.h>

bool Sandbox_Step(float delta)
{
	Sandbox_InputCapture(gSession.ui.modal);
	Sandbox_InputStep();
	if (gSession.paused) return Sandbox_ApplyTransition();
	float activeDelta=gSession.physicsPaused ? 0 : delta;
	gSession.levelTime+=activeDelta;
	PangeaScriptFrameContext context={.levelNum=gSession.packaged ? gSession.currentScene : 0,.frameNum=++gSession.levelFrame,
		.deltaSeconds=activeDelta,.levelTimeSeconds=gSession.levelTime};
	PangeaScriptStatus status=PangeaScript_CallFrameHook(&context);
	if (status==PANGEA_SCRIPT_OK) status=Sandbox_DispatchObjects(&context);
	if (status!=PANGEA_SCRIPT_OK)
	{
		gSession.paused=true;
		snprintf(gSession.error,sizeof(gSession.error),"Lua frame failed: %s",PangeaScript_GetLastError());
		fprintf(stderr,"%s\n",gSession.error); return false;
	}
	if (activeDelta>0)
	{
		Sandbox_Update(activeDelta);
		Sandbox_AnimationStep(activeDelta);
		Sandbox_UpdateAttachments();
		Sandbox_EffectsStep(activeDelta);
	}
	if (!Sandbox_ApplyTransition()) fprintf(stderr,"Scene transition rejected: %s\n",gSession.error);
	return true;
}

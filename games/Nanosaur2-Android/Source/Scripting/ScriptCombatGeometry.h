#pragma once
#include "game.h"
#include "pangea_script.h"
#include <math.h>

static inline ObjNode* Nanosaur2Script_WeaponBoundsHit(const OGLLineSegment* segment,
	OGLPoint3D* point, OGLVector3D* normal, float* distance)
{
	const PangeaScriptVector3 from={segment->p1.x,segment->p1.y,segment->p1.z};
	const PangeaScriptVector3 to={segment->p2.x,segment->p2.y,segment->p2.z};
	float length=hypotf(hypotf(to.x-from.x,to.y-from.y),to.z-from.z);
	ObjNode* nearest=NULL;
	for (ObjNode* node=gFirstNodePtr; node; node=node->NextNode)
	{
		if (node->CType==INVALID_NODE_FLAG || !(node->CType&CTYPE_WEAPONTEST) ||
			(node->StatusBits&STATUS_BIT_HIDDEN) || !node->ScriptDefinitionID[0]) continue;
		PangeaScriptObjectHandle handle={node->ScriptObjectID,node->ScriptObjectGeneration};
		const PangeaScriptCustomObjectDefinition* definition=PangeaScript_GetObjectDefinition(handle);
		PangeaScriptBounds bounds;
		PangeaScriptCollisionHit hit;
		if (!definition || definition->collisionPreset!=PANGEA_SCRIPT_COLLISION_ENEMY ||
			!PangeaScript_GetObjectBounds(handle,&bounds) || !PangeaScript_IntersectBoundsSegment(&bounds,&from,&to,&hit) ||
			hit.fraction*length>=*distance) continue;
		*distance=hit.fraction*length;
		*point=(OGLPoint3D){hit.position.x,hit.position.y,hit.position.z};
		*normal=(OGLVector3D){hit.normal.x,hit.normal.y,hit.normal.z};
		nearest=node;
	}
	return nearest;
}

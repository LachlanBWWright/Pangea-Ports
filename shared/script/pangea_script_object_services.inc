const PangeaScriptObjectOps* PangeaScript_GetObjectOps(PangeaScriptObjectHandle handle)
{
	RegisteredObject* object = resolve_object(handle);
	return object && object->capabilityLevel >= PANGEA_SCRIPT_CAPABILITY_READ_ONLY ? object->ops : NULL;
}

bool PangeaScript_GetObjectOpacity(PangeaScriptObjectHandle handle, float* opacity)
{
	RegisteredObject* object = resolve_object(handle);
	return object && opacity && object->ops && object->ops->getOpacity &&
		object->ops->getOpacity(object->nativeObject, opacity) && isfinite(*opacity) && *opacity >= 0 && *opacity <= 1;
}

bool PangeaScript_HasObjectControl(PangeaScriptObjectHandle handle, uint32_t token)
{
	RegisteredObject* object = resolve_registered_object(handle);
	return object && token && object->controlToken == token;
}

void PangeaScript_ClearObjectOwnership(PangeaScriptObjectHandle handle)
{
	RegisteredObject* object=resolve_registered_object(handle);
	if (!object) return;
	object->hasOwner=false;
	object->owner=(PangeaScriptObjectHandle){0};
}

bool PangeaScript_ReleaseObjectOwnership(PangeaScriptObjectHandle handle)
{
	RegisteredObject* object = resolve_object(handle);
	if (reject_networked_execution() != PANGEA_SCRIPT_OK) return false;
	if (!object || !object->scriptCreated)
		return finish_object_command("pangea.object.releaseOwnership", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "A script-created object is required");
	object->hasOwner = false;
	object->owner = (PangeaScriptObjectHandle){0};
	return finish_object_command("pangea.object.releaseOwnership", handle, true, PANGEA_SCRIPT_RUNTIME_ERROR, "");
}

const PangeaScriptCustomObjectDefinition* PangeaScript_GetObjectDefinition(PangeaScriptObjectHandle handle)
{
	RegisteredObject* object = resolve_object(handle);
	return object && object->definitionId ? PangeaScript_GetCustomObjectDefinition(object->definitionId) : NULL;
}

uint32_t PangeaScript_AcquireObjectControl(PangeaScriptObjectHandle handle)
{
	static uint32_t nextToken;
	RegisteredObject* object = resolve_object(handle);
	if (reject_networked_execution() != PANGEA_SCRIPT_OK) return 0;
	if (!object || object->controlToken || object->attached || object->capabilityLevel < PANGEA_SCRIPT_CAPABILITY_FULL)
	{
		finish_object_command("pangea.object.acquireControl", handle, false, PANGEA_SCRIPT_INCOMPATIBLE_ITEM, "A live, unattached object without an existing control lease is required");
		return 0;
	}
	if (++nextToken == 0) ++nextToken;
	if (object->ops && object->ops->setOpacity && !PangeaScript_GetObjectOpacity(handle, &object->controlOpacity))
	{
		finish_object_command("pangea.object.acquireControl", handle, false, PANGEA_SCRIPT_INCOMPATIBLE_ITEM, "Object opacity cannot be captured for restoration");
		return 0;
	}
	object->controlToken = nextToken;
	object->controlOriginal = object->scriptControlled;
	object->controlHasOpacity = PangeaScript_GetObjectOpacity(handle, &object->controlOpacity);
	object->controlOwner = gCurrentCallbackObject;
	(void) PangeaScriptBackend_GetCallbackOwner(gBackend, &object->controlOwner);
	object->scriptControlled = true;
	finish_object_command("pangea.object.acquireControl", handle, true, PANGEA_SCRIPT_RUNTIME_ERROR, "");
	return nextToken;
}

bool PangeaScript_ReleaseObjectControl(PangeaScriptObjectHandle handle, uint32_t token)
{
	RegisteredObject* object = resolve_registered_object(handle);
	if (reject_networked_execution() != PANGEA_SCRIPT_OK) return false;
	if (!object || !token || object->controlToken != token)
		return finish_object_command("pangea.object.releaseControl", handle, false, PANGEA_SCRIPT_BAD_ARGUMENT, "Control token is stale or belongs to another lease");
	bool restored = !object->controlHasOpacity || (object->ops && object->ops->setOpacity &&
		object->ops->setOpacity(object->nativeObject, object->controlOpacity));
	if (restored)
	{
		if (object->kinematicVelocity && object->ops && object->ops->setVelocity)
		{
			const PangeaScriptVector3 stopped={0};
			restored=object->ops->setVelocity(object->nativeObject,&stopped);
			if (!restored) return finish_object_command("pangea.object.releaseControl",handle,false,PANGEA_SCRIPT_RUNTIME_ERROR,"Could not stop kinematic velocity");
			object->kinematicVelocity=false;
			object->kinematicDelta=(PangeaScriptVector3){0};
		}
		object->scriptControlled = object->controlOriginal;
		object->controlToken = 0;
	}
	return finish_object_command("pangea.object.releaseControl", handle, restored, PANGEA_SCRIPT_RUNTIME_ERROR, "Native object could not restore its rendering state");
}

bool PangeaScript_GetObjectGeometry(PangeaScriptObjectHandle handle, PangeaScriptBounds* bounds, PangeaScriptVector3* groundOffset)
{
	PangeaScriptVector3 position;
	if (!bounds || !groundOffset || !PangeaScript_GetObjectBounds(handle, bounds) || !PangeaScript_GetObjectPosition(handle, &position)) return false;
	bounds->min.x -= position.x; bounds->max.x -= position.x;
	bounds->min.y -= position.y; bounds->max.y -= position.y;
	bounds->min.z -= position.z; bounds->max.z -= position.z;
	*groundOffset = (PangeaScriptVector3){0, -bounds->min.y, 0};
	return is_finite_vector(&bounds->min) && is_finite_vector(&bounds->max) && is_finite_vector(groundOffset);
}

void PangeaScript_MarkObjectDead(PangeaScriptObjectHandle handle)
{
	RegisteredObject* object = resolve_registered_object(handle);
	if (object)
	{
		object->dead = true;
		observe_object_death(handle, object);
	}
}

const char* PangeaScript_GetObjectLifeState(PangeaScriptObjectHandle handle)
{
	RegisteredObject* object = resolve_registered_object(handle);
	if (!object) return "removed";
	if (object->dead) return "dead";
	int players = gGameInfo.getPlayerCount ? gGameInfo.getPlayerCount() : 0;
	for (int i = 0; i < players && i < 64; i++)
	{
		PangeaScriptPlayerSnapshot player = {0};
		if (gGameInfo.getPlayer && gGameInfo.getPlayer(i, &player) && player.object.id == handle.id &&
			player.object.generation == handle.generation && player.hasDeathState) return player.dead ? "dead" : "alive";
	}
	bool combatant = false;
	for (int i = 0; i < object->tagCount; i++)
		combatant |= !strcmp(object->tags[i], "enemy") || !strcmp(object->tags[i], "player");
	const PangeaScriptCustomObjectDefinition* definition = object->definitionId ? PangeaScript_GetCustomObjectDefinition(object->definitionId) : NULL;
	combatant |= definition && definition->collisionPreset == PANGEA_SCRIPT_COLLISION_ENEMY;
	bool dead;
	if (combatant && object->ops && object->ops->getDead && object->ops->getDead(object->nativeObject, &dead)) return dead ? "dead" : "alive";
	float health;
	if (!combatant || !PangeaScript_GetObjectHealth(handle, &health)) return "unknown";
	return health > 0 ? "alive" : "dead";
}

PangeaScriptStatus PangeaScript_ApplyCombatDamage(PangeaScriptObjectHandle target, float damage, float* applied)
{
	RegisteredObject* object=resolve_object(target);
	const PangeaScriptCustomObjectDefinition* definition=PangeaScript_GetObjectDefinition(target);
	if (applied) *applied=0;
	if (!applied || !object || !isfinite(damage) || damage<0) return PANGEA_SCRIPT_BAD_ARGUMENT;
	if (!definition || definition->collisionPreset!=PANGEA_SCRIPT_COLLISION_ENEMY || object->capabilityLevel<PANGEA_SCRIPT_CAPABILITY_FULL || !object->ops || !object->ops->getHealth || !object->ops->setHealth)
		return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	if (reject_networked_execution()!=PANGEA_SCRIPT_OK) return PANGEA_SCRIPT_INCOMPATIBLE_ITEM;
	if (object->dead) return PANGEA_SCRIPT_OK;
	float health=0;
	if (!object->ops->getHealth(object->nativeObject,&health) || !isfinite(health)) return PANGEA_SCRIPT_RUNTIME_ERROR;
	float next=fmaxf(0,health-damage);
	if (!object->ops->setHealth(object->nativeObject,next)) return PANGEA_SCRIPT_RUNTIME_ERROR;
	if (!object->ops->getHealth(object->nativeObject,&next) || !isfinite(next)) return PANGEA_SCRIPT_RUNTIME_ERROR;
	*applied=fmaxf(0,health-next);
	if (next<=0)
	{
		PangeaScript_MarkObjectDead(target);
		if (object->ops->setCollisionEnabled) (void)object->ops->setCollisionEnabled(object->nativeObject,false);
	}
	return PANGEA_SCRIPT_OK;
}

static void apply_scripted_hit(const PangeaScriptWeaponHitContext* context, PangeaScriptWeaponHitResult* result)
{
	if (result->destroyTarget)
	{
		result->outcome = PANGEA_SCRIPT_HIT_DESTROY_TARGET;
		return;
	}
	if (result->hasApplyDamage && !result->applyDamage)
	{
		result->outcome = PANGEA_SCRIPT_HIT_CANCELLED;
		return;
	}
	const PangeaScriptCustomObjectDefinition* definition=PangeaScript_GetObjectDefinition(context->target);
	if (!definition || definition->collisionPreset!=PANGEA_SCRIPT_COLLISION_ENEMY) return;
	result->hasApplyDamage=true;
	result->applyDamage=false;
	result->outcome = PANGEA_SCRIPT_HIT_CANCELLED;
	float applied=0;
	if (PangeaScript_ApplyCombatDamage(context->target,result->damage,&applied)!=PANGEA_SCRIPT_OK || applied<=0) return;
	result->outcome = PANGEA_SCRIPT_HIT_SCRIPT_DAMAGE;
	PangeaScriptDamageContext damage={.levelNum=context->levelNum,.playerNum=context->playerNum,
		.source=context->weapon,.target=context->target,.damage=applied,.position=context->position,.attackKind=context->attackKind};
	(void)PangeaScript_CallDamageAppliedHook(&damage);
}

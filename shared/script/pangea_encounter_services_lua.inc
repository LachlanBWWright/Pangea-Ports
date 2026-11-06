static bool read_combat_attribution(lua_State* lua, PangeaScriptDamageContext* context)
{
	if (lua_isnoneornil(lua,3)) return true;
	if (!lua_istable(lua,3)) return false;
	lua_getfield(lua,3,"source");
	bool valid=lua_isnil(lua,-1) || (read_handle(lua,-1,&context->source) && PangeaScript_ObjectExists(context->source));
	lua_pop(lua,1);
	lua_getfield(lua,3,"playerNum");
	if (!lua_isnil(lua,-1))
	{
		lua_Integer player=lua_isinteger(lua,-1) ? lua_tointeger(lua,-1) : -2;
		PangeaScriptPlayerSnapshot snapshot={0};
		valid=valid && player>=-1 && player<64 && (player==-1 || get_active_player(current_backend(lua),(int)player,&snapshot));
		if (valid) context->playerNum=(int)player;
	}
	lua_pop(lua,1);
	lua_getfield(lua,3,"attackKind");
	if (!lua_isnil(lua,-1))
	{
		const char* kind=lua_type(lua,-1)==LUA_TSTRING ? lua_tostring(lua,-1) : "";
		bool known=!strcmp(kind,"projectile") || !strcmp(kind,"melee") || !strcmp(kind,"rolling") ||
			!strcmp(kind,"area") || !strcmp(kind,"particle") || !strcmp(kind,"native-hit") || !strcmp(kind,"scripted");
		valid=valid && known;
		if (known) context->attackKind=kind;
	}
	lua_pop(lua,1);
	return valid;
}

static int lua_combat_apply(lua_State* lua)
{
	PangeaScriptObjectHandle target={0};
	float damage=0,applied=0;
	PangeaScriptStatus status=PANGEA_SCRIPT_BAD_ARGUMENT;
	PangeaScriptDamageContext context={.levelNum=current_backend(lua)->currentLevelNum,.playerNum=-1,.attackKind="scripted"};
	if (read_handle(lua,1,&target) && lua_type(lua,2)==LUA_TNUMBER && read_combat_attribution(lua,&context))
	{
		damage=(float)lua_tonumber(lua,2);
		status=PangeaScript_ApplyCombatDamage(target,damage,&applied);
	}
	PangeaScript_RecordCommandWithMessage("pangea.combat.apply",target,status,status==PANGEA_SCRIPT_OK ? "" : "Scripted combat damage was rejected");
	if (status==PANGEA_SCRIPT_OK && applied>0)
	{
		context.target=target;
		context.damage=applied;
		(void)PangeaScript_GetObjectPosition(target,&context.position);
		(void)PangeaScript_CallDamageAppliedHook(&context);
	}
	push_object_command_result(lua,status,status==PANGEA_SCRIPT_OK ? "" : "Damage requires a live scripted enemy, finite nonnegative amount and valid attribution",target.id>0,target);
	lua_pushnumber(lua,applied); lua_setfield(lua,-2,"appliedDamage");
	lua_pushboolean(lua,status==PANGEA_SCRIPT_OK && !strcmp(PangeaScript_GetObjectLifeState(target),"dead")); lua_setfield(lua,-2,"dead");
	return 1;
}

static int lua_combat_attacks(lua_State* lua)
{
	const char* game=current_backend(lua)->gameInfo.gameId;
	lua_newtable(lua);
	lua_pushstring(lua,"projectile"); lua_rawseti(lua,-2,1);
	if (!strcmp(game,"OttoMatic-Android"))
	{
		lua_pushstring(lua,"melee"); lua_rawseti(lua,-2,2);
		lua_pushstring(lua,"area"); lua_rawseti(lua,-2,3);
	}
	if (!strcmp(game,"Bugdom-android")) { lua_pushstring(lua,"rolling"); lua_rawseti(lua,-2,2); }
	if (!strcmp(game,"Bugdom2-Android")) { lua_pushstring(lua,"melee"); lua_rawseti(lua,-2,2); }
	if (!strcmp(game,"BillyFrontier-Android")) { lua_pushstring(lua,"particle"); lua_rawseti(lua,-2,2); }
	return 1;
}

static int lua_spawn_catalog(lua_State* lua)
{
	lua_newtable(lua);
	for (int i=0;i<PangeaScript_GetNativeItemCount();i++)
	{
		const PangeaScriptNativeItem* item=PangeaScript_GetNativeItem(i);
		lua_createtable(lua,0,4);
		lua_pushstring(lua,item->id); lua_setfield(lua,-2,"id");
		lua_pushinteger(lua,item->nativeType); lua_setfield(lua,-2,"nativeType");
		lua_pushstring(lua,item->category); lua_setfield(lua,-2,"category");
		lua_pushstring(lua,item->dependencySummary); lua_setfield(lua,-2,"requirements");
		lua_rawseti(lua,-2,i+1);
	}
	return 1;
}

static int lua_spawn_can_spawn(lua_State* lua)
{
	PangeaScriptBackend* backend=current_backend(lua);
	const char* id=lua_type(lua,1)==LUA_TSTRING ? lua_tostring(lua,1) : "";
	char numericID[32];
	if (lua_isinteger(lua,1)) { snprintf(numericID,sizeof(numericID),"%lld",(long long)lua_tointeger(lua,1)); id=numericID; }
	int type=PangeaScript_ResolveNativeItemType(id);
	const PangeaScriptNativeItem* item=NULL;
	for (int i=0;i<PangeaScript_GetNativeItemCount();i++)
	{
		const PangeaScriptNativeItem* candidate=PangeaScript_GetNativeItem(i);
		if (candidate->nativeType==type && (!item || candidate->actorRequirements || candidate->modelRequirementCount>0)) item=candidate;
	}
	bool constructor=type>=0 && backend->gameInfo.hasNativeConstructor && backend->gameInfo.hasNativeConstructor(type);
	bool verified=false, ready=false;
	const char* reason=type<0 ? "unknown-item" : !constructor ? "no-constructor" : "assets-unverified";
	if (constructor && item && item->actorRequirements)
	{
		const PangeaScriptNativeActorRequirements* required=item->actorRequirements;
		verified=required->skeletonType<0 || backend->gameInfo.isSkeletonLoaded;
		ready=(required->levelNum<0 || required->levelNum==backend->currentLevelNum) &&
			(required->skeletonType<0 || (backend->gameInfo.isSkeletonLoaded && backend->gameInfo.isSkeletonLoaded(required->skeletonType)));
		reason=required->levelNum>=0 && required->levelNum!=backend->currentLevelNum ? "wrong-level" : ready ? "ready" : "missing-skeleton";
	}
	if (constructor && item && item->modelRequirementCount>0)
	{
		bool modelsReady=true;
		bool modelCheck=backend->gameInfo.isModelLoaded && item->modelRequirements && item->modelRequirementCount<=PANGEA_SCRIPT_MAX_NATIVE_MODEL_REQUIREMENTS;
		for (int i=0;modelCheck && i<item->modelRequirementCount;i++)
		{
			const PangeaScriptNativeModelRequirement* model=&item->modelRequirements[i];
			if (model->firstType<0 || model->lastType<model->firstType || model->lastType-model->firstType>512) { modelCheck=false; break; }
			for (int index=model->firstType;index<=model->lastType;index++)
				modelsReady=modelsReady && backend->gameInfo.isModelLoaded(model->group,index);
		}
		verified=modelCheck && (!item->actorRequirements || verified);
		ready=modelsReady && modelCheck && (!item->actorRequirements || ready);
		if (!modelCheck && !strcmp(reason,"ready")) reason="assets-unverified";
		else if (!modelsReady) reason="missing-model";
		else if (!item->actorRequirements) reason="ready";
	}
	bool missing=constructor && (!strcmp(reason,"wrong-level") || !strcmp(reason,"missing-skeleton") || !strcmp(reason,"missing-model"));
	lua_createtable(lua,0,6);
	lua_pushboolean(lua,type>=0); lua_setfield(lua,-2,"ok");
	lua_pushboolean(lua,constructor); lua_setfield(lua,-2,"constructor");
	lua_pushstring(lua,reason); lua_setfield(lua,-2,"reason");
	lua_pushstring(lua,item ? item->dependencySummary : "Unknown native item"); lua_setfield(lua,-2,"requirements");
	if (!constructor || verified || missing) { lua_pushboolean(lua,constructor && ready && !missing); lua_setfield(lua,-2,"spawnable"); }
	lua_pushstring(lua,missing ? "A declared level, skeleton or model requirement is unavailable" : verified ? "Declared native asset requirements are loaded" : constructor ? "Constructor exists; additional assets are unverified" : "No terrain initializer in this native mode"); lua_setfield(lua,-2,"message");
	return 1;
}

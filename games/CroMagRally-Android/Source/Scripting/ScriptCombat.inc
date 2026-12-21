void CroMagScript_OnProjectileImpact(ObjNode* weapon, const OGLPoint3D* point, float damage)
{
	if (!weapon || !point) return;
	int playerNum=-1;
	for (int i=0;i<gNumTotalPlayers;i++)
		if (gPlayerInfo[i].objNode && weapon->WhoThrew==(Ptr)gPlayerInfo[i].objNode) { playerNum=i; break; }
	for (ObjNode* target=gFirstNodePtr; target; target=target->NextNode)
	{
		if (target->CType==INVALID_NODE_FLAG || !target->ScriptDefinitionID[0] || !target->ScriptObjectID) continue;
		PangeaScriptObjectHandle handle={target->ScriptObjectID,target->ScriptObjectGeneration};
		const PangeaScriptCustomObjectDefinition* definition=PangeaScript_GetObjectDefinition(handle);
		if (!definition || definition->collisionPreset!=PANGEA_SCRIPT_COLLISION_ENEMY) continue;
		PangeaScriptBounds bounds;
		if (!PangeaScript_GetObjectBounds(handle,&bounds) || point->x<bounds.min.x || point->x>bounds.max.x ||
			point->y<bounds.min.y || point->y>bounds.max.y || point->z<bounds.min.z || point->z>bounds.max.z) continue;
		PangeaScriptWeaponHitContext context={.levelNum=gScriptFrameContext.levelNum,.playerNum=playerNum,
			.weaponId="cromag.projectile",.attackKind="projectile",.weaponType=weapon->Kind,.targetType=target->Kind,
			.weapon={weapon->ScriptObjectID,weapon->ScriptObjectGeneration},.target=handle,.damage=damage,
			.position={point->x,point->y,point->z}};
		PangeaScriptWeaponHitResult result={0};
		PangeaScriptStatus status=PangeaScript_CallWeaponHitHook(&context,&result);
		LogScriptStatus("onWeaponHit",status);
		if (status==PANGEA_SCRIPT_OK && result.outcome==PANGEA_SCRIPT_HIT_DESTROY_TARGET && PangeaScript_ObjectExists(handle))
			(void)PangeaScript_DeleteObject(handle);
		return;
	}
}

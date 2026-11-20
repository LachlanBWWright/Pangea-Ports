static bool entity_body(const JSON& json,PESceneEntity* entity)
{
	if (!json.is_object()) return false;
	char mode[32],layer[32];
	if (!text(json,"mode",mode,sizeof(mode))) return false;
	entity->motion=!std::strcmp(mode,"dynamic") ? 1 : !std::strcmp(mode,"static") ? 2 : !std::strcmp(mode,"kinematic") ? 0 : -1;
	if (entity->motion<0) return false;
	entity->gravity=-980;
	entity->collision=true;
	entity->layer=1;
	if (json.contains("gravity") && !number(json,"gravity",&entity->gravity,-10000000,10000000)) return false;
	if (json.contains("layer"))
	{
		if (!text(json,"layer",layer,sizeof(layer))) return false;
		entity->layer=!std::strcmp(layer,"solid") ? 1 : !std::strcmp(layer,"sensor") ? 2 : 0;
		if (!entity->layer) return false;
	}
	if (!json.contains("halfExtents") || !vector(json["halfExtents"],&entity->halfExtents)) return false;
	if (json.contains("collision"))
	{
		if (!json["collision"].is_boolean()) return false;
		entity->collision=json["collision"].get<bool>();
	}
	return entity->halfExtents.x>0 && entity->halfExtents.y>0 && entity->halfExtents.z>0;
}

static bool scene_entities(const JSON& json,PESceneData* scene)
{
	if (!json.contains("entities")) return true;
	if (!json["entities"].is_array() || json["entities"].size()>PE_MAX_SCENE_ENTITIES) return false;
	for (const auto& value:json["entities"])
	{
		PESceneEntity* entity=&scene->entities[scene->entityCount];
		entity->scale=1; entity->color={1,1,1,1}; entity->halfExtents={.5f,.5f,.5f};
		if (!text(value,"id",entity->id,sizeof(entity->id)) || !identifier(entity->id) ||
			!text(value,"model",entity->model,sizeof(entity->model)) || !value.contains("position") || !vector(value["position"],&entity->position)) return false;
		for (int i=0;i<scene->entityCount;i++) if (!std::strcmp(scene->entities[i].id,entity->id)) return false;
		bool known=!std::strcmp(entity->model,"box");
		for (int i=0;i<scene->assetCount;i++) if (!std::strcmp(entity->model,scene->assets[i].id)) known=true;
		if (!known || (value.contains("rotation") && !vector(value["rotation"],&entity->rotation)) ||
			(value.contains("scale") && !number(value,"scale",&entity->scale,.0001f,10000))) return false;
		if (value.contains("color"))
		{
			const auto& color=value["color"];
			if (!number(color,"r",&entity->color.r,0,1) || !number(color,"g",&entity->color.g,0,1) ||
				!number(color,"b",&entity->color.b,0,1) || !number(color,"a",&entity->color.a,0,1)) return false;
		}
		entity->hasBody=value.contains("body");
		if (entity->hasBody && !entity_body(value["body"],entity)) return false;
		scene->entityCount++;
	}
	return true;
}

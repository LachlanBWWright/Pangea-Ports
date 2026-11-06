#ifdef PANGEA_ENABLE_SCRIPTING
float PangeaScript_NativeFenceHeight(int type)
{
	return type >= 0 && (size_t)type < sizeof(gFenceHeight)/sizeof(gFenceHeight[0]) ? gFenceHeight[type] : 0;
}
#endif

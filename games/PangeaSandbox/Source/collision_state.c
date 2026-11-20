#include "collision_state.h"
#include <stdio.h>
#include <string.h>

static PangeaScriptCollisionCategory categories[SANDBOX_COLLISION_CATEGORIES];
static char names[16][48];
static bool initialized;
static SandboxContact previous[SANDBOX_CONTACT_EVENTS],current[SANDBOX_CONTACT_EVENTS],events[SANDBOX_CONTACT_EVENTS];
static int previousCount,currentCount,eventCount;
static unsigned droppedEvents;

static void initialize(void)
{
	if (initialized) return;
	for (unsigned i=0;i<16;i++)
	{
		snprintf(names[i],sizeof(names[i]),"layer%u",i);
		categories[i]=(PangeaScriptCollisionCategory){names[i],1u<<i};
	}
	strcpy(names[0],"solid"); strcpy(names[1],"sensor");
	categories[16]=(PangeaScriptCollisionCategory){"all",65535};
	categories[17]=(PangeaScriptCollisionCategory){"_bodyQuery",1};
	initialized=true;
}

const PangeaScriptCollisionCategory* Sandbox_CollisionCategories(void) { initialize(); return categories; }
int Sandbox_CollisionCategoryCount(void) { return SANDBOX_COLLISION_CATEGORIES; }
bool Sandbox_CollisionLayer(const char* name,unsigned* mask)
{
	initialize();
	for (int i=0;i<17;i++) if (name && !strcmp(name,categories[i].name)) { *mask=categories[i].mask; return true; }
	return false;
}
bool Sandbox_DefineCollisionLayer(const char* name,unsigned bit)
{
	initialize(); unsigned existing;
	if (!name || !*name || strlen(name)>=sizeof(names[0]) || bit<2 || bit>15 || Sandbox_CollisionLayer(name,&existing)) return false;
	char expected[48]; snprintf(expected,sizeof(expected),"layer%u",bit);
	if (strcmp(names[bit],expected)) return false;
	for (const char* c=name;*c;c++) if (!((*c>='a' && *c<='z') || (*c>='A' && *c<='Z') || (*c>='0' && *c<='9') || *c=='_')) return false;
	snprintf(names[bit],sizeof(names[bit]),"%s",name); return true;
}
const char* Sandbox_CollisionMask(unsigned mask) { initialize(); categories[17].mask=mask; return mask==1 ? "solid" : categories[17].name; }
void Sandbox_CollisionReset(void)
{
	initialized=false; initialize(); Sandbox_ContactsReset();
}
void Sandbox_ContactsReset(void) { previousCount=currentCount=eventCount=0; droppedEvents=0; }
void Sandbox_CollisionCapture(SandboxCollisionLayers* output)
{
	initialize(); if (output) memcpy(output->names,names,sizeof(names));
}
bool Sandbox_CollisionValidate(const SandboxCollisionLayers* layers)
{
	if (!layers) return false;
	for (int i=0;i<16;i++)
	{
		const char* name=layers->names[i];
		if (!memchr(name,0,48) || !*name || !strcmp(name,"all") || !strcmp(name,"_bodyQuery")) return false;
		for (const char* c=name;*c;c++) if (!((*c>='a' && *c<='z') || (*c>='A' && *c<='Z') || (*c>='0' && *c<='9') || *c=='_')) return false;
		for (int j=0;j<i;j++) if (!strcmp(name,layers->names[j])) return false;
	}
	return !strcmp(layers->names[0],"solid") && !strcmp(layers->names[1],"sensor");
}
bool Sandbox_CollisionRestore(const SandboxCollisionLayers* layers)
{
	if (!Sandbox_CollisionValidate(layers)) return false;
	initialize(); memcpy(names,layers->names,sizeof(names)); Sandbox_ContactsReset(); return true;
}
static bool same(PangeaScriptObjectHandle a,PangeaScriptObjectHandle b) { return a.id==b.id && a.generation==b.generation; }
static bool contains(const SandboxContact* list,int count,const SandboxContact* contact)
{
	for (int i=0;i<count;i++) if (same(list[i].a,contact->a) && same(list[i].b,contact->b) && list[i].sensor==contact->sensor) return true;
	return false;
}
static void event(SandboxContact contact,int phase)
{
	contact.phase=phase;
	if (eventCount<SANDBOX_CONTACT_EVENTS) events[eventCount++]=contact; else droppedEvents++;
}
void Sandbox_ContactBegin(void) { currentCount=0; }
void Sandbox_ContactRecord(PangeaScriptObjectHandle a,PangeaScriptObjectHandle b,PEVector normal,bool sensor)
{
	if (a.id>b.id && b.id) { PangeaScriptObjectHandle swap=a; a=b; b=swap; normal=(PEVector){-normal.x,-normal.y,-normal.z}; }
	SandboxContact contact={a,b,normal,0,sensor};
	if (contains(current,currentCount,&contact)) return;
	if (currentCount<SANDBOX_CONTACT_EVENTS) current[currentCount++]=contact; else droppedEvents++;
}
void Sandbox_ContactEnd(void)
{
	for (int i=0;i<currentCount;i++) event(current[i],contains(previous,previousCount,&current[i]) ? 1 : 0);
	for (int i=0;i<previousCount;i++) if (!contains(current,currentCount,&previous[i])) event(previous[i],2);
	memcpy(previous,current,sizeof(SandboxContact)*currentCount); previousCount=currentCount;
}
int Sandbox_Contacts(SandboxContact* output,int capacity,unsigned* dropped)
{
	int count=eventCount<capacity ? eventCount : capacity;
	memcpy(output,events,sizeof(SandboxContact)*count); *dropped=droppedEvents+(unsigned)(eventCount-count);
	eventCount=0; droppedEvents=0; return count;
}

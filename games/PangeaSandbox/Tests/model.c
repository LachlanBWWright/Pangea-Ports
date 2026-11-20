#include "pangea_engine.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

int main(void)
{
	PEModel model={0};
	assert(PEModel_Init(&model));
	size_t bytes=model.allocatedBytes;
	assert(!PEModel_AddMesh(&model,1000000,2000000));
	assert(model.meshCount==0 && model.allocatedBytes==bytes);
	PEMesh* first=PEModel_AddMesh(&model,3,1);
	assert(first);
	first->vertices[0].position=(PEVector){-1,-2,-3};
	first->vertices[1].position=(PEVector){1,2,3};
	first->indices[1]=1; first->indices[2]=2;
	PEMesh* other=PEModel_AddMesh(&model,3,1);
	assert(other);
	other->group=4;
	other->vertices[0].position=(PEVector){20,30,40};
	other->vertices[1].position=(PEVector){25,35,45};
	other->vertices[2].position=(PEVector){22,32,42};
	other->indices[1]=1; other->indices[2]=2;
	assert(PEModel_Validate(&model) && model.min.x==-1 && model.max.x==25);
	PEVector min,max;
	assert(PEModel_GroupBounds(&model,0,&min,&max) && min.y==-2 && max.z==3);
	assert(PEModel_GroupBounds(&model,4,&min,&max) && min.x==20 && max.x==25);
	assert(!PEModel_GroupBounds(&model,1,&min,&max));
	other->indices[0]=3; assert(!PEModel_Validate(&model)); other->indices[0]=0;
	other->material=0; assert(!PEModel_Validate(&model)); other->material=-1;
	other->vertices[0].color.a=NAN; assert(!PEModel_Validate(&model)); other->vertices[0].color.a=1;
	assert(PEModel_Validate(&model));
	PEModel_Dispose(&model);
	PEModel_Dispose(&model);
	puts("Model allocation rollback, sparse groups, bounds and normalized validation passed");
	return 0;
}

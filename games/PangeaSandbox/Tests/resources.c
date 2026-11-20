#include "pangea_engine.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>

int main(int argc,char** argv)
{
	assert(argc==2);
	char error[256]={0};
	assert(PEAssets_Init(error,sizeof(error)));
	int types=0,resources=0;
	assert(PEResource_Inspect(argv[1],&types,&resources,error,sizeof(error)) && types>0 && resources>0);
	unsigned char* bytes=NULL; size_t length=0;
	for (int i=0;i<100;i++)
	{
		assert(PEResource_Read(argv[1],"Hedr",1000,&bytes,&length,error,sizeof(error)) && bytes && length>0);
		free(bytes);
		assert(!PEResource_Read(argv[1],"Hedr",32767,&bytes,&length,error,sizeof(error)) && !bytes && !length);
	}
	PEAssets_Shutdown();
	puts("Resource indexing, payload reads and missing IDs passed");
	return 0;
}

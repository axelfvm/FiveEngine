#include "internal/platform.h"
#include <stdio.h>
#include <stdlib.h>
int five_content_read(const char *name,void **data,size_t *bytes){
 char path[512];if(!data||!bytes||!five_data_path(path,sizeof path,five_runtime_root(),name))return 0;
 FILE *f=fopen(path,"rb");if(!f)return 0;void *buffer=NULL;int ok=0;
 if(fseek(f,0,SEEK_END))goto done;
 long n=ftell(f);if(n<64||n>65536||fseek(f,0,SEEK_SET))goto done;
 buffer=malloc(n);if(!buffer)goto done;if(fread(buffer,1,n,f)!=(size_t)n)goto done;
 *data=buffer;*bytes=n;ok=1;
done:if(!ok)free(buffer);fclose(f);return ok;
}

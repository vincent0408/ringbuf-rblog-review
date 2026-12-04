
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <time.h>

#include "NuThread.h"
#include "NuTime.h"
#include "NuIPCQ.h"

#define IPCKEY_DEFAULT "0x51f00001"

#define MAXBUFSZ 1024

#define HEXVAL(x)       (((x) >= 'A') ? ((x)-'A'+10) : (x) - '0')
unsigned int str_hex_to_uint(char *szHex) {
	char szHexVal[32] = {0};          /* 0x38000306 */
	int  len = 0;
	unsigned int rlng = 0;
	char *p = NULL;

	strcpy(szHexVal, szHex);

	len = strlen(szHexVal);

	if (len < 3 || len > 10) {
		return -1;
	}

	if ( !(szHexVal[0] == '0' && (szHexVal[1] == 'x' || szHexVal[1] == 'X')) ) {
		return -1;
	}

	for (p = (szHexVal + 2); (p - szHexVal) < len && *p != '\0'; p++) {
		rlng = rlng * 16 + HEXVAL( toupper(*p) );
	}
	return rlng;
}

typedef struct stData {
	NuIPCQMsgHdr_t  Hdr;
	char            Data[1];
} stData;

typedef struct _args_t {
	bool     isBlocking;
	char     *bindCores;
	key_t    ipcQKey;
	NuIPCQ_t *ipcQ;
	size_t   ipcQDataSz;
	stData   ipcQData;
} args_t;

static void argsDestroy(args_t *obj) {
	if (obj != NULL) {
		if (obj->ipcQ != NULL) {
			NuIPCQFree(obj->ipcQ);
		}
		free(obj);
	}
}

static args_t *argsInit(size_t sz, char *ipcKey) {
	int iRC = 0;
	size_t len = (sizeof(args_t) + sz) * sizeof(char);
	args_t *obj = (args_t *)malloc(len);
	if (obj == NULL) {
		goto EXIT;
	} else {
		memset(obj, 0x00, len);
	    obj->ipcQKey = str_hex_to_uint(ipcKey);

		iRC = NuIPCQNew(&obj->ipcQ);
		if (iRC < 0){
			printf("err : ipcq new fail. rc = %d\n", iRC);
			goto EXIT;
		}

		iRC = NuIPCQCreate(obj->ipcQ, &obj->ipcQKey);
		if (iRC < 0){
			printf("err : ipcq create fail. rc = %d\n", iRC);
			goto EXIT;
		}
	}
EXIT:
	if (iRC < 0) {
		argsDestroy(obj);
	}
	return obj;
} 

static void deQ(args_t *obj) {
	int iRC = 0;
	NuIPCQ_t *q        = obj->ipcQ;
	stData   *data     = &obj->ipcQData;
	size_t   dataCaps  = obj->ipcQDataSz - sizeof(NuIPCQMsgHdr_t);

	if (obj->bindCores != NULL) {
		NuThdBindCoreWithString(obj->bindCores);
		usleep(1);
	}

	while(true) {
		if (obj->isBlocking == 1) {
			iRC = NuIPCQBlockingDequeue(q, (NuIPCQMsgHdr_t *)data, dataCaps);
		} else {
			iRC = NuIPCQDequeue(q, (NuIPCQMsgHdr_t *)data, dataCaps);
		}

		if (iRC == 0) {
			continue;
		} else if (iRC > 0) {
			printf("recv[%d][%s]\n", iRC, data->Data);
		} else {
			printf("iRC = %d, errno = %d [%s]\n", iRC, errno, strerror(errno));
			return;
		}
	}

}

static void Usage(const char *Prog)
{
    printf("%s -nb -core [core number] \n", Prog);
    printf("-key : ipcq key, default = %s \n", IPCKEY_DEFAULT);
    printf("-nb  : non-blocking mode, default blocking mode\n");
    printf("-core : bind core number \n");
    printf("-sz : max message size \n");

    return;
}

int main(int argc, char **argv)
{
	int isNonBlockingMode = 0;
	char *bindCores = NULL;
	size_t sz = 0;
	char *ipcKey = NULL;

    for (int i = 0; i < argc; i++) {
        if (!strcmp(argv[i], "-nb")) {
			isNonBlockingMode = 1;
        } else if (!strcmp(argv[i], "-core")) {
            ++i;
            bindCores = argv[i];
        } else if (!strcmp(argv[i], "-sz")) {
            ++i;
			sz = atoi(argv[i]);
        } else if (!strcmp(argv[i], "-key")) {
            ++i;
			ipcKey = argv[i];
        } else if (!strcmp(argv[i], "-h")) { 
			Usage(argv[0]);
			goto EXIT;
		}
    }

	if (sz == 0) {
		sz = 1024;
	}

	if (ipcKey == NULL) {
		ipcKey = IPCKEY_DEFAULT;
	}
    // --------------------------------------------------
	args_t *obj = argsInit(sz, ipcKey);
	obj->ipcQDataSz = sz;
	obj->isBlocking = (isNonBlockingMode == 1) ? 0 : 1;
	obj->bindCores = bindCores;

	deQ(obj);

EXIT:
	argsDestroy(obj);

	return 0;
}

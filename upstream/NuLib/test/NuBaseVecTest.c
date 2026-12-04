//#define _GNU_SOURCE

#include <assert.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "NuUtil.h"

#define LEN 32

int vAdd(base_vector_t *v, char *data) {
	return base_vector_push(v, (const void *)data);
}

void vClear(base_vector_t *v) {
	void *ptr = NULL;

	while(base_vector_pop(v, &ptr) >= 0) {
//		printf("[%s]\n", (char *)ptr);
		free(ptr);
	}
}

void test1() {
	int i = 0; 
	char *ptr = NULL;
	base_vector_t v;
	base_vector_init(&v, 10);

	for (i = 0; i < 100; i++) {
		ptr = (char *)malloc(sizeof(char) * LEN);
		memset(ptr, 0x00, sizeof(char) * LEN);
		snprintf(ptr, LEN - 1, "%010d", i);
		vAdd(&v, ptr);
	}

	vClear(&v);

	base_vector_destroy(&v);
}

void test2() {
	int i = 0; 
	char *ptr = NULL;
	base_vector_t *v;
	base_vector_new(&v, 10);

	for (i = 0; i < 100; i++) {
		ptr = (char *)malloc(sizeof(char) * LEN);
		memset(ptr, 0x00, sizeof(char) * LEN);
		snprintf(ptr, LEN - 1, "%010d", i);
		vAdd(v, ptr);
	}

	vClear(v);

	base_vector_free(v);
}

int main()
{
	//test1();
	test2();
	return 0;
}


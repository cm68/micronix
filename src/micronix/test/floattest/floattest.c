/*
 * floattest - exercise the limited float support end to end.
 *
 * Built with -lfloat (or with libfloat.a named on the link line), so
 * the helpers and the float-aware formatted I/O are the ones under
 * test.  Without it the same source still compiles - it just gets
 * libc's stub _fnum and _atof, and the checks below fail.
 */

#include <float.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int fails;

static void
chk(name, got, want)
char *name;
long got;
long want;
{
	if (got != want) {
		printf("FAIL %s: got %lx want %lx\n", name, got, want);
		fails++;
	}
}

static void
chkstr(name, got, want)
char *name;
char *got;
char *want;
{
	if (strcmp(got, want) != 0) {
		printf("FAIL %s: got [%s] want [%s]\n", name, got, want);
		fails++;
	}
}

static float
addf(float x, float y)
{
	return x + y;
}

struct foo {
	float k;
	int i;
};

int
main()
{
	float a, b, c, x, y;
	char buf[80];
	struct foo f;
	struct foo *p;
	FILE *fp;
	long vargs[2];

	a = 1.0;
	b = 2.0;

	/* arithmetic */
	chk("add", a + b, 3.0);
	chk("sub", a - b, -1.0);
	chk("mul", b * 3.0, 6.0);
	chk("div", 10.0 / 4.0, 2.5);
	chk("neg", -a, -1.0);
	chk("third", 1.0 / 3.0, 0x3FAAAAABL);
	chk("tenth", 0.1, 0x3DCCCCCDL);
	chk("ten", 10.0, 0x44A00000L);

	/* comparisons */
	if (!(a < b)) { printf("FAIL lt\n"); fails++; }
	if (!(a <= a)) { printf("FAIL le\n"); fails++; }
	if (!(b > a)) { printf("FAIL gt\n"); fails++; }
	if (!(b >= b)) { printf("FAIL ge\n"); fails++; }
	if (!(a == a)) { printf("FAIL eq\n"); fails++; }
	if (!(a != b)) { printf("FAIL ne\n"); fails++; }
	if (a == b) { printf("FAIL eq2\n"); fails++; }

	/* a float parameter and return value */
	chk("call", addf(a, b), 3.0);

	/* one hop through a struct pointer */
	f.k = 1.0;
	f.i = 2;
	p = &f;
	chk("member", a + p->k, 2.0);

	/* formatted output */
	sprintf(buf, "%f", 1.5);
	chkstr("sprintf f", buf, "1.500000");
	sprintf(buf, "%.2f %e %g", 123.456, 123.456, 123.456);
	chkstr("sprintf mix", buf, "123.46 1.234560e+02 123.456");
	sprintf(buf, "%10.3f", 1.5);
	chkstr("sprintf width", buf, "     1.500");
	sprintf(buf, "%g", 1000000.0);
	chkstr("sprintf g", buf, "1e+06");
	vargs[0] = a;
	vargs[1] = a;
	vsprintf(buf, "%.1f %g", vargs);
	chkstr("vsprintf", buf, "1.0 1");

	/* formatted input */
	x = y = 0.0;
	if (sscanf("1.5 -2.25e2", "%f %f", &x, &y) != 2) {
		printf("FAIL sscanf count\n");
		fails++;
	}
	chk("sscanf x", x, 0x41C00000L);	/* 1.5 */
	chk("sscanf y", y, 0xC8E10000L);	/* -225.0 */

	/* the same through a stdio stream */
	fp = fopen("/float.tmp", "w");
	if (fp == NULL) {
		printf("FAIL fopen write\n");
		fails++;
	} else {
		fprintf(fp, "1.5 -2.25e2\n");
		fclose(fp);
		fp = fopen("/float.tmp", "r");
		if (fp == NULL) {
			printf("FAIL fopen read\n");
			fails++;
		} else {
			x = y = 0.0;
			if (fscanf(fp, "%f %f", &x, &y) != 2) {
				printf("FAIL fscanf count\n");
				fails++;
			}
			fclose(fp);
			chk("fscanf x", x, 0x41C00000L);
			chk("fscanf y", y, 0xC8E10000L);
		}
		unlink("/float.tmp");
	}

	c = 1.0 / 3.0;
	printf("third=%f e=%e g=%g\n", c, c, c);

	if (fails) {
		printf("FLOATTEST: %d failures\n", fails);
		return 1;
	}
	printf("FLOATTEST OK\n");
	return 0;
}

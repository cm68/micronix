/*
 * This one must not compile.  p->i is an int; adding it to a float is
 * the mixed-type case pass0 is supposed to reject, not convert.
 */

#include <float.h>

struct foo {
	float k;
	int i;
};

int
main()
{
	float v;
	struct foo *p;

	v = 1.0;
	v = v + p->i;
	return 0;
}

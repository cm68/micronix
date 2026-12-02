/*
 * which - locate a command using the PATH inherited from the shell
 *
 * cmd/which/which.c
 *
 * The shell exports PATH to the programs it runs, so this is an
 * ordinary environment lookup rather than a second copy of the shell's
 * search path.  A name with a slash is checked as given; a bare name is
 * tried in each colon-separated entry, with an empty entry meaning the
 * current directory.  A directory is not a command, so the candidate
 * has to be a regular file as well as executable.
 *
 * vim: tabstop=4 shiftwidth=4 noexpandtab:
 */

#include <types.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/fs.h>
#include <sys/stat.h>
#include <unistd.h>

#define	DEFPATH	":/bin:/usr/bin"	/* the shell's default */
#define	QBUF	512

static char	cand[QBUF];

/*
 * A path that names a regular file with execute permission.
 */
static int
executable(name)
char *name;
{
	struct stat st;

	if (stat(name, &st) < 0)
		return 0;
	if ((st.st_mode & S_IFMT) != S_IFREG)
		return 0;
	return access(name, X_OK) == 0;
}

static char *
lookup(name)
char *name;
{
	char *path, *p, *q;
	int n, nl;

	if (strchr(name, '/'))
		return executable(name) ? name : 0;

	if ((path = getenv("PATH")) == 0)
		path = DEFPATH;

	nl = strlen(name);
	p = path;
	for (;;) {
		q = strchr(p, ':');
		n = q ? q - p : strlen(p);

		if (n == 0) {
			if (nl + 1 > QBUF)
				goto next;
			strcpy(cand, name);
		} else {
			if (n + 1 + nl + 1 > QBUF)
				goto next;
			memcpy(cand, p, n);
			cand[n] = '/';
			strcpy(cand + n + 1, name);
		}
		if (executable(cand))
			return cand;
next:
		if (q == 0)
			break;
		p = q + 1;
	}
	return 0;
}

main(argc, argv)
int argc;
char **argv;
{
	int i, status;
	char *p;

	if (argc < 2) {
		fprintf(stderr, "usage: which name ...\n");
		exit(1);
	}

	status = 0;
	for (i = 1; i < argc; i++) {
		if ((p = lookup(argv[i])) != 0)
			printf("%s\n", p);
		else {
			fprintf(stderr, "which: %s: not found\n", argv[i]);
			status = 1;
		}
	}
	exit(status);
}

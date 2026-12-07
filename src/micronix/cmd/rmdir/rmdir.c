/*
 * rmdir - remove directories
 *
 * Ported from 2.11BSD.  On Micronix 2 this is rmdir(2); on Micronix 1,
 * where the call does not exist, it falls back to the old unlink
 * sequence.  The fallback needs the super-user, so the binary has to be
 * setuid-root or run as root on 1.x.
 *
 * cmd/rmdir/rmdir.c
 * Changed: <2026-12-07>
 *
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
#include <types.h>
#include <stdio.h>
#include <sys/fs.h>
#include <sys/stat.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

#ifndef SIGSYS
#define SIGSYS 12		/* the 1.x badcall signal, and 2.x's */
#endif

extern int errno;

/*
 * Micronix 1 compatibility.  The 1.x kernel answers syscall 50 with
 * badcall (EINVAL plus SIGSYS).  Catch that once and use the old
 * unlink sequence for the rest of the run.
 */
static int rcnix1;
static int rcprobed;

void
rsigsys(sig)
    int sig;
{
    rcnix1 = 1;
}

/*
 * The old sequence: unlink "..", unlink ".", then the directory.  A
 * signal can land between the calls, which is why 2.x does it in one.
 */
int
rold(dir)
    char *dir;
{
    char namebuf[100];
    int r;

    if (strcmp(dir, ".") == 0 || strcmp(dir, "..") == 0) {
        errno = EINVAL;
        return -1;
    }
    sprintf(namebuf, "%s/..", dir);
    r = unlink(namebuf);
    sprintf(namebuf, "%s/.", dir);
    r += unlink(namebuf);
    r += unlink(dir);
    return r;
}

int
dormdir(dir)
    char *dir;
{
    if (!rcprobed) {
        signal(SIGSYS, rsigsys);
        rcprobed = 1;
    }
    if (!rcnix1) {
        if (rmdir(dir) == 0)
            return 0;
        if (!rcnix1)
            return -1;
    }
    return rold(dir);
}

main(argc, argv)
int argc;
char **argv;
{
	int errors = 0;

	if (argc < 2) {
		fprintf(stderr, "usage: %s directory ...\n", argv[0]);
		exit(1);
	}
	while (--argc)
		if (dormdir(*++argv) < 0) {
			fprintf(stderr, "rmdir: ");
			perror(*argv);
			errors++;
		}
	exit(errors != 0);
}

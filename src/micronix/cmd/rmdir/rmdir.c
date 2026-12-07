/*
 * rmdir - remove directories
 *
 * Ported from 2.11BSD.  Micronix has a rmdir system call; this is the
 * command around it.
 *
 * cmd/rmdir/rmdir.c
 * Changed: <2026-12-06>
 *
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */
#include <types.h>
#include <stdio.h>
#include <sys/fs.h>
#include <sys/stat.h>
#include <errno.h>
#include <stdlib.h>
#include <unistd.h>

extern int errno;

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
		if (rmdir(*++argv) < 0) {
			fprintf(stderr, "rmdir: ");
			perror(*argv);
			errors++;
		}
	exit(errors != 0);
}

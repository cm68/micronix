/*
 * time - time a command
 *
 * cmd/time/time.c
 *
 * Ported from the v7 time (extra/v7/usr/src/cmd/time.c).  It reports
 * the wall clock, the user CPU time and the system CPU time, the last
 * two from times(2).
 *
 * The units are what the simulator actually counts: real time is in
 * seconds from time(2), and the two CPU figures are the cycle counts
 * times(2) hands back, differenced across the child's run.  The v7
 * original printed all three in hh:mm:ss.cc; there is no such clock
 * here, so the raw numbers are shown.
 *
 * The kernel's times(2) is a no-op for now: it succeeds and answers
 * with four zero counters, so the machine reports user 0 sys 0.  The
 * user/sys line is still printed only when times() succeeds, which
 * leaves an older kernel that answers it with unimp reporting the wall
 * clock alone.
 *
 * libc has no execvp - micronix has no PATH variable - so the child
 * is looked up the way make looks one up: ".", "/bin" and "/usr/bin"
 * in turn.  A name containing a slash is exec'd as-is.
 *
 * vim: tabstop=4 shiftwidth=4 noexpandtab:
 */

#include <stdio.h>
#include <types.h>
#include <sys/signal.h>
#include <sys/times.h>
#include <string.h>
#include <unistd.h>

extern short signal(int, short);
extern int times(struct tms *);
extern int execvp(char *, char **);

main(argc, argv)
char *argv[];
{
	struct tms buffer, obuffer;
	long before, after;
	int status;
	int p;
	int times_ok;

	/*
	 * exec(2) hands a program argv with a -1 terminator, and the
	 * environment follows it.  execv needs a 0 terminator or it reads
	 * the environment pointers as more arguments.
	 */
	argv[argc] = 0;
	if (argc <= 1)
		exit(0);
	time(&before);
	p = fork();
	if (p == -1) {
		fprintf(stderr, "time: cannot fork\n");
		exit(1);
	}
	if (p == 0) {
		execvp(argv[1], &argv[1]);
		fprintf(stderr, "%s: not found\n", argv[1]);
		exit(1);
	}
	signal(SIGINT, SIG_IGN);
	signal(SIGQUIT, SIG_IGN);
	times_ok = (times(&obuffer) == 0);
	while (wait(&status) != p)
		;
	if (times_ok)
		times(&buffer);
	time(&after);
	if ((status & 0377) != 0)
		fprintf(stderr, "Command terminated abnormally.\n");
	fprintf(stderr, "\nreal %ldm%lds\n", (after - before) / 60,
	    (after - before) % 60);
	if (times_ok)
		fprintf(stderr, "user %ld sys %ld\n",
		    buffer.tms_cutime - obuffer.tms_cutime,
		    buffer.tms_cstime - obuffer.tms_cstime);
	exit(status >> 8);
}

/*
 * Look a command up in the directories make searches, then exec it.
 */
execvp(name, argv)
char *name;
char **argv;
{
	static char *path[] = { ".", "/bin", "/usr/bin", 0 };
	char buf[128];
	int i;

	if (strchr(name, '/'))
		return execv(name, argv);
	for (i = 0; path[i]; i++) {
		strcpy(buf, path[i]);
		strcat(buf, "/");
		strcat(buf, name);
		if (access(buf, 1) == 0)
			execv(buf, argv);
	}
	return -1;
}

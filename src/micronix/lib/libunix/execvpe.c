/*
 * execvpe - execve with a PATH search
 *
 * lib/libunix/execvpe.c
 *
 * Execve, except that a name with no slash is looked for in the
 * directories named by PATH, the way the shell and make look for a
 * command.  A name with a slash is passed through untouched.
 *
 * PATH is read from the caller's environment, not from envp: envp is
 * the environment the new image gets, and a caller may hand over a
 * different one.  With no PATH, ".:/bin:/usr/bin" is used, which is
 * what the shell starts with.
 *
 * An empty component means the current directory.  A candidate that
 * fails with EACCES is remembered: when nothing runs, EACCES is a more
 * useful answer than the ENOENT of the last directory tried.  Any
 * other error except ENOENT and ENOTDIR is returned as-is, because
 * execve has already found the file and another directory will not
 * change the answer.
 */
#include	<errno.h>
#include	<stdlib.h>
#include	<string.h>
#include	<unistd.h>

#define	DEFPATH	".:/bin:/usr/bin"
#define	PATHLEN	128

int
execvpe(file, argv, envp)
char *	file;
char **	argv;
char **	envp;
{
	char		buf[PATHLEN];
	char *		path, * colon;
	int		len, eacces;

	if (*file == 0) {
		errno = ENOENT;
		return -1;
	}
	if (strchr(file, '/'))
		return execve(file, argv, envp);

	if ((path = getenv("PATH")) == 0 || *path == 0)
		path = DEFPATH;

	eacces = 0;
	for (;;) {
		colon = strchr(path, ':');
		len = colon ? colon - path : strlen(path);
		if (len + 1 + strlen(file) < PATHLEN) {
			if (len) {
				memcpy(buf, path, len);
				buf[len] = '/';
				strcpy(buf + len + 1, file);
			} else
				strcpy(buf, file);	/* empty: "." */
			execve(buf, argv, envp);
			if (errno == EACCES)
				eacces = 1;
			else if (errno != ENOENT && errno != ENOTDIR)
				return -1;
		}
		if (colon == 0)
			break;
		path = colon + 1;
	}
	if (eacces)
		errno = EACCES;
	return -1;
}

/* vim: set tabstop=4 shiftwidth=4 noexpandtab: */

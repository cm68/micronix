/*
 * mkdir command - micronix does not have a mkdir system call,
 * but we do have a mkdir library implementation, so the v7 code
 * is pretty much cloned
 *
 * cmd/mkdir/mkdir.c
 * Changed: <2022-01-06 16:34:50 curt>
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
 * Micronix 1 compatibility.  The 2.x kernel has mkdir(2); the 1.x
 * kernel answers syscall 49 with badcall (EINVAL plus SIGSYS).  Catch
 * that once and use the old mknod/link sequence for the rest of the
 * run.  On 1.x the binary has to be setuid-root or run as root,
 * because the sequence needs the super-user.
 */
static int mcnix1;
static int mcprobed;

void
msigsys(sig)
    int sig;
{
    mcnix1 = 1;
}

/*
 * The old library's sequence: make the inode, then link "." and the
 * parent's ".." into it.  A signal can land between the calls, which
 * is why 2.x does the whole job in one call.
 */
int
mold(dir, mode)
    char *dir;
    int mode;
{
    char namebuf[100];
    char parent[100];
    char *p;
    int i, ret;

    mode &= 0777;
    mode |= S_IFDIR;
    if (mknod(dir, mode, 0) < 0)
        return -1;
    sprintf(namebuf, "%s/.", dir);
    if ((ret = link(dir, namebuf)) < 0)
        return ret;
    if (strlen(dir) >= sizeof(parent))
        return -1;
    strcpy(parent, dir);
    p = parent;
    for (i = strlen(p) - 1; i > 0 && p[i] == '/'; i--)
        p[i] = 0;
    while (i > 0 && p[i] != '/')
        i--;
    if (i <= 0)
        p = (p[0] == '/') ? "/" : ".";
    else
        p[i] = 0;
    sprintf(namebuf, "%s/..", dir);
    return link(p, namebuf);
}

int
mkmkdir(dir, mode)
    char *dir;
    int mode;
{
    if (!mcprobed) {
        signal(SIGSYS, msigsys);
        mcprobed = 1;
    }
    if (!mcnix1) {
        if (mkdir(dir, mode) == 0)
            return 0;
        if (!mcnix1)
            return -1;
    }
    return mold(dir, mode);
}

/* truth values, so bytes */
char pflag;
char nflag;
char vflag;
char *pname;

usage()
{
	fprintf(stderr, "usage: %s [-p] <dirname> [<dirname>...]\n", pname);
	exit(1);
}

/*
 * given a path, delete any trailing slashes
 */
deletetrailing(s)
char *s;
{
    int e;

    for (e = strlen(s); e >= 0 && (s[e] == '/'); e--) {
        s[e] = '\0';
    }
}

/*
 * given a path, remove redundant slashes
 */
normalize(s)
char *s;
{
    int i;
    int o;

    i = 0;
    o = 0;

    while (s[i]) {
        s[o] = s[i];
        if (s[o] == '/') {
            while (s[i] == '/')
                i++;
        } else {
            i++;
        }
        o++;
    }
    s[o] = '\0';
}

int
mkpred(n)
char *n;
{
    struct stat statb;
    int end, i;
    int e;

    i = 0;

    while (n[i]) {
        if (n[i] == '/') {
            n[i] = '\0';
            if (*n) {
                e = stat(n, &statb);
                if (e == 0 && (statb.st_mode & S_IFMT) == S_IFDIR) {
                    /* already a directory: leave it and keep walking */
                } else {
                    if ((e == -1) && (errno != ENOENT)) {
                        fprintf(stderr, "stat of %s failed %d\n", n, errno);
                    }
                    if (vflag) {
                        fprintf(stderr, "mkdir %s\n", n);
                    }
                    e = 0;
                    if (!nflag) {
                        e = mkmkdir(n, 0777);
                    }
                    if (e) {
                        fprintf(stderr, "mkdir: ");
                        perror(n);
                        return e;
                    }
                }
            }
            n[i] = '/';
        }
        i++;
    }
    return 0;
}

int
main(argc, argv)
int argc;
char **argv;
{
	char *a;
	int e;
	pname = argv[0];
	argv++;

	while (--argc) {
		a = *argv++;
        if (*a == '-') {
            a++;
            while (*a) {
                switch(*a) {
                case 'p':
                    pflag++;
                    break;
                case 'v':
                    vflag++;
                    break;
                case 'n':
                    nflag++;
                    break;
                case 'h':
                default:
                    usage();
                    break;
                }
                a++;
            }
            continue;
		}

        normalize(a);

		if (pflag) {
			e = mkpred(a);
			if (e) {
				exit(e);
			}
		}
        if (vflag) {
            fprintf(stderr, "mkdir %s\n", a);
        }
        if (!nflag) {
            struct stat sb;

            if (pflag && stat(a, &sb) == 0) {
                if ((sb.st_mode & S_IFMT) == S_IFDIR)
                    continue;
                errno = EEXIST;
                fprintf(stderr, "mkdir: ");
                perror(a);
                exit(1);
            }
            if (mkmkdir(a, 0777) < 0) {
                fprintf(stderr, "mkdir: ");
                perror(a);
                exit(1);
            }
        }
	}
	exit(0);
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */


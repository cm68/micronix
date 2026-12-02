/*
 * sysdep.c - the Micronix system face of MINCE.
 *
 * MINCE talks to the world through a handful of routines: a keyboard
 * that may be polled, a console byte, and three file open modes.  On
 * CP/M those are BDOS calls; on Micronix they are the ordinary
 * descriptor calls and one stty.
 *
 * The console is polled with select(2).  select has no timeout of its
 * own, so an alarm(2) one second out is the deadline: a caught SIGALRM
 * makes select return EINTR, which is "nothing yet".  The main loop
 * calls TKbPoll and redraws when it returns false; internal redraw
 * checks use the immediate TKbRdy and never sleep.
 */
#include <types.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/sgtty.h>
#include <sys/signal.h>

extern void exit(int);
short signal(int, short);

int mhz = 3;
int delaycnt = 300;
int flag8 = 1;

int
mince_open(char *name, int mode, int binary)
{
    int flags;

    if (mode == 0)
        flags = O_RDONLY;
    else if (mode == 1)
        flags = O_WRONLY;
    else
        flags = O_RDWR;
    return open(name, flags);
}

int
mince_create(char *name, int mode, int binary)
{
    int fd;

    fd = creat(name, 0644);
    if (fd < 0)
        return -1;
    /*
     * A created file is write-only in the Unix call.  MINCE's create
     * is UPDATE - the swap file is read back - so reopen it for both.
     */
    close(fd);
    return open(name, O_RDWR);
}

int
mince_close(int fd)
{
    return close(fd);
}

int
mince_read(int fd, char *buf, int len)
{
    return read(fd, buf, len);
}

int
mince_write(int fd, char *buf, int len)
{
    return write(fd, buf, len);
}

long
mince_lseek(int fd, long offset, int whence)
{
    return lseek(fd, offset, whence);
}

/*
 * The terminal.  RAW turns off the line discipline's echo and its
 * CR/LF translation; MINCE sends its own cursor and line control
 * strings and expects every byte it reads to be a key.
 */
static struct sgtty oldtty;
static int havetty;

int
TKbInit()
{
    struct sgtty raw;

    if (gtty(0, (char *)&oldtty) == 0) {
        raw.ispeed = oldtty.ispeed;
        raw.ospeed = oldtty.ospeed;
        raw.erase = oldtty.erase;
        raw.kill = oldtty.kill;
        raw.mode = (oldtty.mode & ~(ECHO | CRMOD | TABS)) | RAW;
        stty(0, (char *)&raw);
        havetty = 1;
    }
    return 0;
}

int
TKbFinit()
{
    if (havetty)
        stty(0, (char *)&oldtty);
    havetty = 0;
    return 0;
}

/*
 * select(2) is the poll.  It has no deadline of its own, so the alarm
 * supplies one: select sleeps until a key arrives or the second is up,
 * and the signal turns the latter into EINTR.  The handler has nothing
 * to do; the interruption is the answer.
 */
static int alarmset;
static int
alrmhandler()
{
    return 0;
}

int
TKbPoll()
{
    int r;

    if (!havetty)
        return 0;
    if (!alarmset) {
        signal(SIGALRM, (void (*)(int))alrmhandler);
        alarmset = 1;
    }
    alarm(1);
    r = select(1);              /* fd 0 only */
    alarm(0);
    if (r < 0)
        return 0;
    return (r & 1) != 0;
}

int
TKbRdy()
{
    return 0;                   /* internal redraw checks never sleep */
}

int
TKbWait()
{
    return 0;
}

int
TKbChk()
{
    return 0;
}

char
TGetKb()
{
    char c;

    while (read(0, &c, 1) != 1)
        exit(0);        /* no console left to read: leave cleanly */
    return c;
}

int
TPutChar(int ochar)
{
    char c = ochar;

    write(1, &c, 1);
    return 0;
}

int
K_Flush()
{
    return 0;
}

int
trapoff()
{
    return 0;
}

int
trapon()
{
    return 0;
}

int
cmndoff()
{
    return 0;
}

int
cmndinit()
{
    return 0;
}

/*
 * Shell commands are a LARGE feature in the original.  This build is
 * SMALL and never calls this, but the name is part of the system face.
 */
char *
ExeCute(char *cmd, char *tmpfile)
{
    return "Command execution is not available";
}

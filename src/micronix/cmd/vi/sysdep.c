/*
 * sysdep.c - the Micronix system face of MINCE.
 *
 * MINCE talks to the world through a handful of routines: a keyboard
 * that may be polled, a console byte, and three file open modes.  On
 * CP/M those are BDOS calls; on Micronix they are the ordinary
 * descriptor calls and one stty.
 *
 * The console is waited on with select(2).  The main loop draws first
 * and then calls TKbPoll, which blocks in select until a key arrives;
 * internal redraw checks use the immediate TKbRdy and never sleep.
 */
#include <types.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/sgtty.h>
#include <sys/signal.h>
extern void exit(int);
short signal(int, short);
extern int TSizeSet(int rows, int cols);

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
 * Ask the terminal how big it is, the way stevie's windinit does.
 * Reset origin mode and the scrolling region, park the cursor at an
 * absurd corner (the terminal clamps it to the real bottom right),
 * then ask where it landed.  The answer is ESC [ rows ; cols R.  A
 * terminal that does not answer keeps the 24 by 80 default: SIGALRM
 * one second out interrupts the read, and the handler has nothing to
 * do but let read return.  A pipe has no cursor to ask.
 */
static int sizealarmset;
static int
sizealarm()
{
    return 0;
}

int
TSize()
{
    char buf[30];
    char *p;
    int i, rows, cols;

    rows = 24;
    cols = 80;
    if (!havetty)
        return TSizeSet(rows, cols);
    if (!sizealarmset) {
        signal(SIGALRM, (void (*)(int))sizealarm);
        sizealarmset = 1;
    }
    write(1, "\033[?6l", 5);             /* absolute addressing */
    write(1, "\033[r", 3);                /* scrolling region = screen */
    write(1, "\033[999;999H", 10);        /* send to extreme corner */
    write(1, "\033[6n", 4);               /* ask where it landed */
    alarm(1);
    for (i = 0; i < (int) sizeof(buf) - 1; i++) {
        if (read(0, &buf[i], 1) != 1)
            break;
        if (buf[i] == 'R')
            break;
    }
    alarm(0);
    buf[i] = '\0';
    if (i > 3 && buf[0] == '\033' && buf[1] == '[') {
        p = &buf[2];
        rows = 0;
        while (*p >= '0' && *p <= '9')
            rows = rows * 10 + *p++ - '0';
        cols = 0;
        if (*p == ';') {
            p++;
            while (*p >= '0' && *p <= '9')
                cols = cols * 10 + *p++ - '0';
        }
    }
    return TSizeSet(rows, cols);
}

/*
 * select(2) is the poll.  The main loop draws before it waits, so a
 * blocking select is all this editor needs: when a key arrives select
 * returns and the loop reads it.  The alarm(2) in TSize is only the
 * one-shot deadline for the size probe at startup.
 */
int
TKbPoll()
{
    int r;

    if (!havetty)
        return 1;       /* no tty to select; read directly */
    r = select(1);      /* fd 0 only; blocks until input */
    return r >= 0;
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

    while (read(0, &c, 1) != 1) {
        K_Flush();
        exit(0);        /* no console left to read: leave cleanly */
    }
    return c;
}

/*
 * Console output is gathered here and written in one call.  The
 * terminal code asks for a flush at the end of each display, so a
 * screen update is a handful of writes instead of one per character.
 */
static char obuf[256];
static int obuflen;

int
K_Flush()
{
    char *p = obuf;
    int n = obuflen;

    obuflen = 0;
    while (n > 0) {
        int w = write(1, p, n);
        if (w <= 0)
            return -1;
        p += w;
        n -= w;
    }
    return 0;
}

int
TPutChar(int ochar)
{
    if (obuflen >= (int) sizeof(obuf))
        K_Flush();
    obuf[obuflen++] = ochar;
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

/*
 * manage directory entries
 *
 * sys/link.c 
 * Changed: <2021-12-24 06:08:49 curt>
 */
 
#include <types.h>
#include <sys/sys.h>
#include <sys/fs.h>
#include <sys/stat.h>
#include <sys/inode.h>
#include <sys/proc.h>
#include <sys/buf.h>
#include <errno.h>
extern UINT8 super(void);
extern void irelse(struct inode *);
extern void ilink(INT16);
extern void ilock(struct inode *);
extern void idec(struct inode *);
extern UINT8 access(struct inode *, INT16);
extern UINT16 imap(struct inode *, UINT16, UINT16 *, UINT8);
extern struct buf *bread(UINT16, UINT16);
extern void brelse(struct buf *);

/*
 * Link system call
 */

/* prototypes for functions defined below */
INT16 nwrite(struct inode *, UINT8 *, UINT16);
struct inode * iget(INT16, INT16);
struct inode * iname(UINT8 *);
void zero(char *, int);
void
link(old, new)
    UINT8 *old, *new;
{
    register struct inode *ip;
    register INT16 inum, dev;

    if ((ip = iname(old)) == 0)
        return;
    irelse(ip);                 /* avoid deadlock */
    if ((ip->i_mode & IFMT) == IFDIR && !super())
        return;
    /*
     * d_nlink is a byte, so the count runs to 255.  127 is the V7 limit
     * for a signed char, and it is what a directory's link count reaches
     * at 125 subdirectories - the source tree has more than that under
     * /usr/src/cmd, and an install of it stops there.
     */
    if (ip->i_nlink == 255) {
        u.error = EMLINK;
        return;
    }
    inum = ip->i_inum;
    dev = ip->i_dev;
    if ((ip = iname(new)) != 0) {
        irelse(ip);
        u.error = EEXIST;
        return;
    }
    if (u.error != ENOENT)
        return;
    if (u.iparent->i_dev != dev) {
        u.error = EXDEV;
        return;
    }
    u.error = 0;
    if (!access(u.iparent, IWRITE))
        return;
    if ((ip = iget(inum, dev)) == 0)
        return;
    ip->i_nlink++;
    ip->i_flags |= IMOD;
    irelse(ip);
    ilink(inum);
}

/*
 * Write a link to inum in directory u.iparent
 * using the name in u.dir.name.
 * U->offset has already been set by iname.
 * Called from link above and from imkfile (create.c).
 */
void
ilink(inum)
    INT16 inum;
{
    UINT8 *p;

    for (p = u.dir.name; p < &u.dir.name[14]; p++)
        if (*p == 0) {
            zero(p, &u.dir.name[14] - p);
            break;
        }
    u.dir.inum = inum;
    u.segflg = KSEG;
    ilock(u.iparent);
    nwrite(u.iparent, &u.dir, 16);
    irelse(u.iparent);
}

/*
 * Is a directory empty - no entries except "." and ".."?
 * The buffer window is held only while an entry is looked at, as in
 * dlook().
 */
INT16
dirempty(ip)
    struct inode *ip;
{
    register struct buf *b;
    register struct dir *d;
    UINT16 nblks, tail, log, nents, phys, dummy;
    UINT16 i;

    nblks = (ip->size >> 9);
    tail = ip->size & 511;
    if (tail)
        nblks++;
    for (log = 0; log < nblks; log++) {
        if ((phys = imap(ip, log, &dummy, IREAD)) == 0)
            continue;
        if ((b = bread(phys, ip->i_dev)) == 0)
            continue;
        d = (struct dir *)bhold(b);
        nents = ((tail && log == nblks - 1) ? tail : 512) >> 4;
        for (i = 0; i < nents; i++, d++) {
            if (d->inum == 0)
                continue;
            if (d->name[0] == '.' &&
                (d->name[1] == 0 ||
                 (d->name[1] == '.' && d->name[2] == 0)))
                continue;
            brel();
            brelse(b);
            return (0);
        }
        brel();
        brelse(b);
    }
    return (1);
}

/*
 * Unlink system call.
 */
void
unlink(name)
    UINT8 *name;
{
    register struct inode *ip, *parent;

    if ((ip = iname(name)) == 0)
        return;
    irelse(ip);                 /* no process switching until done */
    parent = u.iparent;
    if (parent == 0) {       /* root or current dir */
        u.error = ENOENT;
        return;
    }
    if ((ip->i_mode & IFMT) == IFDIR && !super())
        return;
    if (!access(parent, IWRITE))
        return;
    if (ip->i_nlink > 0) {
        ip->i_nlink--;
        ip->i_flags |= IMOD;
    }
    parent->count++;            /* protect parent inode across idec */
    idec(ip);
    parent->count--;
    ilink(0);
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */

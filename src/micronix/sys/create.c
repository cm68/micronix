/*
 * make a file
 *
 * sys/create.c 
 * Changed: <2021-12-24 05:54:15 curt>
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
extern void itrunc(struct inode *);
extern void ilock(struct inode *);
extern void ilink(INT16);
extern void idec(struct inode *);
extern void zero(char *, int);
extern UINT8 access(struct inode *, INT16);
extern UINT8 direqu(UINT8 *, UINT8 *);
extern UINT16 imap(struct inode *, UINT16, UINT16 *, UINT8);
extern INT16 nwrite(struct inode *, UINT8 *, UINT16);
extern struct inode *iget(INT16, INT16);
extern struct buf *bread(UINT16, UINT16);
extern void brelse(struct buf *);

extern INT8 iopen();          /* open.c: a descriptor or ERROR */

/*
 * Creat system call.
 */

/* prototypes for functions defined below */
INT8 iopen(struct inode *, INT16);
struct inode * ialloc(INT16);
struct inode * iname(UINT8 *);
struct inode * imkfile(INT16, INT16);
void
creat(name, mode)
    UINT8 *name;
    INT16 mode;
{
    register struct inode *ip;

    /*
     * File does not exist. Mask the mode to
     * ordinary type. Note that iname sets
     * several globals for use by imkfile.
     */
    if ((ip = iname(name)) == 0) {
        if ((ip = imkfile(mode & 07777)) == 0)
            return;
    } else {
        /*
         * file exists
         */
        if ((ip->i_mode & IFMT) == IFDIR) {
            u.error = EISDIR;
            irelse(ip);
            return;
        }
        if (!access(ip, IWRITE)) {
            irelse(ip);
            return;
        }
        itrunc(ip);             /* itrunc ignores special files */
    }
    u.hl = iopen(ip, IWRITE);
    irelse(ip);
}

/*
 * Mknod system call
 */
void
mknod(name, mode, dev)
    UINT8 *name;
    INT16 mode, dev;
{
    register struct inode *ip;

    if (!super())
        return;
    if ((ip = iname(name)) != 0) {
        u.error = EEXIST;
        irelse(ip);
        return;
    }
    if ((ip = imkfile(mode, dev)) == 0)
        return;
    irelse(ip);
}

/*
 * Make a new file on device u.iparent->dev and make an entry
 * in u.iparent. If it is an io file, set inode.addr[0] to dev.
 * A previous call to iname is required to set things up.
 */
struct inode *
imkfile(mode, dev)
    INT16 mode, dev;
{
    register struct inode *ip;

    if (u.error != ENOENT)      /* from iname() */
        return 0;
    u.error = 0;
    if (!access(u.iparent, IWRITE))
        return 0;
    ilock(u.iparent);
    ip = ialloc(u.iparent->i_dev);
    irelse(u.iparent);
    if (ip == 0)
        return 0;
    ilink(ip->i_inum);
    ip->i_nlink = 1;
    ip->i_mode |= mode;
    ip->i_uid = u.u_uid;
    ip->i_gid = u.u_gid;
    if (mode & IIO)
        ip->i_addr[0] = dev;
    return (ip);
}

/*
 * Mkdir and rmdir.
 *
 * These used to be library routines built out of mknod, link and
 * unlink: a directory was created and then its "." and ".." entries
 * were linked, and removed in the reverse order.  Each individual
 * call is safe from a signal - its disk waits are PRIBIO or PRINOD,
 * at or above SIGPRI, so abort() never fires - but the sequence
 * between calls is not.  A signal between the mknod and the links
 * left a directory with no dot entries, and one between the unlinks
 * left a directory with its ".." gone.  One call keeps the whole
 * sequence at those priorities.
 */

/* prototypes for functions defined below */
INT16 dirempty(struct inode *);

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
            if (direqu(d->name, ".") || direqu(d->name, ".."))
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
 * Mkdir system call.
 */
void
mkdir(name, mode)
    UINT8 *name;
    INT16 mode;
{
    register struct inode *ip;
    struct inode *pip, *parent;
    struct dir d;
    INT16 pnum, pdev, e;
    UINT16 poff;

    if ((ip = iname(name)) != 0) {
        u.error = EEXIST;
        irelse(ip);
        return;
    }
    if (u.error != ENOENT)
        return;
    if (u.dir.name[0] == '.' &&
        (u.dir.name[1] == 0 ||
         (u.dir.name[1] == '.' && u.dir.name[2] == 0))) {
        u.error = EEXIST;
        return;
    }
    pip = u.iparent;
    parent = pip;
    parent->count++;            /* keep the parent across the writes */
    pnum = pip->i_inum;
    pdev = pip->i_dev;
    poff = u.offset;

    /*
     * Create the inode and its entry in the parent.  imkfile checks
     * write permission on the parent and sets the owner, so mkdir is
     * not restricted to the super-user the way mknod is.
     */
    if ((ip = imkfile(IFDIR | (mode & 0777), 0)) == 0) {
        parent->count--;
        return;
    }

    zero(&d, sizeof(d));
    d.inum = ip->i_inum;
    d.name[0] = '.';
    u.segflg = KSEG;
    u.offset = 0;
    nwrite(ip, (UINT8 *)&d, sizeof(d));
    if (!u.error) {
        d.inum = pnum;
        d.name[1] = '.';
        u.offset = sizeof(d);
        nwrite(ip, (UINT8 *)&d, sizeof(d));
    }
    if (u.error) {
        /*
         * Put the parent entry back and free the inode.  The error
         * from the failed write is what the caller wants to see.
         */
        e = u.error;
        u.error = 0;
        u.offset = poff;
        u.segflg = KSEG;
        ilink(0);
        ip->i_nlink = 0;
        idec(ip);
        parent->count--;
        u.error = e;
        return;
    }
    ip->i_nlink = 2;            /* the parent entry and "." */
    ip->i_flags |= IMOD;
    irelse(ip);

    /*
     * ".." is a link from the parent, so the parent gains one.
     */
    if ((pip = iget(pnum, pdev)) != 0) {
        pip->i_nlink++;
        pip->i_flags |= IMOD;
        irelse(pip);
    }
    parent->count--;
    u.error = 0;
}

/*
 * Rmdir system call.  The directory must be empty; its parent entry,
 * its own link count and the parent's ".." count all go in this call.
 */
void
rmdir(name)
    UINT8 *name;
{
    register struct inode *ip;
    struct inode *pip;
    INT16 pnum, pdev;

    if ((ip = iname(name)) == 0)
        return;
    if (u.iparent == 0 || ip == u.cdir || ip->i_mount != 0) {
        u.error = EBUSY;
        irelse(ip);
        return;
    }
    if ((ip->i_mode & IFMT) != IFDIR) {
        u.error = ENOTDIR;
        irelse(ip);
        return;
    }
    if (u.dir.name[0] == '.' &&
        (u.dir.name[1] == 0 ||
         (u.dir.name[1] == '.' && u.dir.name[2] == 0))) {
        u.error = EINVAL;
        irelse(ip);
        return;
    }
    if (!access(u.iparent, IWRITE)) {
        irelse(ip);
        return;
    }
    if (ip->i_uid != u.u_uid && !super()) {
        u.error = EPERM;
        irelse(ip);
        return;
    }

    /*
     * dirempty sleeps for the disk, so pin the parent inode: iname
     * leaves it unreferenced and it could otherwise be reused.
     */
    pip = u.iparent;
    pip->count++;
    if (!dirempty(ip)) {
        pip->count--;
        u.error = ENOTEMPTY;
        irelse(ip);
        return;
    }
    pnum = pip->i_inum;
    pdev = pip->i_dev;
    u.segflg = KSEG;
    ilink(0);
    if (u.error) {
        pip->count--;
        irelse(ip);
        return;
    }
    ip->i_nlink = 0;            /* the parent entry and "." are gone */
    idec(ip);
    ilock(pip);
    if (pip->i_nlink > 0)
        pip->i_nlink--;
    pip->i_flags |= IMOD;
    irelse(pip);
    pip->count--;
    u.error = 0;
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */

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
#include <errno.h>
extern UINT8 super(void);
extern void irelse(struct inode *);
extern void itrunc(struct inode *);
extern void ilock(struct inode *);
extern void ilink(INT16);
extern void idec(struct inode *);
extern void zero(char *, int);
extern UINT8 access(struct inode *, INT16);
extern INT16 nwrite(struct inode *, UINT8 *, UINT16);

extern INT8 iopen();          /* open.c: a descriptor or ERROR */

/*
 * Creat system call.
 */

/* prototypes for functions defined below */
INT8 iopen(struct inode *, INT16);
struct inode * ialloc(INT16);
struct inode * iname(UINT8 *);
struct inode * imkfile(INT16, INT16, INT16);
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
        if ((ip = imkfile(mode & 07777, 0, 1)) == 0)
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
    if ((ip = imkfile(mode, dev, 1)) == 0)
        return;
    irelse(ip);
}

/*
 * Make a new file on device u.iparent->dev.  If link is set, put it
 * in u.iparent and give it one link; if not, leave it unlinked, with
 * no link count, for the caller to write first and link afterwards.
 * If it is an io file, set inode.addr[0] to dev.  A previous call to
 * iname is required to set things up.
 */
struct inode *
imkfile(mode, dev, link)
    INT16 mode, dev, link;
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
    ip->i_nlink = link;
    if (link)
        ilink(ip->i_inum);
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

/* link.c: the directory-entry scan lives with the window code */
extern INT16 dirempty(struct inode *);

/*
 * Mkdir system call.
 */
void
mkdir(name, mode)
    UINT8 *name;
    INT16 mode;
{
    register struct inode *ip;
    struct inode *parent;
    struct dir d[2];
    INT16 pnum;
    UINT16 poff;

    if ((ip = iname(name)) != 0) {
        u.error = EEXIST;
        irelse(ip);
        return;
    }
    if (u.error != ENOENT)
        return;
    parent = u.iparent;
    parent->count++;            /* keep the parent across the writes */
    pnum = parent->i_inum;
    poff = u.offset;

    /*
     * Allocate the inode, unlinked.  imkfile checks write permission on
     * the parent and sets the owner, so mkdir is not restricted to the
     * super-user the way mknod is.  The parent entry is written after
     * the dot entries, so a failed allocation only frees this inode.
     */
    if ((ip = imkfile(IFDIR | (mode & 0777), 0, 0)) == 0) {
        parent->count--;
        return;
    }

    zero(d, sizeof(d));
    d[0].inum = ip->i_inum;
    d[0].name[0] = '.';
    d[1].inum = pnum;
    d[1].name[0] = '.';
    d[1].name[1] = '.';
    u.segflg = KSEG;
    u.offset = 0;
    nwrite(ip, (UINT8 *)d, sizeof(d));
    if (u.error)
        goto fail;
    /*
     * The dot entries are written; now put the inode in the parent.
     * The write above is the one that allocates a block, so this is
     * metadata in the parent and normally cannot run out of space.
     */
    ip->i_nlink = 2;            /* the parent entry and "." */
    u.offset = poff;
    u.segflg = KSEG;
    ilink(ip->i_inum);
    if (u.error)
        goto fail;
    irelse(ip);

    /*
     * ".." is a link from the parent, so the parent gains one.  It is
     * still pinned, and nothing sleeps between the release above and
     * here.
     */
    if (parent->i_nlink < 255)
        parent->i_nlink++;
    parent->count--;
    u.error = 0;
    return;

fail:
    /*
     * Nothing links the inode yet, so a failed write only has to free
     * it.  The error from the write is still in u.error.
     */
    ip->i_nlink = 0;
    idec(ip);
    parent->count--;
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
    u.segflg = KSEG;
    ilink(0);
    if (u.error) {
        pip->count--;
        irelse(ip);
        return;
    }
    ip->i_nlink = 0;            /* the parent entry and "." are gone */
    idec(ip);
    if (pip->i_nlink > 0)
        pip->i_nlink--;
    pip->count--;
    u.error = 0;
}

/*
 * vim: tabstop=4 shiftwidth=4 expandtab:
 */

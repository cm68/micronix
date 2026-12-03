/*
 * proto.h - prototypes for the MINCE port.
 *
 * The editor is K&R C and calls many routines before their definitions.
 * ccc assumes an int return for an undeclared call, which is wrong for
 * every function that hands back a mark or a buffer pointer, so the
 * pointer-returning ones are named here.  The rest are here because a
 * prototype is cheaper than a warning in every translation unit.
 */
#ifndef _MINCE_PROTO_H
#define _MINCE_PROTO_H

/* regex.c */
int re_compile(char *pat);
int re_match(char *line);
int re_anchored(void);
char *re_group_start(int i);
char *re_group_end(int i);
extern char *re_start, *re_end;

/* vbuff1.c / vbuff2.c */
int BSwitchTo(void *tbuff);
int BMove(int dist);
int BDelToMrk(void *tmark);
int BDelete(int quantity);
int BInsert(int newchar);
int BCopyRgn(void *tmark, void *tbuff);
int BToStart(void);
int BToEnd(void);
int BIsStart(void);
int BIsEnd(void);
int BGetCol(void);
int BMakeCol(int colposs);
int BMrkToPnt(void *tmark);
int BPntToMrk(void *tmark);
int BIsBeforeMrk(void *tmark);
#define BIsBefore BIsBeforeMrk
int Buff(void);
void *BCreMrk(void);
int BKillMrk(void *tmark);
int BIsAtMrk(void *tmark);
void *BScrnMrk(int indx);
int BFlush(void);
int BDelBuff(void *tbuff);
int BFini(void);
void *BCreate(void);
int BInit(int swpfd);
int BSetMod(void *tmark);
int BSwapPnt(void *tmark);
int BWriteFile(char *tfname);
int BReadFile(char *tfname);
int BModp(void *tbuff);
long BLength(void *tbuff);
long BLocation(void);
int BShoveIt(void);
int BTstMrk(void *tmark);
int BIsAfterMrk(void *tmark);
#define BIsAfter BIsAfterMrk
int BCSearch(int what);
int BCRSearch(int what);

/* comm1.c / comm2.c / comm3.c */
int MNextPage(void);
int MPFChar(void);
int MDelWhite(void);
int BWord(int);
int FWord(int);
int MBPara(void);
int MFPara(void);
int MPrevPage(void);
int MSwpWind(void);

/* mince.c */
int WHeight(void);
int PrefLine(void);
int ScrnRange(void);
int NewDsp(void);
int DoScrnRange(int flag);
int IncrDsp(void);
int DoIncrDsp(int flag);
int CMakeBuff(char *tbname, char *tfname);
int CSwitchTo(int cntr);
int CFindBuff(char *tbname);
int InnerDsp(int from, int to, void *pmark);
int UInit(void);

/* supp.c */
int ArgEcho(int targ);
int ClrEcho(void);
int DelayPrompt(char *mesg);
int Echo(char *mesg);
int Error(char *mesg);
int ForceCol(int col, int forwardp);
int GetArg(char *mesg, int term, char *str, int len);
int IsNL(void);
int KillToMrk(void *tmark, int forwdp);
int MovePast(int (*pred)(), int forwdp);
int NLSrch(void);
int RNLSrch(void);
int StrSrch(char *str, int forwardp);
int ToBegLine(void);
int ToEndLine(void);
int TIndent(int arg);
int VMovCmnd(int (*lfunct)());
int Rebind(int (*from)(), int (*to)());
int ModeLine(void);
int CopyToMrk(void *tmark, int forwdp);
int DoReplace(int query);
int SIndent(int arg);
int IsGray(void);
int IsParaEnd(void);
int IsWhite(void);
int MoveTo(int (*pred)(), int forwdp);
int ToNotWhite(int forwardp);
int ToSentEnd(int forwardp);
int ToWhite(int forwardp);
int Ask(char *mesg);
int GetModeId(char *msg);
int itot(unsigned n);
int ltot(long n);
int strip(char *to, char *from);
int SetModes(void);
int ModeFlags(void);
int DelCmnd(int (*lfunct)());
int NLPrnt(char *str);

/* term.c */
int TWidth(int colcnt, int tchar);
int TGetRow(void);
int TGetCol(void);
int TMaxRow(void);
int TMaxCol(void);
int TSetPoint(int row, int col);
int TPrntChar(int c);
int TCLEOL(void);
int TClrWind(void);
int TClrLine(void);
int TCLEOW(void);
int TBell(void);
int TInit(char *term);
int TSize(void);
int TSizeSet(int rows, int cols);
int TFini(void);
int TForce(void);
int TDisStr(int row, int col, char *string);
int TPrntStr(char *string);
int T_Force(void);

/* sysdep.c */
char TGetKb(void);
int TKbChk(void);
int TKbPoll(void);
int TKbRdy(void);
int TKbWait(void);
int TKbInit(void);
int TKbFinit(void);
int TPutChar(int ochar);
int K_Flush(void);

/* support.c */
char **getflags(int argc, char **argv, int *bflag, int *newargc);
int error(char *msg1, char *msg2);
char *uname(void);
int lenstr(char *s);
int cmpstr(char *s1, char *s2);
int cmpbuf(char *s1, char *s2, int len);
char *cpystr(char *dst, char *s1, char *s2);
char *catstr(char *dst, char *s1, char *s2);
int btoi(char *s, int len, int *result, int sign);
int btos(char *s, int len, int *result, int sign);
char *ExeCute(char *cmd, char *tmpfile);

/* libc members used through the editor */
void exit(int status);
void *malloc(unsigned int size);
void free(void *p);
int remove(char *name);
char *getenv(char *name);

#endif /* _MINCE_PROTO_H */

/*
 * PC replacement for the PsyQ <libapi.h>: BIOS services (events, root
 * counters, controllers, memory card, the bu00: file system).
 *
 * open/read/write/close/lseek are renamed so they never bind to the C
 * runtime's POSIX functions of the same names.
 */
#ifndef PSX_LIBAPI_H
#define PSX_LIBAPI_H

#include <sys/types.h>
#include "kernel.h"
#include "psxapi.h"

#define open     psx_open
#define close    psx_close
#define lseek    psx_lseek
#define read     psx_read
#define write    psx_write
#define erase    psx_erase
#define format   psx_format
#define firstfile psx_firstfile
#define nextfile psx_nextfile

PSXAPI long SetRCnt(unsigned long spec, unsigned short target, long mode);
PSXAPI long GetRCnt(unsigned long spec);
PSXAPI long GetCr(void);
PSXAPI long StartRCnt(unsigned long spec);
PSXAPI long StopRCnt(unsigned long spec);
PSXAPI long ResetRCnt(unsigned long spec);

PSXAPI long OpenEvent(unsigned long desc, long spec, long mode, long (*func)());
PSXAPI long CloseEvent(long event);
PSXAPI long WaitEvent(long event);
PSXAPI long TestEvent(long event);
PSXAPI long EnableEvent(long event);
PSXAPI long DisableEvent(long event);
PSXAPI void DeliverEvent(unsigned long desc, unsigned long spec);
PSXAPI void UnDeliverEvent(unsigned long desc, unsigned long spec);

PSXAPI long open(char *name, unsigned long mode);
PSXAPI long close(long fd);
PSXAPI long lseek(long fd, long offset, long whence);
PSXAPI long read(long fd, void *buf, long n);
PSXAPI long write(long fd, void *buf, long n);
PSXAPI long erase(char *name);
PSXAPI long format(char *fs);
PSXAPI struct DIRENTRY *firstfile(char *name, struct DIRENTRY *dir);
PSXAPI struct DIRENTRY *nextfile(struct DIRENTRY *dir);

PSXAPI int EnterCriticalSection(void);
PSXAPI void ExitCriticalSection(void);
PSXAPI void FlushCache(void);
PSXAPI long Exec(struct EXEC *exec, long argc, char **argv);
PSXAPI void InitHeap(unsigned long *head, unsigned long size);

PSXAPI long InitPAD(char *bufA, long lenA, char *bufB, long lenB);
PSXAPI long StartPAD(void);
PSXAPI void StopPAD(void);
PSXAPI void ChangeClearPAD(long val);
PSXAPI void EnablePAD(void);
PSXAPI void DisablePAD(void);

PSXAPI void InitCARD(long val);
PSXAPI long StartCARD(void);
PSXAPI long StopCARD(void);
PSXAPI void _bu_init(void);
PSXAPI void _96_init(void);
PSXAPI void _96_remove(void);
PSXAPI long _card_info(long chan);
PSXAPI long _card_load(long chan);
PSXAPI long _card_clear(long chan);
PSXAPI long _card_read(long chan, long block, unsigned char *buf);
PSXAPI long _card_write(long chan, long block, unsigned char *buf);
PSXAPI void _new_card(void);

#endif /* PSX_LIBAPI_H */

/* sys/ioccom.h - ioctl command encoding, Darwin.
 *
 * Written for this package from the BSD ioctl encoding the
 * Darwin headers publish: the direction bits live in the top
 * three bits of the command word, the parameter size in bits
 * 16-28, the group letter in bits 8-15 and the command number
 * in the low byte.  The values are the platform's: IOC_VOID
 * is 0x20000000, IOC_OUT 0x40000000, IOC_IN 0x80000000 and
 * the parameter field is 13 bits wide (IOCPARM_MASK 0x1fff).
 */

#ifndef _TINYC_DARWIN_SYS_IOCCOM_H
#define _TINYC_DARWIN_SYS_IOCCOM_H

#define IOCPARM_MASK 0x1fff
#define IOCPARM_LEN(x) (((x) >> 16) & IOCPARM_MASK)
#define IOCBASECMD(x) ((x) & ~(IOCPARM_MASK << 16))
#define IOCGROUP(x) (((x) >> 8) & 0xff)
#define IOCPARM_MAX (IOCPARM_MASK + 1)

#define IOC_VOID 0x20000000
#define IOC_OUT 0x40000000
#define IOC_IN 0x80000000
#define IOC_INOUT (IOC_IN | IOC_OUT)
#define IOC_DIRMASK 0xe0000000

#define _IOC(inout, group, num, len) \
	((inout) | (((len) & IOCPARM_MASK) << 16) | ((group) << 8) | (num))
#define _IO(g, n) _IOC(IOC_VOID, (g), (n), 0)
#define _IOR(g, n, t) _IOC(IOC_OUT, (g), (n), sizeof(t))
#define _IOW(g, n, t) _IOC(IOC_IN, (g), (n), sizeof(t))
#define _IOWR(g, n, t) _IOC(IOC_INOUT, (g), (n), sizeof(t))

#endif /* _TINYC_DARWIN_SYS_IOCCOM_H */

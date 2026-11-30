/* sys/ioctl.h — the one ioctl request the wasm32 transport
 * surface uses: FIONBIO, interpreted by the host shim layer's
 * tinyc_xport_ioctl (which records the non-blocking intent;
 * the shim's sockets are non-blocking by construction). */
#ifndef _TINYC_SYS_IOCTL_H
#define _TINYC_SYS_IOCTL_H

#define FIONBIO 0x5421
#define FIONREAD 0x541B
#define FIOASYNC 0x5452

int ioctl(int fd, unsigned long request, ...);

#endif /* _TINYC_SYS_IOCTL_H */

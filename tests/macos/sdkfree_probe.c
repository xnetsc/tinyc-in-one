/* ABI probe for the bundled Darwin headers (vendor-darwin/).
 *
 * Prints one key=value line per ABI fact: struct sizes and field
 * offsets, scalar type widths, and the value of every constant
 * whose Darwin value differs from (or might be confused with)
 * the Linux one.  run_macos_sdkfree.sh compiles this file twice -
 * with clang + the platform SDK headers, and with the packaged
 * tinyc + the bundled headers while the SDK is hidden - and diffs
 * the outputs.  An empty diff is the platform confirming the
 * bundled declarations.
 *
 * Lines starting with INFO are excluded from the diff: the
 * setjmp buffers are deliberately oversized in the bundled
 * headers, so their sizes are reported for the record and are
 * settled by the platform's own value in the reference output.
 */
#include <stdio.h>
#include <stddef.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <sys/mman.h>
#include <sys/ucontext.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <setjmp.h>
#include <time.h>
#include <wchar.h>
#include <sched.h>
#include <errno.h>
#include <fenv.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/poll.h>
#include <sys/ioctl.h>
#include <sys/statvfs.h>
#include <sys/times.h>
#include <sys/utsname.h>
#include <termios.h>
#include <glob.h>
#include <regex.h>
#include <grp.h>
#include <pwd.h>
#include <ftw.h>
#include <search.h>
#include <ar.h>
#include <nl_types.h>
#include <semaphore.h>
#include <spawn.h>
#include <syslog.h>
#include <langinfo.h>
#include <fnmatch.h>
#include <iconv.h>
#include <fmtmsg.h>
#include <cpio.h>
#include <tar.h>

#define SZ(T) printf("sizeof_" #T "=%zu\n", sizeof(T))
#define OFF(T, f) printf("off_" #T "_" #f "=%zu\n", offsetof(T, f))
/* Offset of a register inside the thread-state struct the
 * mcontext's __ss member is declared with, without naming that
 * struct: the typedef names differ between the bundled header
 * and the platform headers (the platform SDK has no
 * __darwin_*_t typedef at all, so the reference probe must not
 * name one), so the type is taken from the __ss member itself.
 * The key is off___ss_<register> on both legs. */
#define OFF_SS(f) printf("off___ss_" #f "=%zu\n", \
	offsetof(__typeof__(((struct __darwin_mcontext64 *)0)->__ss), f))
#define K(name) printf(#name "=%lld\n", (long long)(name))

int main(void) {
    SZ(struct stat); SZ(struct timespec); SZ(struct timeval);
    SZ(struct dirent); SZ(struct flock); SZ(struct sigaction);
    SZ(stack_t); SZ(struct tm); SZ(struct rusage); SZ(struct rlimit);
    SZ(ucontext_t); SZ(struct __siginfo);
    SZ(struct __darwin_mcontext64);
    SZ(pthread_attr_t); SZ(pthread_mutex_t); SZ(pthread_mutexattr_t);
    SZ(pthread_cond_t); SZ(pthread_condattr_t); SZ(pthread_rwlock_t);
    SZ(pthread_rwlockattr_t); SZ(pthread_once_t); SZ(pthread_t);
    SZ(fd_set); SZ(mbstate_t); SZ(sigset_t); SZ(struct sched_param);
    SZ(off_t); SZ(time_t); SZ(dev_t); SZ(ino_t); SZ(mode_t);
    SZ(nlink_t); SZ(blksize_t); SZ(blkcnt_t); SZ(clock_t);
    SZ(suseconds_t); SZ(pid_t); SZ(uid_t); SZ(size_t); SZ(ptrdiff_t);
    SZ(fenv_t); SZ(fexcept_t);
    SZ(struct pollfd); SZ(struct termios); SZ(struct winsize);
    SZ(struct ttysize); SZ(glob_t); SZ(regex_t); SZ(regmatch_t);
    SZ(struct group); SZ(struct passwd); SZ(struct statvfs);
    SZ(struct tms); SZ(struct utsname); SZ(struct FTW); SZ(ENTRY);
    SZ(struct ar_hdr); SZ(sem_t); SZ(nfds_t); SZ(regoff_t);
    SZ(fsblkcnt_t); SZ(fsfilcnt_t); SZ(nl_catd);
    OFF(struct pollfd, events); OFF(struct pollfd, revents);
    OFF(struct termios, c_cc); OFF(struct termios, c_ispeed);
    OFF(struct termios, c_ospeed);
    OFF(glob_t, gl_pathv); OFF(glob_t, gl_errfunc);
    OFF(regex_t, re_nsub); OFF(regex_t, re_endp);
    OFF(regmatch_t, rm_eo);
    OFF(struct group, gr_gid); OFF(struct group, gr_mem);
    OFF(struct passwd, pw_uid); OFF(struct passwd, pw_change);
    OFF(struct passwd, pw_expire);
    OFF(struct statvfs, f_fsid); OFF(struct statvfs, f_namemax);
    OFF(struct utsname, machine);
    SZ(socklen_t); SZ(struct sockaddr); SZ(struct sockaddr_in);
    SZ(struct sockaddr_in6); SZ(struct sockaddr_storage);
    SZ(struct msghdr); SZ(struct cmsghdr); SZ(struct linger);
    SZ(struct addrinfo); SZ(struct hostent); SZ(struct servent);
    SZ(struct ip_mreq); SZ(struct in6_addr);
    OFF(struct sockaddr_in, sin_port); OFF(struct sockaddr_in, sin_addr);
    OFF(struct sockaddr_in6, sin6_port); OFF(struct sockaddr_in6, sin6_addr);
    OFF(struct sockaddr_in6, sin6_scope_id);
    OFF(struct addrinfo, ai_addrlen); OFF(struct addrinfo, ai_addr);
    OFF(struct addrinfo, ai_next);
    OFF(struct msghdr, msg_iov); OFF(struct msghdr, msg_control);
    OFF(struct msghdr, msg_flags);
    OFF(struct hostent, h_addr_list); OFF(struct servent, s_port);
    OFF(struct stat, st_size); OFF(struct stat, st_mtimespec);
    OFF(struct stat, st_birthtimespec); OFF(struct stat, st_blocks);
    OFF(struct dirent, d_name); OFF(struct dirent, d_reclen);
    OFF(struct tm, tm_gmtoff); OFF(struct rusage, ru_maxrss);
    OFF(struct flock, l_start); OFF(struct sigaction, sa_mask);
    OFF(ucontext_t, uc_sigmask); OFF(ucontext_t, uc_stack);
    OFF(ucontext_t, uc_link); OFF(ucontext_t, uc_mcsize);
    OFF(ucontext_t, uc_mcontext);
    OFF(struct __siginfo, si_code); OFF(struct __siginfo, si_addr);
/* The register offsets are taken through the type of the
 * mcontext's __ss member (OFF_SS, above), not through the bare
 * Mach struct names (struct x86_thread_state64 /
 * struct arm_thread_state64 live in <mach/.../thread_status.h>,
 * which <sys/ucontext.h> does not include) and not through the
 * __darwin_*_t typedefs (which only the bundled header provides;
 * the platform SDK has no such names, so the reference probe
 * would not compile). */
#if defined(__x86_64__)
    OFF(struct __darwin_mcontext64, __ss);
    OFF(struct __darwin_mcontext64, __fs);
    OFF_SS(__rip);
    OFF_SS(__rbp);
#elif defined(__aarch64__)
    OFF(struct __darwin_mcontext64, __ss);
    OFF(struct __darwin_mcontext64, __ns);
    OFF_SS(__pc);
    OFF_SS(__fp);
#endif
    printf("INFO sizeof_jmp_buf=%zu\n", sizeof(jmp_buf));
    printf("INFO sizeof_sigjmp_buf=%zu\n", sizeof(sigjmp_buf));
    K(O_CREAT); K(O_APPEND); K(O_CLOEXEC); K(O_RDONLY); K(O_RDWR);
    K(MAP_ANON); K(MAP_SHARED); K(PROT_READ); K(PROT_WRITE);
    K(CLOCK_REALTIME); K(CLOCK_MONOTONIC);
    K(SCHED_OTHER); K(SCHED_FIFO); K(SCHED_RR);
    K(SIGBUS); K(SIGUSR1); K(SIGSYS); K(SIGCHLD); K(SIGKILL);
    K(FPE_INTDIV); K(FPE_FLTDIV); K(SIG_HOLD);
    K(FP_NAN); K(FP_INFINITE); K(FP_ZERO); K(FP_NORMAL); K(FP_SUBNORMAL);
    K(FP_ILOGB0); K(FP_ILOGBNAN);
    K(FE_INVALID); K(FE_DIVBYZERO); K(FE_OVERFLOW); K(FE_UNDERFLOW);
    K(FE_INEXACT); K(FE_ALL_EXCEPT);
    K(FE_TONEAREST); K(FE_DOWNWARD); K(FE_UPWARD); K(FE_TOWARDZERO);
    K(EAGAIN); K(ENOTSUP); K(EDEADLK); K(EPERM); K(EINTR);
    K(PATH_MAX); K(RAND_MAX); K(BUFSIZ); K(FD_SETSIZE);
    K(SEEK_SET); K(F_GETFL); K(F_SETLK); K(AT_FDCWD);
    K(_SC_PAGESIZE); K(_SC_NPROCESSORS_ONLN); K(_SC_OPEN_MAX);
    K(AF_UNIX); K(AF_INET); K(AF_INET6); K(AF_ROUTE); K(AF_LINK);
    K(SOCK_STREAM); K(SOCK_DGRAM); K(SOCK_RAW); K(SOCK_RDM);
    K(SOCK_SEQPACKET);
    K(IPPROTO_IP); K(IPPROTO_TCP); K(IPPROTO_UDP); K(IPPROTO_IPV6);
    K(IPPROTO_RAW);
    K(SOL_SOCKET); K(SO_REUSEADDR); K(SO_KEEPALIVE); K(SO_BROADCAST);
    K(SO_LINGER); K(SO_SNDBUF); K(SO_RCVBUF); K(SO_SNDTIMEO);
    K(SO_RCVTIMEO); K(SO_ERROR); K(SO_TYPE); K(SO_NOSIGPIPE);
    K(SOMAXCONN);
    K(SHUT_RD); K(SHUT_WR); K(SHUT_RDWR);
    K(MSG_OOB); K(MSG_PEEK); K(MSG_DONTROUTE); K(MSG_WAITALL);
    K(MSG_DONTWAIT); K(MSG_NOSIGNAL);
    K(IP_TTL); K(IP_MULTICAST_IF); K(IP_ADD_MEMBERSHIP);
    K(IP_DROP_MEMBERSHIP); K(IPV6_V6ONLY);
    K(TCP_NODELAY); K(TCP_MAXSEG); K(TCP_NOPUSH); K(TCP_KEEPALIVE);
    K(TCP_KEEPINTVL); K(TCP_KEEPCNT); K(TCP_FASTOPEN);
    K(INADDR_LOOPBACK); K(INET_ADDRSTRLEN); K(INET6_ADDRSTRLEN);
    K(AI_PASSIVE); K(AI_CANONNAME); K(AI_NUMERICHOST);
    K(AI_NUMERICSERV); K(AI_ALL); K(AI_V4MAPPED_CFG);
    K(AI_ADDRCONFIG); K(AI_V4MAPPED);
    K(EAI_BADFLAGS); K(EAI_NONAME); K(EAI_AGAIN); K(EAI_FAIL);
    K(EAI_NODATA); K(EAI_FAMILY); K(EAI_SOCKTYPE); K(EAI_SERVICE);
    K(EAI_MEMORY); K(EAI_SYSTEM); K(EAI_OVERFLOW);
    K(NI_MAXHOST); K(NI_MAXSERV); K(NI_NOFQDN); K(NI_NUMERICHOST);
    K(NI_NAMEREQD); K(NI_NUMERICSERV); K(NI_DGRAM);
    K(POLLIN); K(POLLPRI); K(POLLOUT); K(POLLERR); K(POLLHUP);
    K(POLLNVAL); K(POLLRDNORM); K(POLLRDBAND); K(POLLWRBAND);
    K(POLLEXTEND); K(POLLATTRIB); K(POLLNLINK); K(POLLWRITE);
    K(POLLSTANDARD);
    K(NCCS); K(VEOF); K(VEOL); K(VERASE); K(VKILL); K(VINTR);
    K(VQUIT); K(VSUSP); K(VSTART); K(VSTOP); K(VMIN); K(VTIME);
    K(_POSIX_VDISABLE);
    K(IGNBRK); K(BRKINT); K(ICRNL); K(IXON); K(IXANY); K(IUTF8);
    K(OPOST); K(ONLCR); K(OCRNL);
    K(ECHO); K(ECHOE); K(ECHOK); K(ECHONL); K(ISIG); K(ICANON);
    K(IEXTEN); K(TOSTOP); K(NOFLSH);
    K(CSIZE); K(CS8); K(CSTOPB); K(CREAD); K(PARENB); K(HUPCL);
    K(CLOCAL); K(CRTSCTS);
    K(TCSANOW); K(TCSADRAIN); K(TCSAFLUSH);
    K(B0); K(B9600); K(B38400); K(B57600); K(B115200); K(B230400);
    K(EXTA); K(TCIFLUSH); K(TCIOFLUSH); K(TCOOFF); K(TCION);
    K(TIOCGETA); K(TIOCSETA); K(TIOCGWINSZ); K(TIOCSWINSZ);
    K(TIOCEXCL); K(TIOCSPGRP); K(TIOCSTI); K(TIOCPKT);
    K(FIONREAD); K(FIONBIO); K(FIOCLEX); K(TIOCM_RTS); K(TIOCM_DTR);
    K(CODESET); K(D_T_FMT); K(D_FMT); K(T_FMT); K(AM_STR); K(PM_STR);
    K(DAY_1); K(DAY_7); K(ABDAY_1); K(MON_1); K(MON_12);
    K(ABMON_1); K(ABMON_12); K(ERA); K(ERA_D_FMT); K(ALT_DIGITS);
    K(RADIXCHAR); K(THOUSEP); K(YESEXPR); K(NOEXPR); K(CRNCYSTR);
    K(D_MD_ORDER);
    K(GLOB_APPEND); K(GLOB_DOOFFS); K(GLOB_ERR); K(GLOB_MARK);
    K(GLOB_NOCHECK); K(GLOB_NOSORT); K(GLOB_BRACE); K(GLOB_NOMAGIC);
    K(GLOB_QUOTE); K(GLOB_TILDE); K(GLOB_LIMIT); K(GLOB_NOESCAPE);
    K(GLOB_NOSPACE); K(GLOB_ABORTED); K(GLOB_NOMATCH);
    K(FNM_NOMATCH); K(FNM_NOESCAPE); K(FNM_PATHNAME); K(FNM_PERIOD);
    K(FNM_CASEFOLD);
    K(REG_EXTENDED); K(REG_ICASE); K(REG_NOSUB); K(REG_NEWLINE);
    K(REG_NOSPEC); K(REG_PEND); K(REG_ENHANCED); K(REG_NOMATCH);
    K(REG_BADPAT); K(REG_ESPACE); K(REG_NOTBOL); K(REG_NOTEOL);
    K(REG_STARTEND);
    K(FTW_F); K(FTW_D); K(FTW_DNR); K(FTW_NS); K(FTW_SL);
    K(FTW_PHYS); K(FTW_MOUNT); K(FTW_DEPTH); K(FTW_CHDIR);
    K(LOG_EMERG); K(LOG_ALERT); K(LOG_CRIT); K(LOG_ERR);
    K(LOG_WARNING); K(LOG_NOTICE); K(LOG_INFO); K(LOG_DEBUG);
    K(LOG_KERN); K(LOG_USER); K(LOG_MAIL); K(LOG_DAEMON); K(LOG_AUTH);
    K(LOG_SYSLOG); K(LOG_LPR); K(LOG_NEWS); K(LOG_UUCP); K(LOG_CRON);
    K(LOG_AUTHPRIV); K(LOG_FTP); K(LOG_NETINFO); K(LOG_REMOTEAUTH);
    K(LOG_INSTALL); K(LOG_RAS); K(LOG_LOCAL0); K(LOG_LOCAL7);
    K(LOG_LAUNCHD); K(LOG_NFACILITIES);
    K(LOG_PID); K(LOG_CONS); K(LOG_ODELAY); K(LOG_NDELAY); K(LOG_PERROR);
    K(POSIX_SPAWN_RESETIDS); K(POSIX_SPAWN_SETPGROUP);
    K(POSIX_SPAWN_SETSIGDEF); K(POSIX_SPAWN_SETSIGMASK);
    K(POSIX_SPAWN_SETEXEC); K(POSIX_SPAWN_START_SUSPENDED);
    K(POSIX_SPAWN_SETSID); K(POSIX_SPAWN_CLOEXEC_DEFAULT);
    K(SEM_VALUE_MAX); K(ST_RDONLY); K(ST_NOSUID);
    K(MM_HALT); K(MM_ERROR); K(MM_WARNING); K(MM_INFO);
    K(MM_PRINT); K(MM_CONSOLE); K(MM_OK); K(MM_NOMSG);
    K(NL_SETD); K(NL_CAT_LOCALE); K(_SYS_NAMELEN); K(SARMAG);
    K(C_ISREG); K(C_ISLNK); K(TMAGLEN); K(TVERSLEN); K(REGTYPE);
#if defined(__x86_64__)
    K(FE_DENORMALOPERAND);
#elif defined(__aarch64__)
    K(FE_FLUSHTOZERO);
#endif
    {   dev_t dv = makedev(3, 0x12345);
        printf("makedev_v=%lld\n", (long long)dv);
        printf("major_v=%lld\n", (long long)major(dv));
        printf("minor_v=%lld\n", (long long)minor(dv));
    }
    {   fenv_t cur;
        int set_rc = fesetenv(FE_DFL_ENV);
        int get_rc = fegetenv(&cur);
        printf("FE_DFL_ENV_set=%d\n", set_rc);
        printf("FE_DFL_ENV_get=%d\n", get_rc);
#if defined(__x86_64__)
        printf("FE_DFL_ENV_eq=%d\n",
            cur.__control == (FE_DFL_ENV)->__control &&
            cur.__status == (FE_DFL_ENV)->__status &&
            cur.__mxcsr == (FE_DFL_ENV)->__mxcsr);
        printf("FE_DFL_variant=%d\n",
            FE_DFL_DISABLE_SSE_DENORMS_ENV != 0 &&
            fesetenv(FE_DFL_DISABLE_SSE_DENORMS_ENV) == 0);
#elif defined(__aarch64__)
        printf("FE_DFL_ENV_eq=%d\n",
            cur.__fpsr == (FE_DFL_ENV)->__fpsr &&
            cur.__fpcr == (FE_DFL_ENV)->__fpcr);
        printf("FE_DFL_variant=%d\n",
            FE_DFL_DISABLE_DENORMS_ENV != 0 &&
            fesetenv(FE_DFL_DISABLE_DENORMS_ENV) == 0);
#endif
        fesetenv(FE_DFL_ENV);
        printf("FE_DFL_ENV_except=%d\n", fetestexcept(FE_ALL_EXCEPT));
        printf("FE_DFL_ENV_round=%d\n", fegetround() == FE_TONEAREST);
    }
    printf("RLIM_INFINITY=%llu\n", (unsigned long long)RLIM_INFINITY);
    return 0;
}

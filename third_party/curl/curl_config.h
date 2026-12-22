// curl configuration for JellyPS3: an HTTP/1.1 client with TLS by mbedTLS, for the
// PS3 (PSL1GHT, newlib) and for the Linux build that runs the same code under
// sanitizers. Written by hand; curl's sources are unmodified.
#pragma once

#define CURL_OS "powerpc64-ps3-elf"
#define CURL_STATICLIB 1

// Only http and https exist in the binary: nothing else can be reached by a redirect.
#define HTTP_ONLY 1
#define CURL_DISABLE_ALTSVC 1
#define CURL_DISABLE_AWS 1
#define CURL_DISABLE_BINDLOCAL 1
#define CURL_DISABLE_CA_SEARCH 1
#define CURL_DISABLE_COOKIES 1
#define CURL_DISABLE_DICT 1
#define CURL_DISABLE_DIGEST_AUTH 1
#define CURL_DISABLE_DOH 1
#define CURL_DISABLE_FILE 1
#define CURL_DISABLE_FORM_API 1
#define CURL_DISABLE_FTP 1
#define CURL_DISABLE_GOPHER 1
#define CURL_DISABLE_HSTS 1
#define CURL_DISABLE_HTTPSIG 1
#define CURL_DISABLE_IMAP 1
#define CURL_DISABLE_IPFS 1
#define CURL_DISABLE_KERBEROS_AUTH 1
#define CURL_DISABLE_LDAP 1
#define CURL_DISABLE_LDAPS 1
#define CURL_DISABLE_MIME 1
#define CURL_DISABLE_MQTT 1
#define CURL_DISABLE_NEGOTIATE_AUTH 1
#define CURL_DISABLE_NETRC 1
#define CURL_DISABLE_NTLM 1
#define CURL_DISABLE_POP3 1
#define CURL_DISABLE_PROGRESS_METER 1
#define CURL_DISABLE_PROXY 1
#define CURL_DISABLE_RTSP 1
#define CURL_DISABLE_SHUFFLE_DNS 1
#define CURL_DISABLE_SMB 1
#define CURL_DISABLE_SMTP 1
#define CURL_DISABLE_SOCKETPAIR 1
#define CURL_DISABLE_TELNET 1
#define CURL_DISABLE_TFTP 1
#define CURL_DISABLE_WEBSOCKETS 1

#define USE_MBEDTLS 1

#define SIZEOF_INT 4
#define SIZEOF_LONG 8
#define SIZEOF_LONG_LONG 8
#define SIZEOF_SIZE_T 8
#define SIZEOF_CURL_OFF_T 8
#define SIZEOF_CURL_SOCKET_T 4
#define SIZEOF_OFF_T 8
#define SIZEOF_TIME_T 8

#define STDC_HEADERS 1
#define HAVE_ARPA_INET_H 1
#define HAVE_BOOL_T 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_GETTIMEOFDAY 1
#define HAVE_LONGLONG 1
#define HAVE_NETDB_H 1
#define HAVE_NETINET_IN_H 1
#define HAVE_POLL 1
#define HAVE_RECV 1
#define HAVE_SELECT 1
#define HAVE_SEND 1
#define HAVE_SOCKET 1
#define HAVE_STDBOOL_H 1
#define HAVE_STDINT_H 1
#define HAVE_STRCASECMP 1
#define HAVE_STRINGS_H 1
#define HAVE_STRUCT_TIMEVAL 1
#define HAVE_SYS_SOCKET_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TIME_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_UNISTD_H 1

#ifdef __PPU__
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>
#include <net/poll.h>
#include <net/socket.h>
// PSL1GHT has neither fcntl nor ioctl for sockets.
#define HAVE_IOCTL_FIONBIO 1
#define FIONBIO SO_NBIO
#define ioctl(fd, request, value) setsockopt(fd, SOL_SOCKET, request, value, sizeof(int))
// Descriptors carry bit 30 and do not fit in an fd_set: curl must use poll. Its
// only remaining select() call is a plain wait without descriptors.
static inline int jellyps3_wait(const struct timeval *tv) {
  usleep((unsigned)(tv->tv_sec * 1000000 + tv->tv_usec));
  return 0;
}
#define select(n, r, w, e, tv) jellyps3_wait(tv)
#else
#define _GNU_SOURCE 1
#define HAVE_FCNTL_O_NONBLOCK 1
#define HAVE_SYS_SELECT_H 1
#define HAVE_POLL_H 1
#define HAVE_CLOCK_GETTIME_MONOTONIC 1
#endif

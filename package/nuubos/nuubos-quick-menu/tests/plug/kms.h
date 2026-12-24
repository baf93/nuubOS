#define _GNU_SOURCE
#include <sys/socket.h>
int plug_socket(void);
#define PLUG_SOCKET plug_socket()
#define PLUG_BIND(s, a, n) ((void)(s), (void)(a), (void)(n), 0)

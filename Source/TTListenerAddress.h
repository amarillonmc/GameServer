#pragma once
#include <winsock2.h>
#include <windows.h>

inline bool TTBindLoopbackOnly()
{
    char mode[2] = {};
    return GetEnvironmentVariableA("TT_BIND_LOOPBACK", mode, sizeof(mode)) == 1 && mode[0] == '1';
}

inline unsigned long TTListenerAddress()
{
    return htonl(TTBindLoopbackOnly() ? INADDR_LOOPBACK : INADDR_ANY);
}
// Some legacy clients reject the literal 127.0.0.1. Internal services use .1.
inline unsigned long TTClientListenerAddress()
{
    return htonl(TTBindLoopbackOnly() ? 0x7F000002UL : INADDR_ANY);
}

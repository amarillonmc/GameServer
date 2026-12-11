#pragma once

namespace PlayerHostSession {
bool Begin(int index);
bool Active(int index);
bool Ready(int index);
void Tick();
void Shutdown();

// Socket callbacks run under the recursive GS object lock.
bool NetworkDetached(int index);
bool SuppressSend(int index);
bool HoldSlot(int index);
bool OnPeerClose(int index);
bool CloseHost(int index);
void NewConnection(int index);
void Removed(int index);
bool SuppressLogout(int index);
bool Frozen(int index);
bool BlockSave(int index);
bool RestrictedLobby(int index);
bool InterceptClient(int index, unsigned char head, const unsigned char* packet, int length);
int SendLogin(int index, const void* original, int length);
void JoinDisconnected();
void QueryJoinCapability();
void NormalLoginReply(int index, const char* account);
void JoinReply(const unsigned char* bytes, int length);
void DataReply(const unsigned char* bytes, int length);
int SendInventorySave(int index, const void* original, int length);
}

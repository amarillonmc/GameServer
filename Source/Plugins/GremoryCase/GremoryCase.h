#pragma once
namespace GremoryCase {
struct InventorySaveLock { InventorySaveLock(); ~InventorySaveLock(); };
bool Load(const char* settingsPath);
void Tick();
void BloodCastleWinner(int index, int questSerial);
bool HandleCommand(int index, const char* text);
void OpenWindow(int index, unsigned int page, unsigned int requestId);
void ClaimFromWindow(int index, unsigned int rewardId, unsigned int requestId);
void ClaimFromBot(int index);
void TickClaims();
void Receive(const unsigned char* packet, int length);
bool SendCharacterRequest(int index, const void* original, unsigned int length);
int SendInventorySave(int index, const void* packet, unsigned int length);
int SendAccountSave(int index, const void* packet, unsigned int length);
void AccountBalanceLoaded(int index, int balance);
bool IsClaimPending(int index);
bool FitsReservedWallet(int index, long long zenBalance, long long vipBalance);
int CreditZen(int index, long long amount);
bool ReserveZen(int index, int amount);
void ReleaseZen(int index, int amount);
inline bool StartCastleWithdrawal(int index,int amount) { return ReserveZen(index,amount); }
inline void EndCastleWithdrawal(int index,int amount) { ReleaseZen(index,amount); }
bool NeedsFullClaimSave(int index);
}

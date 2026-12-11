#include "stdafx.h"
#include "PlayerHostSession.h"
#include "PlayerHosting.h"
#include "../FakeOnline/FakeSession.h"
#include "HostWire.h"
#include "../GremoryCase/GremoryCase.h"
#include "GameMain.h"
#include "protocol.h"
#include "DSProtocol.h"
#include "DBSockMng.h"
#include "CashItemPeriodSystem.h"
#include "logproc.h"
#include <vector>

namespace {
using HostWire::Packet;
enum Phase {
    Idle, Registering, FlushingExit, Hosted, Saving, WaitingForTransfer, Finishing,
    CharacterList, Claiming, DrainingIO
};
struct State {
    volatile LONG phase;
    Packet identity, claim, granted;
    uint64_t connection;
    ULONGLONG since, retry;
    DWORD checkpointThread;
    bool emittingExit, wroteCheckpoint, notified, stopAfterTransfer;
    BYTE wasLive;
};
State slots[OBJMAXUSER] = {};
volatile LONG inUse = 0;
volatile LONG joinCapable = 0;
struct Lock {
    Lock() { EnterCriticalSection(&criti); }
    ~Lock() { LeaveCriticalSection(&criti); }
};
State* Get(int index) {
    return index >= OBJ_STARTUSERINDEX && index < OBJMAX ? &slots[index-OBJ_STARTUSERINDEX] : nullptr;
}
void Set(State& s, Phase next) {
    if (s.phase == Idle && next != Idle) InterlockedIncrement(&inUse);
    if (s.phase != Idle && next == Idle) InterlockedDecrement(&inUse);
    s.since = GetTickCount64();
    InterlockedExchange(&s.phase, next);
}
bool Owner(const State& s) { return s.phase >= Registering && s.phase <= Finishing; }
bool Lobby(const State& s) { return s.phase == CharacterList || s.phase == Claiming; }
bool Send(const Packet& identity, HostWire::Op op) {
    Packet p = identity;
    p.op = op;
    return wsJServerCli.GetConnect() && wsJServerCli.DataSend(reinterpret_cast<char*>(&p),sizeof(p));
}
bool Parse(const unsigned char* bytes, int length, Packet& p) {
    if (!bytes || length != sizeof(p)) return false;
    memcpy(&p, bytes, sizeof(p));
    return p.c == 0xC1 && p.head == HostWire::Head && p.version == HostWire::Version &&
        p.size == sizeof(p) && p.account[10] == 0 && p.character[10] == 0 && p.personalId[13] == 0;
}
uint64_t Nonce() {
    GUID id = {};
    if (FAILED(CoCreateGuid(&id))) return 0;
    uint64_t n;
    memcpy(&n, &id, sizeof(n));
    return n;
}
bool SameOwner(const Packet& a, const Packet& b) {
    return a.lease && a.lease == b.lease && a.source == b.source &&
        !_stricmp(a.account,b.account) && !strcmp(a.character,b.character);
}
bool SameClaim(const Packet& a, const Packet& b) {
    return SameOwner(a,b) && a.ticket && a.ticket == b.ticket &&
        a.claimant == b.claimant && a.connection && a.connection == b.connection;
}
bool CanCheckpoint(int index) {
    const OBJECTSTRUCT& o = gObj[index];
    return o.Type == OBJ_USER && o.Connected == PLAYER_PLAYING && o.AccountExtraInfoReceived &&
        o.PlayerExtraInfoReceived && (!ReadConfig.S6E2 || !gObjIsNewClass(&gObj[index]) || o.PlayerSkillTreeInfoReceived) &&
        !o.pTransaction && !o.m_bPShopOpen && !o.m_bPShopTransaction && !o.m_IfState.use &&
        !o.m_bMapSvrMoveReq && !o.m_bMapSvrMoveQuit && o.CloseCount < 1 &&
        o.m_iDuelUser < 0 && o.m_iDuelUserReserved < 0 && o.m_iDuelUserRequested < 0 &&
        !o.m_isDuelSpectator && !GremoryCase::IsClaimPending(index);
}
void CloseTransport(int index) {
    OBJECTSTRUCT& o = gObj[index];
    if (o.m_socket != INVALID_SOCKET) {
        shutdown(o.m_socket, SD_SEND);
        closesocket(o.m_socket);
        o.m_socket = INVALID_SOCKET;
    }
    o.PerSocketContext->m_socket = INVALID_SOCKET;
}
void Detach(int index, State& s) {
    CloseTransport(index);
    Set(s, Hosted);
    PlayerHosting::OnDetached(index);
    LogAddTD("[PlayerHosting] detached [%s][%s] slot %d",s.identity.account,s.identity.character,index);
}
void Resume(int index, State& s) {
    if (s.phase == Saving || s.phase == WaitingForTransfer) {
        gObj[index].Connected = PLAYER_PLAYING;
        gObj[index].Live = s.wasLive;
        gObj[index].m_State = 1;
        Set(s, Hosted);
    }
    s.claim = {};
}
void StartCheckpoint(int index, State& s) {
    if (!CanCheckpoint(index)) {
        LogAddTD("[PlayerHosting] reclaim deferred for busy character %s",s.identity.character);
        Send(s.claim, HostWire::Abort);
        s.claim = {};
        return;
    }
    // Keep ownership and the original object until Link confirms the transfer.
    // All item and character serialization uses the ordinary GS formats.
    Set(s,Saving);
    s.wasLive = gObj[index].Live;
    s.wroteCheckpoint = false;
    LPOBJ o = &gObj[index];
    gObjViewportClose(o);
    o->Connected = PLAYER_LOGGED;
    o->Live = FALSE;
    s.checkpointThread=GetCurrentThreadId();
    if (o->WarehouseSave) GDSetWarehouseList(index);
    g_CashItemPeriodSystem.GDReqPeriodItemUpdate(o);
    gObjSavePetItemInfo(index,0);
    GJSetCharacterInfo(o,index,FALSE);
    s.checkpointThread=0;
    if (!s.wroteCheckpoint) {
        LogAddTD("[PlayerHosting] could not send checkpoint for %s",s.identity.character);
        Send(s.claim,HostWire::Abort);
        Resume(index,s);
        return;
    }
}
void EndSource(int index, State& s, bool transferred) {
    if (s.phase == Registering || s.phase == FlushingExit) CloseTransport(index);
    if (!transferred && s.phase==Saving) {
        Send(s.claim,HostWire::Abort);
        Resume(index,s);
    }
    if (s.phase == Saving || s.phase == WaitingForTransfer) {
        gObj[index].Connected = PLAYER_PLAYING;
        gObj[index].Live = s.wasLive;
    }
    if (transferred) Set(s,Finishing);
    gObjDel(index);
}
void LobbyDenied(int index, State& s) {
    Set(s,CharacterList);
    GCServerMsgStringSend("Select your hosted character to reconnect.",index,1);
    GCCloseMsgSend(index,1);
}
}

bool PlayerHostSession::Active(int index) { const State* s=Get(index); return s && Owner(*s); }
bool PlayerHostSession::Ready(int index) {
    const State* s=Get(index);
    return s && s->phase==Hosted && gObj[index].Connected==PLAYER_PLAYING && !s->claim.ticket;
}
bool PlayerHostSession::NetworkDetached(int index) {
    const State* s=Get(index);
    return s && ((s->phase>=Hosted && s->phase<=Finishing) || s->phase==DrainingIO);
}
bool PlayerHostSession::HoldSlot(int index) { const State* s=Get(index); return s && s->phase==DrainingIO; }
bool PlayerHostSession::SuppressSend(int index) {
    const State* s=Get(index);
    return s && (NetworkDetached(index) || (s->phase==FlushingExit && !s->emittingExit));
}
bool PlayerHostSession::Frozen(int index) {
    const State* s=Get(index);
    return s && (s->phase==Saving || s->phase==WaitingForTransfer || s->phase==Finishing);
}
bool PlayerHostSession::BlockSave(int index) {
    const State* s=Get(index);
    return s && (s->phase==WaitingForTransfer || s->phase==Finishing ||
        (s->phase==Saving && (s->checkpointThread!=GetCurrentThreadId() || s->wroteCheckpoint)));
}
bool PlayerHostSession::RestrictedLobby(int index) { const State* s=Get(index); return s && Lobby(*s); }
void PlayerHostSession::NewConnection(int index) {
    State* s=Get(index);
    if (s) { s->connection=0; s->granted={}; }
}
bool PlayerHostSession::Begin(int index) {
    State* s=Get(index);
    if (!s || s->phase!=Idle || !joinCapable || gDisconnect || !wsJServerCli.GetConnect() ||
        gObj[index].m_socket==INVALID_SOCKET || FakeSession::Held(index) || !CanCheckpoint(index)) return false;
    Packet p=HostWire::Make(HostWire::Register);
    p.source=static_cast<int16_t>(index);
    p.lease=Nonce();
    if (!p.lease) return false;
    strcpy_s(p.account,gObj[index].AccountID);
    strcpy_s(p.character,gObj[index].Name);
    if (!Send(p,HostWire::Register)) return false;
    s->identity=p;
    s->claim={};
    s->notified=false; s->stopAfterTransfer=false;
    Set(*s,Registering);
    return true;
}
bool PlayerHostSession::OnPeerClose(int index) {
    State* s=Get(index);
    if (!s) return false;
    if (s->phase==FlushingExit) { Detach(index,*s); return true; }
    return NetworkDetached(index);
}
bool PlayerHostSession::CloseHost(int index) {
    State* s=Get(index);
    if (!s || !NetworkDetached(index)) return false;
    Lock lock;
    if (s->phase==DrainingIO) return true;
    if (s->phase==WaitingForTransfer) s->stopAfterTransfer=true;
    else if (Owner(*s)) EndSource(index,*s,false);
    return true;
}
bool PlayerHostSession::SuppressLogout(int index) {
    State* s=Get(index);
    if (!s || s->phase==Idle || s->phase==DrainingIO) return false;
    if (!s->notified) {
        if (Lobby(*s)) Send(s->identity,HostWire::Cancel);
        else if (s->phase!=Finishing && s->phase!=Registering) Send(s->identity,HostWire::Unregister);
        s->notified=true;
    }
    return s->phase!=Registering;
}
void PlayerHostSession::Removed(int index) {
    State* s=Get(index);
    if (!s || s->phase==Idle || s->phase==DrainingIO) return;
    SuppressLogout(index);
    if (Owner(*s)) PlayerHosting::OnEnded(index);
    s->identity={}; s->claim={}; s->connection=0;
    Set(*s,gObj[index].PerSocketContext->dwIOCount>0 ? DrainingIO : Idle);
}
int PlayerHostSession::SendLogin(int index,const void* original,int length) {
    State* s=Get(index);
    if (!joinCapable || !s || FakeSession::Active(index) || gObj[index].m_socket==INVALID_SOCKET)
        return wsJServerCli.DataSend((char*)original,length);
    // A disconnected socket's authenticated reply must never authorize the next
    // connection that happens to inherit its slot and account name.
    Packet p=HostWire::Make(HostWire::Login);
    p.claimant=static_cast<int16_t>(index);
    p.connection=Nonce();
    if (!p.connection || length<3 || length+sizeof(p)>255) return FALSE;
    strcpy_s(p.account,gObj[index].AccountID);
    s->connection=p.connection;
    std::vector<char> packet(length+sizeof(p));
    memcpy(packet.data(),original,length);
    memcpy(packet.data()+length,&p,sizeof(p));
    packet[1]=static_cast<char>(packet.size());
    int result=wsJServerCli.DataSend(packet.data(),static_cast<int>(packet.size()));
    SecureZeroMemory(packet.data(),packet.size());
    return result;
}
void PlayerHostSession::QueryJoinCapability() {
    JoinDisconnected();
    Packet p=HostWire::Make(HostWire::Hello);
    strcpy_s(p.account,"TT");
    Send(p,HostWire::Hello);
}
void PlayerHostSession::JoinDisconnected() {
    InterlockedExchange(&joinCapable,0);
    if (!inUse) return;
    Lock lock;
    for (int i=OBJ_STARTUSERINDEX;i<OBJMAX;++i) {
        State& s=*Get(i);
        // The coordinator releases account ownership when its server connection goes
        // away. Another server may already have loaded the last committed snapshot.
        if (Owner(s)) {
            LogAddTD("[PlayerHosting] JoinServer disconnected, retiring %s at last committed save",s.identity.character);
            s.notified=true;
            EndSource(i,s,true);
        } else if (Lobby(s)) {
            s.notified=true;
            CloseTransport(i);
            gObjDel(i);
        }
    }
}
void PlayerHostSession::NormalLoginReply(int index,const char* account) {
    State* s=Get(index);
    if (s && s->phase==Idle && !_stricmp(gObj[index].AccountID,account)) s->connection=0;
}
bool PlayerHostSession::InterceptClient(int index,unsigned char head,const unsigned char* bytes,int length) {
    State* s=Get(index);
    if (!s || s->phase==Idle) return false;
    if (!Lobby(*s)) return true;
    if (head==0x0E || head==0xE0) {
        gObj[index].ConnectCheckTime=GetTickCount();
        return true;
    }
    if (length<4) return true;
    if (head==0xF1 && bytes[3]==0x02) {
        if (length>=5 && bytes[4]==1 && s->phase==CharacterList) DataServerGetCharListRequest(index);
        else CloseClient(index);
        return true;
    }
    if (head!=0xF3 || s->phase!=CharacterList) return true;
    const BYTE sub=bytes[3];
    if (sub==0 || sub==0x7E) return false;
    if ((sub!=3 && sub!=0x15) || length<sizeof(PMSG_CHARMAPJOIN)) return true;
    char name[11]={};
    memcpy(name,bytes+4,10);
    if (strcmp(name,s->identity.character)) {
        LobbyDenied(index,*s);
        return true;
    }
    if (sub==0x15) return false; // Native S4 confirmation, followed by F3:03.
    if (Send(s->identity,HostWire::Claim)) Set(*s,Claiming);
    else LobbyDenied(index,*s);
    return true;
}
int PlayerHostSession::SendInventorySave(int index,const void* original,int length) {
    State* s=Get(index);
    const BYTE* bytes=static_cast<const BYTE*>(original);
    if (!s || s->phase!=Saving || s->wroteCheckpoint || length<4 || bytes[0]!=0xC2 || bytes[3]!=0x07)
        return cDBSMng.Send((char*)bytes,length);
    const int line=cDBSMng.m_ActiveServer;
    if (line<0 || line>1 || !cDBSMng.wsCDBS[line].GetConnect()) return FALSE;
    Packet p=s->claim;
    p.op=HostWire::Save;
    std::vector<char> packet(length+sizeof(p));
    memcpy(packet.data(),bytes,length);
    memcpy(packet.data()+length,&p,sizeof(p));
    packet[1]=static_cast<char>(packet.size()>>8);
    packet[2]=static_cast<char>(packet.size());
    // The character transaction, including any Gremory sequence, is confirmed by DS.
    s->wroteCheckpoint=cDBSMng.wsCDBS[line].DataSend(packet.data(),static_cast<int>(packet.size()))!=FALSE;
    return s->wroteCheckpoint;
}
void PlayerHostSession::DataReply(const unsigned char* bytes,int length) {
    Packet p;
    if (!Parse(bytes,length,p) || p.op!=HostWire::Saved || !inUse) return;
    Lock lock;
    State* s=Get(p.source);
    if (!s || s->phase!=Saving || !SameClaim(s->claim,p)) return;
    if (!p.result) {
        LogAddTD("[PlayerHosting] checkpoint rejected for %s",p.character);
        Send(s->claim,HostWire::Abort);
        Resume(p.source,*s);
        return;
    }
    Set(*s,WaitingForTransfer);
    LogAddTD("[PlayerHosting] checkpoint committed for %s",p.character);
    s->retry=GetTickCount64()+2000;
    Send(s->claim,HostWire::Released);
}
void PlayerHostSession::JoinReply(const unsigned char* bytes,int length) {
    Packet p;
    if (!Parse(bytes,length,p)) return;
    if (p.op==HostWire::Supported) {
        InterlockedExchange(&joinCapable,p.result==1 && !strcmp(p.account,"TT"));
        return;
    }
    // Join/character packets arrive on the GS window thread.
    if (p.op!=HostWire::Lobby && !inUse) {
        State* c=Get(p.claimant);
        if (p.op==HostWire::Granted && (!c || !SameClaim(c->granted,p))) Send(p,HostWire::Cancel);
        return;
    }
    Lock lock;
    State* s=Get(p.source);
    State* c=Get(p.claimant);
    switch (p.op) {
    case HostWire::Registered:
        if (s && s->phase!=Registering && Owner(*s) && SameOwner(s->identity,p)) return;
        if (!s || s->phase!=Registering || !SameOwner(s->identity,p)) {
            if (p.result) Send(p,HostWire::Unregister);
            return;
        }
        if (p.result && !CanCheckpoint(p.source)) {
            Set(*s,FlushingExit);
            EndSource(p.source,*s,false);
            return;
        }
        if (!p.result) {
            PlayerHosting::OnEnded(p.source);
            Set(*s,Idle);
            GCServerMsgStringSend("Offline hosting could not start.",p.source,1);
            return;
        }
        Set(*s,FlushingExit);
        GJSetCharacterInfo(&gObj[p.source],p.source,FALSE);
        s->emittingExit=true;
        PlayerHosting::SendExitNotice(p.source);
        s->emittingExit=false;
        break;
    case HostWire::Lobby:
        if (c && Lobby(*c) && SameClaim(c->identity,p)) return;
        FakeSession::NativeRequestFinished(p.claimant,FakeSession::NativeRequest::Login);
        if (!c || !p.lease || !p.ticket || !p.connection || c->phase!=Idle ||
            c->connection!=p.connection || gObj[p.claimant].m_socket==INVALID_SOCKET ||
            gObj[p.claimant].Connected!=PLAYER_CONNECTED || !gObj[p.claimant].LoginMsgSnd ||
            _stricmp(gObj[p.claimant].AccountID,p.account) ||
            !gObjSetAccountLogin(p.claimant,gObj[p.claimant].AccountID,p.userNumber,p.dbNumber,p.personalId)) {
            Send(p,HostWire::Cancel);
            return;
        }
        c->identity=p;
        c->notified=false;
        Set(*c,CharacterList);
        LogAddTD("[PlayerHosting] authenticated character list for %s, slot %d",p.account,p.claimant);
        gObj[p.claimant].LoginMsgSnd=FALSE;
        GCJoinResult(1,p.claimant);
        break;
    case HostWire::Prepare:
        if (!s || !Owner(*s) || !SameOwner(s->identity,p) || !p.ticket) {
            Send(p,HostWire::Abort); return;
        }
        if (s->claim.ticket && !SameClaim(s->claim,p)) { Send(p,HostWire::Abort); return; }
        if (s->phase==Hosted || s->phase==FlushingExit) {
            s->claim=p;
            if (s->phase==Hosted) StartCheckpoint(p.source,*s);
        }
        break;
    case HostWire::Abort:
        if (s && Owner(*s) && SameClaim(s->claim,p)) {
            Resume(p.source,*s);
            if (s->stopAfterTransfer) EndSource(p.source,*s,false);
        }
        if (c && Lobby(*c) && SameClaim(c->identity,p)) {
            // Link revoked this authenticated ticket; a fresh login can retry.
            GCCloseMsgSend(p.claimant,2);
            CloseClient(p.claimant);
        }
        break;
    case HostWire::Released:
        if (s && s->phase==WaitingForTransfer && SameClaim(s->claim,p) && p.result)
            EndSource(p.source,*s,true);
        break;
    case HostWire::Denied:
        if (s && s->phase==WaitingForTransfer && SameClaim(s->claim,p)) {
            // The coordinator cannot prove that the source still owns this ticket.
            // The snapshot committed; a conditional unregister is safe for either owner.
            Send(s->identity,HostWire::Unregister);
            EndSource(p.source,*s,true);
        }
        if (c && Lobby(*c) && c->identity.connection==p.connection && c->identity.ticket==p.ticket)
            LobbyDenied(p.claimant,*c);
        break;
    case HostWire::Granted:
        if (c && SameClaim(c->granted,p)) return;
        if (!c || c->phase!=Claiming || !SameClaim(c->identity,p) ||
            gObj[p.claimant].m_socket==INVALID_SOCKET || gObj[p.claimant].Connected!=PLAYER_LOGGED) {
            Send(p,HostWire::Cancel); return;
        }
        if (!p.result) { LobbyDenied(p.claimant,*c); return; }
        c->granted=p;
        c->identity={};
        c->connection=0;
        Set(*c,Idle);
        LogAddTD("[PlayerHosting] reclaim granted for %s, slot %d",p.character,p.claimant);
        // The account is now the ordinary native JS owner. DS reload validates the
        // same account and name and the usual map-server routing still applies.
        {
            PMSG_CHARMAPJOIN request={};
            memcpy(request.Name,p.character,sizeof(request.Name));
            gObj[p.claimant].m_PacketCheckTime=GetTickCount()-300;
            CGPCharacterMapJoinRequest(&request,p.claimant);
        }
        break;
    }
}
void PlayerHostSession::Tick() {
    if (!inUse) return;
    Lock lock;
    const ULONGLONG now=GetTickCount64();
    for (int i=OBJ_STARTUSERINDEX;i<OBJMAX;++i) {
        State& s=*Get(i);
        const ULONGLONG age=now-s.since;
        if (s.phase==DrainingIO && gObj[i].PerSocketContext->dwIOCount<=0) Set(s,Idle);
        else if (s.phase==Registering && age>15000) {
            // The server might have registered the request before the response was lost.
            // Disconnect normally to reconcile the owner rather than continuing with ambiguous authority.
            EndSource(i,s,false);
        } else if (s.phase==FlushingExit) {
            const _PER_IO_CONTEXT& send=gObj[i].PerSocketContext->IOContext[1];
            if ((!send.nWaitIO && !send.nSecondOfs) || age>5000) Detach(i,s);
        } else if (s.phase==Hosted) {
            if (s.claim.ticket) StartCheckpoint(i,s);
            else if (gObj[i].RegenOk==1) gObjMoveDataLoadingOK(i);
        } else if (s.phase==Saving && age>15000) {
            Send(s.claim,HostWire::Abort);
            Resume(i,s);
        } else if (s.phase==WaitingForTransfer && now>=s.retry) {
            Send(s.claim,HostWire::Released);
            s.retry=now+2000;
        } else if (Lobby(s) && age>90000) {
            CloseClient(i);
        }
    }
}
void PlayerHostSession::Shutdown() {
    if (!inUse) return;
    Lock lock;
    for (int i=OBJ_STARTUSERINDEX;i<OBJMAX;++i) {
        State& s=*Get(i);
        if (Owner(s)) {
            if (s.phase==WaitingForTransfer) Send(s.identity,HostWire::Unregister);
            EndSource(i,s,s.phase==WaitingForTransfer);
        }
        else if (Lobby(s)) { CloseTransport(i); gObjDel(i); }
    }
}

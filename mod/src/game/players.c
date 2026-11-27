#include "players.h"
#include "../core/framework.h"
#include "../core/early.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
static SRWLOCK players_lock=SRWLOCK_INIT;
static wl3_player players[3]={{0,-1,0,"","",false},{1,-1,0,"","",false},{232,-1,0,"","",false}};
static volatile LONG local=WL3_FACTION_PENDING;
static int (*local_reader)(void);
static size_t (*vanilla_reader)(wl3_player *,size_t);
static char local_reference[WL3_PLAYER_REFERENCE_SIZE], debug_slot[WL3_PLAYER_KEY_SIZE];
static int index_of(int f) { return f==0?0:f==1?1:f==232?2:-1; }
static bool token(const char *s,size_t limit) {
    size_t n=0;
    if(!s || !*s) return false;
    for(;*s;++s,++n) if(n>=limit-1 || !(isalnum((unsigned char)*s)||*s=='_'||*s=='-'||*s==':')) return false;
    return true;
}
bool wl3_is_player_faction(int f) { return f==0 || f==1 || (f==232 && wl3_max_players()>=3); }
bool wl3_is_guest_faction(int f) { return f!=0 && wl3_is_player_faction(f); }
int wl3_local_faction(void) { int f=local_reader?local_reader():-1;return f>=0?f:(int)InterlockedCompareExchange(&local,0,0); }
void wl3_players_set_local_reader(int (*reader)(void)) { local_reader=reader; }
void wl3_players_set_vanilla_reader(size_t (*reader)(wl3_player *,size_t)) { vanilla_reader=reader; }
static void (*session_observers[4])(void);
bool wl3_players_observe_sessions(void (*observer)(void)) {
    size_t i;
    for(i=0;i<sizeof(session_observers)/sizeof(session_observers[0]);++i) if(!session_observers[i] || session_observers[i]==observer) { session_observers[i]=observer; return true; }
    return false;
}
void wl3_players_begin(bool server) {
    size_t i;
    AcquireSRWLockExclusive(&players_lock);
    for(i=0;i<3;++i) { players[i].present=false; players[i].connection=0; players[i].connection_id=-1; players[i].reference[0]=0; }
    players[0].present=server;
    local_reference[0]=0;
    InterlockedExchange(&local,server?0:WL3_FACTION_PENDING);
    ReleaseSRWLockExclusive(&players_lock);
    for(i=0;i<sizeof(session_observers)/sizeof(session_observers[0]);++i) if(session_observers[i]) session_observers[i]();
}
void wl3_players_set_local(int f,const char *ref) {
    if(f!=WL3_FACTION_PENDING && !wl3_is_player_faction(f)) return;
    AcquireSRWLockExclusive(&players_lock);
    local_reference[0]=0;
    if(ref && token(ref,sizeof(local_reference))) strcpy_s(local_reference,sizeof(local_reference),ref);
    InterlockedExchange(&local,f);
    ReleaseSRWLockExclusive(&players_lock);
}
size_t wl3_players_snapshot(wl3_player *out,size_t cap) {
    size_t n=0; int i;
    if(!out) return 0;
    if(wl3_max_players()<3 && vanilla_reader)return vanilla_reader(out,cap);
    AcquireSRWLockShared(&players_lock);
    for(i=0;i<wl3_max_players() && n<cap;++i) if(players[i].present) out[n++]=players[i];
    ReleaseSRWLockShared(&players_lock); return n;
}
int wl3_player_faction_count(void) { wl3_player p[3]; return (int)wl3_players_snapshot(p,3); }
bool wl3_player_present(int f) {
    if(wl3_max_players()<3 && vanilla_reader) {
        wl3_player p[2];size_t j,n=vanilla_reader(p,2);
        for(j=0;j<n;++j)if(p[j].faction==f)return true;
        return false;
    }
    int i=index_of(f); bool result=false;
    if(i<0 || !wl3_is_player_faction(f)) return false;
    AcquireSRWLockShared(&players_lock); result=players[i].present; ReleaseSRWLockShared(&players_lock); return result;
}
int wl3_faction_for_connection(const void *conn) {
    wl3_player p[3]; size_t i,n=wl3_players_snapshot(p,3);
    if(!conn) return WL3_FACTION_PENDING;
    for(i=0;i<n;++i) if(p[i].connection==(uintptr_t)conn) return p[i].faction;
    return WL3_FACTION_PENDING;
}
int wl3_faction_for_connection_id(int id) {
    wl3_player p[3]; size_t i,n=wl3_players_snapshot(p,3);
    if(id<0) return WL3_FACTION_PENDING;
    for(i=0;i<n;++i) if(p[i].connection_id==id) return p[i].faction;
    return WL3_FACTION_PENDING;
}
bool wl3_connection_for_faction(int f,uintptr_t *conn,int *id) {
    wl3_player p[3]; size_t i,n=wl3_players_snapshot(p,3);
    for(i=0;i<n;++i) if(p[i].faction==f && p[i].connection) {
        if(conn)*conn=p[i].connection;
        if(id)*id=p[i].connection_id;
        return true;
    }
    return false;
}
bool wl3_local_reference_matches(const char *ref) {
    bool result;
    AcquireSRWLockShared(&players_lock);
    result=ref && local_reference[0] && strcmp(ref,local_reference)==0;
    ReleaseSRWLockShared(&players_lock); return result;
}
int wl3_players_assign(const char *key,const char *ref,const void *conn,int id) {
    int i,chosen=-1,result=WL3_FACTION_PENDING;
    if(!conn || id<0 || !token(ref,WL3_PLAYER_REFERENCE_SIZE) || (id && !token(key,WL3_PLAYER_KEY_SIZE))) return result;
    AcquireSRWLockExclusive(&players_lock);
    if(id==0) chosen=0;
    else {
        for(i=1;i<wl3_max_players();++i) {
            if(players[i].present && (players[i].connection==(uintptr_t)conn || players[i].connection_id==id)) {
                if(!strcmp(players[i].key,key)) chosen=i;
                goto done;
            }
        }
        for(i=1;i<wl3_max_players();++i) if(!strcmp(players[i].key,key)) {
            if(players[i].present) goto done; /* duplicate stable identity */
            chosen=i; break;
        }
        if(chosen<0) for(i=1;i<wl3_max_players();++i) if(!players[i].present) { chosen=i;break; }
    }
done:
    if(chosen>=0) {
        wl3_player *p=&players[chosen];
        p->present=true; p->connection=(uintptr_t)conn; p->connection_id=id;
        strcpy_s(p->reference,sizeof(p->reference),ref);
        if(id) strcpy_s(p->key,sizeof(p->key),key);
        result=p->faction;
    }
    ReleaseSRWLockExclusive(&players_lock); return result;
}
void wl3_players_remove(const void *conn) {
    int i;
    AcquireSRWLockExclusive(&players_lock);
    for(i=0;i<3;++i) if(players[i].connection==(uintptr_t)conn) {
        players[i].present=false; players[i].connection=0; players[i].connection_id=-1; players[i].reference[0]=0;
    }
    ReleaseSRWLockExclusive(&players_lock);
}
bool wl3_players_roster(const int factions[3]) {
    int i;
    for(i=0;i<3;++i) if(factions[i]!=-1 && factions[i]!=players[i].faction) return false;
    AcquireSRWLockExclusive(&players_lock);
    for(i=0;i<3;++i) players[i].present=factions[i]!=-1;
    ReleaseSRWLockExclusive(&players_lock); return true;
}
int wl3_orphan_faction(int f) { return f==232 && wl3_max_players()>=3 && !wl3_player_present(232)?0:f; }
bool wl3_players_parse(const char *text) {
    char keys[2][WL3_PLAYER_KEY_SIZE]={{0}}; const char *p=text; unsigned seen=0;
    if(!p || strncmp(p,"WL3PLAYERS1\n",12)) return false;
    p+=12;
    while(*p) {
        const char *eq=strchr(p,'='); const char *end=strchr(p,'\n'); int i; size_t len;
        if(!eq || !end || eq>end) return false;
        if(eq-p==1 && *p=='1') i=0;
        else if(eq-p==3 && !strncmp(p,"232",3)) i=1;
        else return false;
        if(seen&(1u<<i)) return false;
        len=(size_t)(end-eq-1); if(len>=sizeof(keys[i])) return false;
        memcpy(keys[i],eq+1,len); keys[i][len]=0;
        if(len && !token(keys[i],sizeof(keys[i]))) return false;
        seen|=1u<<i;p=end+1;
    }
    if(seen!=3 || (keys[0][0] && !strcmp(keys[0],keys[1]))) return false;
    AcquireSRWLockExclusive(&players_lock);
    if(players[1].present || players[2].present) { ReleaseSRWLockExclusive(&players_lock);return false; }
    memcpy(players[1].key,keys[0],sizeof(keys[0])); memcpy(players[2].key,keys[1],sizeof(keys[1]));
    ReleaseSRWLockExclusive(&players_lock);return true;
}
bool wl3_players_format(char *out,size_t size) {
    int n;
    if(!out || !size)return false;
    AcquireSRWLockShared(&players_lock);
    n=_snprintf_s(out,size,_TRUNCATE,"WL3PLAYERS1\n1=%s\n232=%s\n",players[1].key,players[2].key);
    ReleaseSRWLockShared(&players_lock);return n>=0;
}
bool wl3_players_load(const wchar_t *path) {
    FILE *f=NULL; char text[256]; size_t n;
    if(_wfopen_s(&f,path,L"rb") || !f)return false;
    n=fread(text,1,sizeof(text)-1,f);
    if(ferror(f) || !feof(f)) { fclose(f);return false; }
    fclose(f);if(memchr(text,0,n))return false;text[n]=0;return wl3_players_parse(text);
}
bool wl3_players_save(const wchar_t *path) {
    wchar_t tmp[MAX_PATH]; char text[256]; HANDLE file; DWORD written=0; bool ok;
    if(!wl3_players_format(text,sizeof(text)) || wcslen(path)+5>=MAX_PATH)return false;
    wcscpy_s(tmp,MAX_PATH,path);wcscat_s(tmp,MAX_PATH,L".tmp");
    file=CreateFileW(tmp,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE)return false;
    ok=WriteFile(file,text,(DWORD)strlen(text),&written,NULL)!=0 && written==strlen(text);
    if(ok)ok=FlushFileBuffers(file)!=0;
    CloseHandle(file);
    if(ok)ok=MoveFileExW(tmp,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
    if(!ok)DeleteFileW(tmp);
    return ok;
}
#if WL3_PUBLIC
void wl3_players_configure(void) {}
const char *wl3_debug_player_slot(void) {return "";}
#else
void wl3_players_configure(void) {
    wchar_t path[MAX_PATH]; char value[WL3_PLAYER_KEY_SIZE]; DWORD n;
    if(!wl3_settings()->debug_hooks)return;
    if(wl3_local_test()) {
        const char *slot=wl3_local_slot()==0?"host":wl3_local_slot()==1?"guest-a":"guest-b";
        strcpy_s(debug_slot,sizeof(debug_slot),slot);return;
    }
    n=GetModuleFileNameW(NULL,path,MAX_PATH);
    while(n && path[n-1]!=L'\\')--n;
    path[n]=0;wcscat_s(path,MAX_PATH,L"WL3MPFix.ini");
    wl3_local_path(path,L"WL3MPFix.ini");
    { wchar_t wide[WL3_PLAYER_KEY_SIZE];
      GetPrivateProfileStringW(L"WL3MPFix",L"DebugPlayerSlot",L"",wide,WL3_PLAYER_KEY_SIZE,path);
      if(!WideCharToMultiByte(CP_UTF8,0,wide,-1,value,sizeof(value),NULL,NULL))return;
    }
    if(token(value,sizeof(value)))strcpy_s(debug_slot,sizeof(debug_slot),value);
}
/* t06 harness bridge: immutable CLI slot overrides the legacy debug INI source. */
const char *wl3_debug_player_slot(void) {
    if(!wl3_settings()->debug_hooks)return "";
    int s=wl3_local_slot();return s==0?"host":s==1?"guest-a":s==2?"guest-b":debug_slot;
}
#endif

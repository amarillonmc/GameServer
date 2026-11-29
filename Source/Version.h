#ifdef _WIN64
#define ProjectName "VALINOR x64"
#else
#define ProjectName "VALINOR"
#endif
#define Creators "Titans Tech"
#define WebPage "www.titanstech.com"
#define EMails "sales@titanstech.com"
#define VersionName "ProjectTT 13"

//--------------------------
// GameServer Version
//--------------------------
#define TT_VERSION 13.01.00
#define TT_STRING_VALUE(v) #v
#define TT_STRING(v) TT_STRING_VALUE(v)
#define GAMESERVER_VERSION TT_STRING(TT_VERSION)

//----------------------------
//GameServer.rc definitions
//----------------------------
#ifdef _WIN64
#define GSText TT_STRING(GameServer Version TT_VERSION x64)
#else
#define GSText TT_STRING(GameServer Version TT_VERSION)
#endif
#define FVersion 13,1,0,0
#define FVersionValue GAMESERVER_VERSION



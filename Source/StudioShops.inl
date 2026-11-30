namespace {
struct StudioShopNpc { int npc, map, x, y; bool enabled; };
StudioShopNpc studioShopNpcs[StudioBindings::ShopLimit] = {};

bool ReadMerchantField(const wchar_t* section, const wchar_t* key, int maximum, int& value) {
    wchar_t text[256];
    DWORD length = GetPrivateProfileStringW(section, key, L"", text, _countof(text), L".\\StudioBindings.ini");
    if (!length || length == _countof(text) - 1) return false;

    wchar_t* end;
    errno = 0;
    const int base = _wcsnicmp(text, L"0x", 2) == 0 ? 16 : 10;
    const long number = wcstol(text, &end, base);
    if (end == text || errno || number < 0 || number > maximum) return false;
    while (*end == L' ' || *end == L'\t') ++end;
    if (*end && *end != L';') return false;
    value = static_cast<int>(number);
    return true;
}

bool ReadStudioStock(const std::wstring& file,CShop& shop) {
    std::ifstream in(file.c_str());
    if(!in) return false;
    shop.Init();
    std::string line; std::vector<std::string> row;
    const int maxValues[]={15,511,15,255,1,1,7,63};
    while(std::getline(in,line)) {
        if(!StudioBindings::Tokens(line,row)) return false;
        if(row.empty() || (row.size()==1 && row[0]=="end")) continue;
        int v[8];
        if(!StudioBindings::Fields(row,0,maxValues,8,v) || !shop.InsertItem(v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7])) return false;
    }
    return !in.bad();
}
void LoadStudioShops() {
    for(int id=MAX_SHOP;id<StudioBindings::ShopLimit;++id) {
        wchar_t section[24];swprintf_s(section,L"Shop%d",id);
        std::wstring file;
        bool configured;
        if (!StudioBindings::File(section, L"Shops", file, &configured)) {
            if (configured) {
                LogAddTD("[StudioShop] Invalid stock file name for Shop%d", id);
            } else {
                studioShopNpcs[id].enabled = false;
                ShopC[id].Init();
            }
            continue;
        }
        StudioShopNpc next={};
        if (!ReadMerchantField(section, L"Npc", USHRT_MAX, next.npc) ||
            !ReadMerchantField(section, L"Map", MAX_MAP_NUMBER - 1, next.map) ||
            !ReadMerchantField(section, L"X", UCHAR_MAX, next.x) ||
            !ReadMerchantField(section, L"Y", UCHAR_MAX, next.y) ||
            !IsNpcMonsterClass(next.npc)) {
            LogAddTD("[StudioShop] Invalid merchant binding for Shop%d",id); continue;
        }
        std::unique_ptr<CShop> stock(new CShop);
        if(!ReadStudioStock(file,*stock)) {LogAddTD("[StudioShop] Cannot load Shop%d",id);continue;}
        next.enabled = true;
        ShopC[id]=*stock;studioShopNpcs[id]=next;
    }

    // Resolve conflicts after loading so two merchants can swap positions in one reload.
    for (int id = MAX_SHOP; id < StudioBindings::ShopLimit; ++id) {
        StudioShopNpc& npc = studioShopNpcs[id];
        if (!npc.enabled) continue;
        const int owner = StudioShopAt(npc.npc, npc.map, npc.x, npc.y);
        if (owner == id) continue;
        LogAddTD("[StudioShop] Shop%d already uses NPC %d map %d at (%d,%d); disabling Shop%d",
                 owner, npc.npc, npc.map, npc.x, npc.y, id);
        npc.enabled = false;
        ShopC[id].Init();
    }
}
}

bool StudioShopAvailable(int id) {
    return id>=0 && (id<MAX_SHOP || (id<StudioBindings::ShopLimit && studioShopNpcs[id].enabled));
}
int StudioShopAt(int npc,int map,int x,int y) {
    for(int i=MAX_SHOP;i<StudioBindings::ShopLimit;++i) {
        const StudioShopNpc& d=studioShopNpcs[i];
        if(d.enabled && npc==d.npc && map==d.map && x==d.x && y==d.y) return i;
    }
    return -1;
}

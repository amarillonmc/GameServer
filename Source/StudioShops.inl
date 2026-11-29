namespace {
struct StudioShopNpc { int npc, map, x, y; bool enabled; };
StudioShopNpc studioShopNpcs[StudioBindings::ShopLimit] = {};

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
        if(!StudioBindings::File(section,L"Shops",file)) {
            studioShopNpcs[id].enabled=false; ShopC[id].Init(); continue;
        }
        StudioShopNpc next={StudioBindings::Number(section,L"Npc",-1),StudioBindings::Number(section,L"Map",-1),
            StudioBindings::Number(section,L"X",-1),StudioBindings::Number(section,L"Y",-1),true};
        if(next.npc<0 || next.map<0 || next.map>=MAX_MAP_NUMBER || next.x<0 || next.x>255 || next.y<0 || next.y>255) {
            LogAddTD("[StudioShop] Invalid merchant binding for Shop%d",id); continue;
        }
        std::unique_ptr<CShop> stock(new CShop);
        if(!ReadStudioStock(file,*stock)) {LogAddTD("[StudioShop] Cannot load Shop%d",id);continue;}
        ShopC[id]=*stock;studioShopNpcs[id]=next;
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

namespace {
struct StudioMonsterReward {
    int monster, map, chance;
    bool hasMaps;
    std::shared_ptr<CItemBagEx> bag;
};
typedef std::vector<StudioMonsterReward> StudioRewardList;
std::shared_ptr<StudioRewardList> studioRewards(new StudioRewardList);
}

bool CItemBagEx::ReadStudioBag(const std::wstring& file,bool& hasMaps) {
    std::ifstream in(file.c_str());
    if(!in) return false;
    m_bLoad=FALSE; m_iBagObjectCount=0; hasMaps=false;
    m_iDropZen=m_iEventItemType=m_iEventItemLevel=m_iEventItemDropRate=m_iExItemDropRate=0;
    m_iItemDropRate=100;
    int section=-1; std::string line; std::vector<std::string> row;
    const int limits0[]={MAX_MAP_NUMBER-1,1,255,255}, limits1[]={INT_MAX,15,511,15,10000,100,1000}, limits2[]={15,511,15,15,1,1,7,6};
    while(std::getline(in,line)) {
        if(!StudioBindings::Tokens(line,row)) return false;
        if(row.empty()) continue;
        if(section<0) {
            if(row.size()!=1 || !StudioBindings::Integer(row[0],0,2,section)) return false;
            continue;
        }
        if(row.size()==1 && row[0]=="end") {section=-1;continue;}
        int v[8];
        if(section==0) {
            if(!StudioBindings::Fields(row,0,limits0,4,v) || v[2]>v[3]) return false;
            hasMaps=true; CItemBagDropMapInfo& m=DropMapInfo[v[0]]; m.m_bIsDrop=v[1];m.m_MinMonsterLevel=v[2];m.m_MaxMonsterLevel=v[3];
        } else if(section==1) {
            if(!StudioBindings::Fields(row,1,limits1,7,v) || row[0].size()>=sizeof(m_sEventName)) return false;
            strcpy_s(m_sEventName,row[0].c_str());m_iDropZen=v[0];m_iEventItemType=ItemGetNumberMake(v[1],v[2]);
            m_iEventItemLevel=v[3];m_iEventItemDropRate=v[4];m_iItemDropRate=v[5];m_iExItemDropRate=v[6];
            if(m_iEventItemDropRate && m_iEventItemType<0) return false;
        } else {
            if(!StudioBindings::Fields(row,0,limits2,8,v) || v[2]>v[3] || m_iBagObjectCount>=MAX_ITEMBAG_ATTR || ItemGetNumberMake(v[0],v[1])<0) return false;
            CItemBagAttrEx& a=BagObject[m_iBagObjectCount++];a.m_type=v[0];a.m_index=v[1];a.m_minLevel=v[2];a.m_maxLevel=v[3];
            a.m_isskill=v[4];a.m_isluck=v[5];a.m_isoption=v[6];a.m_isexitem=v[7];
        }
    }
    m_bLoad=(section==-1 && m_iBagObjectCount>0 && !in.bad());
    return m_bLoad!=FALSE;
}
void CItemBagEx::DropStudioReward(LPOBJ mob,LPOBJ owner,bool hasMaps) {
    if(hasMaps && !IsEnableEventItemDrop(mob->m_Index)) return;
    if(m_iEventItemDropRate>0 && rand()%10000<m_iEventItemDropRate) {
        ItemSerialCreateSend(mob->m_Index,mob->MapNumber,mob->X,mob->Y,m_iEventItemType,m_iEventItemLevel,0,0,0,0,owner->m_Index,0,0);return;
    }
    if(rand()%100>=m_iItemDropRate) {
        if(m_iDropZen>0) MapC[mob->MapNumber].MoneyItemDrop(m_iDropZen,mob->X,mob->Y);
        return;
    }
    CItem item; int index;
    if(PickItem(item,index)) ItemSerialCreateSend(mob->m_Index,mob->MapNumber,mob->X,mob->Y,item.m_Type,item.m_Level,
        item.m_Durability,item.m_SkillOption,item.m_LuckOption,item.m_Z28Option,owner->m_Index,item.m_NewOption,0);
}
void LoadStudioBags() {
    std::shared_ptr<StudioRewardList> next(new StudioRewardList);
    for(int id=StudioBindings::BagBegin;id<StudioBindings::BagLimit;++id) {
        wchar_t section[24];swprintf_s(section,L"EventBag%d",id);std::wstring file;
        if(!StudioBindings::File(section,L"EventItemBags",file)) continue;
        StudioMonsterReward reward;
        reward.monster=StudioBindings::Number(section,L"Monster",-1);reward.map=StudioBindings::Number(section,L"Map",-1);
        reward.chance=StudioBindings::Number(section,L"Chance",10000);
        reward.bag.reset(new CItemBagEx);
        if(reward.monster<0 || reward.map < -1 || reward.map>=MAX_MAP_NUMBER || reward.chance<0 || reward.chance>10000 ||
           !reward.bag->ReadStudioBag(file,reward.hasMaps)) {
            LogAddTD("[StudioBag] Cannot load EventBag%d; keeping previous reward bindings",id);return;
        }
        next->push_back(reward);
    }
    std::atomic_store(&studioRewards,next);
}
void StudioMonsterDrops(LPOBJ mob,LPOBJ owner) {
    if(mob->Type!=OBJ_MONSTER || owner->Type!=OBJ_USER || mob->m_RecallMon>=0 || mob->MapNumber>=MAX_MAP_NUMBER) return;
    const std::shared_ptr<StudioRewardList> rules=std::atomic_load(&studioRewards);
    for(size_t i=0;i<rules->size();++i) {
        const StudioMonsterReward& rule=(*rules)[i];
        if(rule.monster==mob->Class && (rule.map==-1 || rule.map==mob->MapNumber) && rand()%10000<rule.chance)
            rule.bag->DropStudioReward(mob,owner,rule.hasMaps);
    }
}

// Unique variants only. Keep an inventory identity across the fit and draw.
// Never repeat the inventory transaction when the game temporarily blocks drawing.
struct VariantDraw {
    Ped ped{};
    uint32_t weapon=0, mod=0, slot=0;
    int inv=0, copies=0;
    uint64_t guid[2]{};
    double until=0;
};
static VariantDraw pendingDraw{};
static unsigned drawGeneration=0;
static bool samePlayer(const VariantDraw& d) {
    return d.ped.valid() && d.ped==game::me() && game::exists(d.ped) && !ENTITY::IS_ENTITY_DEAD(d.ped) &&
           INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(d.ped)==d.inv && carried(d.ped,d.weapon);
}
static bool checkPart(const VariantDraw& d,bool requireHeldCopy) {
    PartRec gun;
    if(!samePlayer(d)||!recOf(d.inv,d.guid,&gun)||gun.item()!=d.weapon||
       (requireHeldCopy && d.copies>1 && !gun.b[0x28]))return false;
    int matching=0;
    for(uint32_t i=0;i<gun.kids();++i) {
        PartRec child;
        if(!childOf(d.inv,d.guid,i,&child))return false;
        if(child.slot()!=d.slot || !child.b[0x28])continue;
        if(child.item()!=d.mod)return false;
        ++matching;
    }
    return matching==1;
}
static void drawCopy(const VariantDraw& d,int attempt) {
    if(d.copies==1 && attempt%2) {
        WEAPON::SET_CURRENT_PED_WEAPON(d.ped,d.weapon,TRUE,0,FALSE,FALSE,0);
    } else {
        alignas(16) uint64_t g[4]={d.guid[0],d.guid[1],0,0};
        vh::invoke<uint64_t>(0xC2A86DC7ED046A01ull,d.ped,g,TRUE,0,FALSE,FALSE,0);
    }
}
// The inventory and the render object become current on different frames.
// Only mask a visible weapon object we actually own during the initial equip.
struct VariantMask {
    Entity hidden{};
    void reset(){
        if(hidden.valid() && game::exists(hidden) && ENTITY::IS_ENTITY_AN_OBJECT(hidden))ENTITY::SET_ENTITY_VISIBLE(hidden,TRUE);
        hidden={};
    }
    ~VariantMask(){reset();}
    void update(Entity obj){
        if(obj!=hidden)reset();
        if(!obj.valid()||!game::exists(obj)||!ENTITY::IS_ENTITY_AN_OBJECT(obj))return;
        if(obj!=hidden && ENTITY::IS_ENTITY_VISIBLE(obj)){hidden=obj;ENTITY::SET_ENTITY_VISIBLE(obj,FALSE);}
    }
};
enum class DrawState { ready, blocked, cancelled };
static DrawState settleDraw(const VariantDraw& d,VariantMask& mask,bool first,bool fitted){
    if(!samePlayer(d))return DrawState::cancelled;
    const auto previous=currentWeapon(d.ped);
    if(fitted && previous && previous!=kUnarmed && previous!=d.weapon)return DrawState::cancelled;
    bool seen=false;
    Entity last{};
    int stable=0;
    for(int frame=0;frame<75;++frame){
        if(!samePlayer(d)||PED::IS_PED_SHOOTING(d.ped))return DrawState::cancelled;
        auto h=currentWeapon(d.ped);
        if(h && h!=kUnarmed && h!=d.weapon && (seen||previous!=h))return DrawState::cancelled;
        if(h==d.weapon){
            seen=true;
            const auto obj=WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(d.ped,0);
            mask.update(obj);
            stable=obj.valid() && game::exists(obj)?(last==obj?stable+1:1):0;
            last=obj;
            if(stable>=(first?31:3)){
                PartRec gun;
                if(!recOf(d.inv,d.guid,&gun)||gun.item()!=d.weapon)return DrawState::cancelled;
                if((d.copies==1||gun.b[0x28])&&(!fitted||checkPart(d,true)))return DrawState::ready;
            }
        }else{
            if(seen)return DrawState::cancelled;
            if(frame>=45)return DrawState::blocked;
            if(frame%10==0){
                if(fitted&&!checkPart(d,false))return DrawState::cancelled;
                drawCopy(d,frame/10);
                if(currentWeapon(d.ped)==d.weapon)
                    mask.update(WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(d.ped,0));
            }
        }
        WAIT(0);
    }
    return DrawState::blocked;
}
static bool showVariant(const VariantDraw& d,VariantMask& mask,bool settled){
    if(!checkPart(d,false))return false;
    if(settled && currentWeapon(d.ped)!=d.weapon)return false;
    if(!settled||currentWeapon(d.ped)!=d.weapon){
        if(settleDraw(d,mask,true,true)!=DrawState::ready)return false;
    }
    if(!checkPart(d,true)||PED::IS_PED_SHOOTING(d.ped))return false;
    mask.update(WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(d.ped,0));
    // Never accept the first in-hand object as the rebuilt variant. The game
    // may have created it from the stock part before the inventory mutation.
    int away=0;
    for(int i=0;i<32 && away<2;++i){
        if(!samePlayer(d)||PED::IS_PED_SHOOTING(d.ped))return false;
        const auto h=currentWeapon(d.ped);
        if(h && h!=kUnarmed && h!=d.weapon)return false;
        if(h==d.weapon && i%12==0){
            if(!checkPart(d,true))return false;
            WEAPON::SET_CURRENT_PED_WEAPON(d.ped,kUnarmed,TRUE,0,FALSE,FALSE,0);
        }
        WAIT(0);
        if(!samePlayer(d))return false;
        const auto after=currentWeapon(d.ped);
        if(after && after!=kUnarmed && after!=d.weapon)return false;
        away=(!after||after==kUnarmed)?away+1:0;
    }
    if(away<2||!checkPart(d,false))return false;
    mask.reset();
    const auto result=settleDraw(d,mask,false,true);
    util::log("variant rebuild %08X/%08X: holster=1 redraw=%d slot=%08X",d.weapon,d.mod,int(result==DrawState::ready),d.slot);
    return result==DrawState::ready;
}
static void cancelDraw() {
    ++drawGeneration;
    pendingDraw = {};
}
static void resumeVariant(double now,const Ped& p) {
    if(!pendingDraw.weapon)return;
    const auto d=pendingDraw;
    if(now>d.until || p!=d.ped || !game::exists(p) || ENTITY::IS_ENTITY_DEAD(p)) {pendingDraw={};return;}
    const auto selected=currentWeapon(p);
    if((selected && selected!=kUnarmed && selected!=d.weapon) || PED::IS_PED_SHOOTING(p)){pendingDraw={};return;}
    if(jobs::busy() || ui::isOpen())return;
    pendingDraw={};
    const auto generation=drawGeneration;
    jobs::post("Unique Variants",[d,generation] {
        if(generation!=drawGeneration || util::now()>d.until || !samePlayer(d) || ui::isOpen())return;
        const uint32_t h=currentWeapon(d.ped);
        if((h && h!=kUnarmed && h!=d.weapon)||PED::IS_PED_SHOOTING(d.ped))return;
        VariantMask mask;
        if(!showVariant(d,mask,false))util::log("variant draw %08X/%08X: still unconfirmed after menu close",d.weapon,d.mod);
    });
}
static std::string fitAndDraw(const Ped& p,const CatVariant& v) {
    cancelDraw();
    if(!game::exists(p)||p!=game::me()||ENTITY::IS_ENTITY_DEAD(p)||PED::IS_PED_SHOOTING(p))return "gun";
    const auto initial=currentWeapon(p);
    if(!give(p,v.base,false))return "gun";
    if(p!=game::me()||!game::exists(p)||ENTITY::IS_ENTITY_DEAD(p))return "gun";
    wmods::Gun g;
    std::string why;
    if(!wmods::readGun(p,v.base,&g,&why))return why.empty()?"gun":why;
    VariantDraw d{p,v.base,v.mod,v.slot,g.inv,g.copies,{g.guid[0],g.guid[1]},0};
    const auto cur=currentWeapon(p);
    if(cur && cur!=kUnarmed && cur!=initial && cur!=v.base)return "gun";
    VariantMask mask;
    const auto landed=settleDraw(d,mask,initial!=v.base,false);
    if(landed==DrawState::cancelled||!samePlayer(d)||PED::IS_PED_SHOOTING(d.ped))return "gun";
    if(landed==DrawState::blocked && d.copies>1)return "verify";
    // Recheck the copy after the equip animation. Never fit another copy.
    wmods::Gun actual;
    if(!wmods::readGun(p,v.base,&actual,&why)||actual.inv!=d.inv||
       actual.guid[0]!=d.guid[0]||actual.guid[1]!=d.guid[1]||actual.copies!=d.copies)return "verify";
    std::string how;
    const auto result=wmods::fit(p,v.base,v.mod,v.slot,&how);
    if(!result.empty())return result;
    for(int i=0;i<8&&!checkPart(d,false);++i) {
        if(!samePlayer(d)||PED::IS_PED_SHOOTING(d.ped))return "verify";
        WAIT(0);
    }
    if(!checkPart(d,false))return "verify";
    util::log("variant fit %08X/%08X: verified copy %d/%d slot %08X, %s",d.weapon,d.mod,g.copy+1,g.copies,d.slot,how.c_str());
    if(landed==DrawState::ready) {
        if(currentWeapon(d.ped)!=d.weapon)return "undrawn";
        if(showVariant(d,mask,true))return "";
    }
    if(samePlayer(d)&&ui::isOpen()&&!PED::IS_PED_SHOOTING(p)) {
        const auto h=currentWeapon(p);
        if(!h||h==kUnarmed||h==d.weapon) {
            d.until=util::now()+30.0;pendingDraw=d;
            util::log("variant draw %08X/%08X: waiting for menu close, current=%08X",d.weapon,d.mod,h);
            return "pending";
        }
    }
    return "undrawn";
}

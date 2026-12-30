// Unique variants only. Keep an inventory identity across the fit and draw.
// Never repeat the inventory transaction when the game temporarily blocks drawing.
struct VariantDraw {
    Ped ped{};
    uint32_t weapon=0, mod=0, slot=0;
    int inv=0, copies=0;
    uint64_t guid[2]{};
    double until=0;
    uint32_t original=0;
    unsigned generation=0;
    bool lab=false;
    uint32_t gunSlot=0;

    bool expired() const { return until > 0 && util::now() >= until; }

    // While waiting, a transition from an armed selection to empty hands
    // retires the request. A request made empty-handed still works.
    bool accepts(uint32_t held) const {
        if (!held || held == kUnarmed)
            return !original || original == kUnarmed;
        return held == weapon || held == original;
    }
};
static VariantDraw pendingDraw{};
static unsigned drawGeneration=0;
static bool drawsStopped = false;
static bool drawing = false;
static bool samePlayer(const VariantDraw& d) {
    return d.generation==drawGeneration && d.ped.valid() && d.ped==game::me() && game::exists(d.ped) && !ENTITY::IS_ENTITY_DEAD(d.ped) &&
           INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(d.ped)==d.inv && carried(d.ped,d.weapon);
}
// Read the live inventory at handoffs, not on every frame of a menu or animation.
static bool sameCopy(const VariantDraw& d) {
    wmods::Gun gun;
    return samePlayer(d) && wmods::readGun(d.ped, d.weapon, &gun, nullptr) &&
           gun.inv == d.inv && gun.copies == d.copies &&
           gun.guid[0] == d.guid[0] && gun.guid[1] == d.guid[1];
}
static bool copyPresent(const VariantDraw& d) {
    return samePlayer(d) && wmods::hasGunCopy(d.ped, d.inv, d.weapon, d.copies, d.guid, d.gunSlot);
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
    if(!d.until && d.copies==1 && attempt%2) {
        WEAPON::SET_CURRENT_PED_WEAPON(d.ped,d.weapon,TRUE,0,FALSE,FALSE,0);
    } else {
        alignas(16) uint64_t g[4]={d.guid[0],d.guid[1],0,0};
        vh::invoke<uint64_t>(0xC2A86DC7ED046A01ull,d.ped,g,TRUE,0,FALSE,FALSE,0);
    }
}
// A hot reload can discard the worker stack. Only the cancellation receipt
// survives. Never change entity visibility, even temporarily across a WAIT.
static std::string drawKey(const char* name) {
#ifdef _WIN32
    return std::string(name) + "_" + std::to_string(GetCurrentProcessId());
#else
    return std::string(name) + "_Sim";
#endif
}
static const auto noticeKey = drawKey("Kerosene_VariantDraw");
static bool writeMarker(const std::string& key, const char* value) {
#ifdef _WIN32
    return SetEnvironmentVariableA(key.c_str(), value) != FALSE;
#else
    return (value ? setenv(key.c_str(), value, 1) : unsetenv(key.c_str())) == 0;
#endif
}
static std::string takeMarker(const std::string& key) {
#ifdef _WIN32
    char value[80] = {};
    const auto n = GetEnvironmentVariableA(key.c_str(), value, sizeof value);
    if (!n || n >= sizeof value) return {};
#else
    const char* value = std::getenv(key.c_str());
    if (!value) return {};
#endif
    std::string saved(value);
    return writeMarker(key, nullptr) ? saved : std::string{};
}
static bool parseNumber(const char*& first, const char* end, uint64_t& n) {
    const auto r = std::from_chars(first, end, n);
    first = r.ptr;
    return r.ec == std::errc{};
}
enum class EquipState { ready, blocked, cancelled };
static EquipState settleDraw(VariantDraw& d, bool first){
    bool seen=false;
    Entity last{};
    int stable=0;
    for(int frame=0;frame<75;++frame){
        if (d.expired() || !samePlayer(d) || PED::IS_PED_SHOOTING(d.ped)) return EquipState::cancelled;
        auto h=currentWeapon(d.ped);
        if(!d.accepts(h))return EquipState::cancelled;
        if(h==d.weapon){
            d.original=d.weapon;
            seen=true;
            const auto obj=WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(d.ped,0);
            stable=obj.valid() && game::exists(obj)?(last==obj?stable+1:1):0;
            last=obj;
            if(stable>=(first?31:3)){
                PartRec gun;
                if(!recOf(d.inv,d.guid,&gun)||gun.item()!=d.weapon)return EquipState::cancelled;
                if((d.copies==1||gun.b[0x28])&&checkPart(d,true))return EquipState::ready;
            }
        }else{
            if(seen)return EquipState::cancelled;
            if(frame>=45)return EquipState::blocked;
            if(frame%10==0){
                // WAIT may have changed the inventory even with the same gun selected.
                if (!copyPresent(d) || !checkPart(d, false) || d.expired()) return EquipState::cancelled;
                drawCopy(d,frame/10);
                if (currentWeapon(d.ped) == d.weapon) d.original = d.weapon;
            }
        }
        WAIT(0);
    }
    return EquipState::blocked;
}
static bool showVariant(VariantDraw& d, bool settled){
    if(!checkPart(d,false))return false;
    if(settled && currentWeapon(d.ped)!=d.weapon)return false;
    if(!settled){
        if(settleDraw(d, true)!=EquipState::ready)return false;
    }
    if(!checkPart(d,true)||PED::IS_PED_SHOOTING(d.ped))return false;
    if (!sameCopy(d)) return false;
    // Never accept the first in-hand object as the rebuilt variant. The game
    // may have created it from the stock part before the inventory mutation.
    int away=0;
    for(int i=0;i<32 && away<2;++i){
        if (d.expired() || !samePlayer(d) || PED::IS_PED_SHOOTING(d.ped)) return false;
        const auto h=currentWeapon(d.ped);
        if(h && h!=kUnarmed && h!=d.weapon)return false;
        if(h==d.weapon && i%12==0){
            if (!checkPart(d, true) || !copyPresent(d) || d.expired()) return false;
            WEAPON::SET_CURRENT_PED_WEAPON(d.ped,kUnarmed,TRUE,0,FALSE,FALSE,0);
        }
        WAIT(0);
        if (d.expired() || !samePlayer(d) || PED::IS_PED_SHOOTING(d.ped)) return false;
        const auto after=currentWeapon(d.ped);
        if(after && after!=kUnarmed && after!=d.weapon)return false;
        // A player can switch to another copy during WAIT without changing the hash.
        if (after == d.weapon) {
            uint64_t held[2]{};
            if (heldGuid(d.ped, held)) {
                if (held[0] != d.guid[0] || held[1] != d.guid[1]) return false;
            } else if (d.copies > 1 || !sameCopy(d)) return false;
        }
        away=(!after||after==kUnarmed)?away+1:0;
        if (away && !copyPresent(d)) return false;
    }
    if(away<2||!checkPart(d,false))return false;
    // We requested this holster ourselves. Only this redraw may start empty-handed.
    auto redraw = d;
    redraw.original = kUnarmed;
    const auto result=settleDraw(redraw, false);
    util::log("variant rebuild %08X/%08X: holster=1 redraw=%d slot=%08X",d.weapon,d.mod,int(result==EquipState::ready),d.slot);
    return result == EquipState::ready && sameCopy(d);
}
enum class DrawOutcome { drawn, cancelled, expired, failed };

static bool checkedDrawReceipt = false;
static void finishDraw(VariantDraw d, DrawOutcome result);
static void reportReloadedDraw() {
    if (checkedDrawReceipt) return;
    checkedDrawReceipt = true;
    const auto saved = takeMarker(noticeKey);
    if (saved.size() < 2 || (saved[0] != 'L' && saved[0] != 'M')) return;
    const char* p = saved.data() + 1;
    const char* end = saved.data() + saved.size();
    uint64_t mod;
    if (!parseNumber(p, end, mod) || p != end || mod > UINT32_MAX) return;
    const auto* v = findVariant(uint32_t(mod));
    if (!v) return;
    VariantDraw retired;
    retired.mod = v->mod;
    retired.weapon = v->base;
    retired.lab = saved[0] == 'L';
    finishDraw(retired, DrawOutcome::cancelled);
}
static void finishDraw(VariantDraw d, DrawOutcome result) {
    if (d.generation == drawGeneration && pendingDraw.weapon) {
        writeMarker(noticeKey, nullptr);
        pendingDraw = {};
        drawing = false;
    }
    const char* status = result == DrawOutcome::drawn ? "drawn" : result == DrawOutcome::expired ? "expired" :
                         result == DrawOutcome::cancelled ? "cancelled" : "unconfirmed";
    util::log("%s %08X/%08X: fitted, deferred draw %s", d.lab ? "wvar" : "variant", d.weapon, d.mod, status);
    if (d.lab) return;
    const auto* v = findVariant(d.mod);
    if (!v) return;
    const auto name = cards::itemName(v->mod, i18n::nameHash("weapon", v->mod, v->name));
    switch (result) {
    case DrawOutcome::drawn:     util::notify("%s drawn.", name.c_str()); break;
    case DrawOutcome::cancelled: util::notify("Draw cancelled: %s.", name.c_str()); break;
    case DrawOutcome::expired:   util::notify("Draw timed out: %s.", name.c_str()); break;
    case DrawOutcome::failed:    util::notify("Couldn't confirm drawing %s.", name.c_str()); break;
    }
}
static void cancelDraw() {
    reportReloadedDraw();
    if (pendingDraw.weapon) finishDraw(pendingDraw, DrawOutcome::cancelled);
    ++drawGeneration;
}
static void stopDraws() {
    drawsStopped = true;
    cancelDraw();
}
static bool interrupted(const VariantDraw& d) {
    return !samePlayer(d) || PED::IS_PED_SHOOTING(d.ped) || !d.accepts(currentWeapon(d.ped));
}
static void resumeVariant(double now, const Ped& p) {
    reportReloadedDraw();
    if (drawsStopped || drawing || !pendingDraw.weapon) return;
    if (now >= pendingDraw.until || p != pendingDraw.ped || !game::exists(p) ||
        ENTITY::IS_ENTITY_DEAD(p) || PED::IS_PED_SHOOTING(p)) {
        finishDraw(pendingDraw, now >= pendingDraw.until ? DrawOutcome::expired : DrawOutcome::cancelled);
        return;
    }
    const auto selected = currentWeapon(p);
    if (!pendingDraw.accepts(selected)) return cancelDraw();
    if (selected == pendingDraw.weapon) pendingDraw.original = selected;
    if (jobs::busy() || ui::isOpen()) return;

    // Keep observing the selection while queued. A stale job cannot take a newer request.
    jobs::post("Unique Variants", [generation = pendingDraw.generation] {
        if (!pendingDraw.weapon || pendingDraw.generation != generation) return;
        if (ui::isOpen()) return;
        // Keep the request owned by cancelDraw even while this worker yields.
        auto d = pendingDraw;
        drawing = true;
        if (d.expired()) return finishDraw(d, DrawOutcome::expired);
        if (interrupted(d) || !copyPresent(d) || !checkPart(d, false)) return finishDraw(d, DrawOutcome::cancelled);
        if (d.copies > 1 && currentWeapon(d.ped) == d.weapon && !sameCopy(d))
            return finishDraw(d, DrawOutcome::cancelled);
        const bool drawn = showVariant(d, false);
        if (generation != drawGeneration) return;  // cancelled while suspended
        if (!drawn && d.expired()) return finishDraw(d, DrawOutcome::expired);
        if (interrupted(d) || !copyPresent(d)) return finishDraw(d, DrawOutcome::cancelled);
        finishDraw(d, drawn ? DrawOutcome::drawn : DrawOutcome::failed);
    });
}
static std::string fitAndDraw(const Ped& p,const CatVariant& v,bool lab=false) {
    if (drawsStopped) return "gun";
    cancelDraw();
    if(!game::exists(p)||p!=game::me()||ENTITY::IS_ENTITY_DEAD(p)||PED::IS_PED_SHOOTING(p))return "gun";
    const auto generation=drawGeneration;
    const auto initial=currentWeapon(p);
    if (!give(p, v.base, GiveMode::FitVariant, nullptr, true, nullptr, Keep::Yes)) return "gun";
    if(p!=game::me()||!game::exists(p)||ENTITY::IS_ENTITY_DEAD(p))return "gun";
    wmods::Gun g;
    std::string why;
    if(!wmods::readGun(p,v.base,&g,&why))return why.empty()?"gun":why;
    VariantDraw d{p,v.base,v.mod,v.slot,g.inv,g.copies,{g.guid[0],g.guid[1]},0,initial,generation,lab,g.slot};
    // Fit before requesting the weapon. No stock draw, hidden object or
    // equip animation can outlive this inventory transaction.
    if (interrupted(d) || g.copies > 64) return "verify";
    std::string how;
    const auto result=wmods::fit(p,v.base,v.mod,v.slot,&how,&g);
    if(!result.empty())return result;
    for(int i=0;i<8&&!checkPart(d,false);++i) {
        if(!samePlayer(d)||PED::IS_PED_SHOOTING(d.ped))return "verify";
        WAIT(0);
    }
    if(!checkPart(d,false))return "verify";
    util::log("variant fit %08X/%08X: verified copy %d/%d slot %08X, %s",d.weapon,d.mod,g.copy+1,g.copies,d.slot,how.c_str());
    if (interrupted(d) || !copyPresent(d)) return "undrawn";
    // A holstered gun need not be the locker's preferred copy. The draw
    // uses its GUID. Require proof of the held copy before any holster.
    const auto landed = settleDraw(d, initial != v.base);
    if (landed == EquipState::cancelled || interrupted(d) || !copyPresent(d)) return "undrawn";
    if (currentWeapon(p) == d.weapon) d.original = d.weapon;
    const bool settled = landed == EquipState::ready;
    if (settled && currentWeapon(d.ped) != d.weapon) return "undrawn";
    // The menu may have closed while the attachment was being verified.
    if (settled || !ui::isOpen()) {
        if (showVariant(d, settled)) return "";
        if (!ui::isOpen() || interrupted(d) || !copyPresent(d) || !checkPart(d, false)) return "undrawn";
    }
    const auto receipt = (lab ? "L" : "M") + std::to_string(d.mod);
    if (!writeMarker(noticeKey, receipt.c_str())) return "undrawn";
    d.until = util::now() + 30.0;
    pendingDraw = d;
    util::log("variant draw %08X/%08X: waiting for menu close, current=%08X",d.weapon,d.mod,d.original);
    return "pending";
}

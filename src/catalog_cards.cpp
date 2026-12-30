// Read-only catalogue view. Keys identify original text, never a menu translation or a web description.
#include "kerosene.h"
#include "catalog_cards.h"
#include <algorithm>
#include <map>
#include <unordered_map>

namespace cards {
namespace {
struct Fauna { uint64_t id; uint32_t name,description; const char *model,*category; };
struct Publication { uint32_t id, title, back, front; };
struct Entry { uint32_t id,name,description; };
#include "catalog_extra.inc"
template<class T, size_t N, class K>
const T* record(const T (&table)[N],K id) {
    auto it=std::lower_bound(table,table+N,id,[](const T& row,K k){return row.id<k;});
    return it!=table+N && it->id==id ? it : nullptr;
}
using Labels = std::map<uint32_t, std::string>;
Labels english, selected;
bool vehicleIndex = false, deckIndex = false;
std::string language;

// Prefer Kerosene's local labels to English when the game index is absent or incomplete.
bool missingLocal(uint32_t key) {
    return language!="en-US" && selected.count(key)==0;
}
std::map<uint64_t,std::string> animalLabels;
struct CardCaption { std::string title, edition; };
std::unordered_map<uint32_t, CardCaption> captions;
std::map<uint32_t,std::string> weaponLabels;
std::map<std::string,std::string> modelLabels;

// The local index is built from the player's text resources. No changes to game settings on a menu language switch.
Labels readLabels(const std::string& code) {
    Labels out;
    const auto path = util::dataDir() + L"cache\\catalog\\" + util::toWide(code) + L".bin";
    FILE* file = _wfopen(path.c_str(), L"rb");
    if (!file) return {};
    uint32_t header[2];
    bool ok = fread(header, 4, 2, file) == 2 && header[0] == 0x314C434B && header[1] <= 8000;
    for (unsigned i = 0; ok && i < header[1]; ++i) {
        uint32_t id; uint16_t n;
        if (fread(&id,4,1,file)!=1 || fread(&n,2,1,file)!=1 || !id || !n || n>4096) { ok=false; break; }
        std::string value(n, '\0');
        ok = fread(value.data(),1,n,file)==n && value.find('\0')==std::string::npos && out.emplace(id,std::move(value)).second;
    }
    if (ok) ok = fgetc(file)==EOF && !ferror(file);
    fclose(file);
    if (!ok) out.clear();
    return out;
}
// Base ratings only. Do not represent them as measurements of a specific setup.
void basePerformance(Data& out,const std::string& model,bool modified) {
    using Scores=std::array<uint16_t,7>;
    static const auto ratings=[](){
        std::map<std::string,Scores> rows;
        FILE* f=_wfopen((util::dataDir()+L"cache\\catalog\\base.bin").c_str(),L"rb");
        if (!f) return rows;
        uint32_t header[2];
        bool ok=fread(header,4,2,f)==2 && header[0]==0x3152564B && header[1]<=4096;
        for (unsigned i=0;ok && i<header[1];++i) {
            char name[32]; Scores score;
            ok=fread(name,1,sizeof name,f)==sizeof name && name[0] && !name[31] &&
               fread(score.data(),2,7,f)==7 && score[0]<=9999 && score[1]<=9999 &&
               rows.emplace(name,score).second;
        }
        if (!ok || fgetc(f)!=EOF || ferror(f)) rows.clear();
        fclose(f);
        return rows;
    }();
    auto it=ratings.find(model);
    if (it==ratings.end()) return;
    if (modified) {
        // Shared model data is not a measurement of the selected build.
        out.ratingScope=baseModelLabel();
    }
    const auto& score=it->second;
    out.road=score[0]; out.offroad=score[1];
    const uint32_t keys[]={0x0968799F,0x87FA1F00,0x2094CFEC,0x9701E5DC,0x10D2C716};
    for (int i=0;i<5;++i) {
        auto label=text(keys[i]);
        if (missingLocal(keys[i])) label=i18n::tr(label);
        int value=score[i+2];
        if (!label.empty() && value>0)
            out.metrics.emplace_back(label,util::fmt("%d.%d",value/10,value%10));
    }
}
const Details* lookup(uint32_t id) {
    auto it = std::lower_bound(std::begin(details),std::end(details),id,[](const Details& a,uint32_t b){return a.id<b;});
    return it!=std::end(details) && it->id==id ? it : nullptr;
}
std::string raw(uint32_t k) {
    if (!k) return {};
    auto local = selected.find(k);
    if (local != selected.end()) return local->second;
    auto fallback = english.find(k);
    return fallback == english.end() ? std::string() : fallback->second;
}
std::string trimLabel(std::string r) {
    // Russian captions and French stat labels can end in a non-breaking space.
    // Preserve separators inside numbers and names.
    r = util::trim(r);
    while (r.size() >= 2 && r.compare(r.size()-2, 2, "\xC2\xA0")==0) r.resize(r.size()-2);
    return util::trim(r);
}
std::string clean(const std::string& v) {
    std::string r;
    for (size_t i=0;i<v.size();) {
        if (v[i]=='~') {
            auto end=v.find('~',i+1);
            if (end!=std::string::npos && end-i<60) {
                if (v.substr(i,end-i+1)=="~n~") r+=' ';
                i=end+1; continue;
            }
        }
        r+=v[i++];
    }
    return trimLabel(r);
}
void add(std::vector<std::string>& v, const std::string& s) { if (!s.empty()) v.push_back(s); }
std::string join(const std::string& a,const std::string& b) {
    return a.empty()?b:b.empty()||a==b?a:a+" · "+b;
}
void cardBack(Data& out,const std::string& value,int deck) {
    if ((deck>11 && deck!=16) || value.empty()) return;
    std::vector<std::string> lines;
    for (size_t i=0;i<value.size();) {
        auto end=value.find("~n~",i);
        add(lines,clean(value.substr(i,end-i)));
        if (end==std::string::npos) break;
        i=end+3;
    }
    for (size_t i=0; i<lines.size(); ++i) {
        const auto& line=lines[i];
        size_t p=line.find('|'), n=1;
        if (p==std::string::npos) p=line.find(':');
        if (p==std::string::npos) p=line.find("："),n=3;
        if (!p || p==std::string::npos) continue;
        auto label=trimLabel(line.substr(0,p)), v=trimLabel(line.substr(p+n));
        // Some labels put the separator inside the last word ("Combate:s 1832").
        // Keep the native letters and accept only a separate numeric suffix.
        if (!v.empty() && v.front()>='a' && v.front()<='z' && v.size()>2 && v[1]==' ' &&
            v[2]>='0' && v[2]<='9' && p+n<line.size() && line[p+n]==v.front()) {
            label+=v.front();
            v=util::trim(v.substr(2));
        }
        if (label.empty() || v.find_first_of("0123456789")==std::string::npos ||
            v.find_first_not_of("0123456789.,% -+  ")!=std::string::npos) continue;
        out.metrics.emplace_back(label,v);
        if (out.metrics.size()==4) {
            if (deck<10 && i+1<lines.size() && lines[i+1].find('|')==std::string::npos) {
                out.role=lines[i+1];
                if (i+2<lines.size() && lines[i+2].find('|')==std::string::npos)
                    out.role=join(out.role,lines[i+2]);
            }
            return;
        }
    }
    out.metrics.clear();
}
} // namespace

const BaseVehicle* baseRow(const std::string& model) {
    static const auto index = [] {
        std::unordered_map<std::string, const BaseVehicle*> rows;
        for (const auto& row : models) rows.emplace(row.model, &row);
        return rows;
    }();
    const auto it = index.find(model);
    return it == index.end() ? nullptr : it->second;
}

const SpecialRow* kitRow(const std::string& model, const std::string& setup) {
    const auto pos = setup.find("presets=");
    if (pos == std::string::npos || (pos && setup[pos-1] != ';')) return nullptr;
    for (const auto& row : versions)
        if (model == row.model && setup.compare(pos, std::string::npos, row.setup) == 0) return &row;
    return nullptr;
}
std::string taxiName() {
    auto label = text(0x3B1882F9);
    return label.empty() ? i18n::tr("Taxi") : label;
}
std::string taxiDescription() { return text(0x5D8ADFDA); }

// Some models share the same in-game title (trailers, tools, golf clubs).
// Prefer the trainer’s more specific per-ID label, then number only true ties.
// This only changes presentation; favorites, spawns and pictures keep their IDs.
template<class Key, class Lookup>
static void distinguish(std::map<Key,std::string>& labels, Lookup localized) {
    std::map<std::string,int> counts;
    for (const auto& pair : labels) ++counts[pair.second];
    for (auto& pair : labels) {
        if (counts[pair.second]<2) continue;
        auto name=localized(pair.first);
        if (!name.empty()) pair.second=name;
    }
    counts.clear();
    for (const auto& pair : labels) ++counts[pair.second];
    std::map<std::string,int> next;
    for (auto& pair : labels) if (counts[pair.second]>1) {
        const int index=++next[pair.second];
        pair.second+=" · "+std::to_string(index);
    }
}

void selectLanguage(const std::string& code) {
    const auto previous = language;
    language = code;
    if (!deckIndex || !vehicleIndex) {
        english=readLabels("en-US");
        // A pre-Progress cache can still serve the original menus. Do not show
        // raw IDs or dead links for names it predates.
        auto has=[](uint32_t key) { return english.count(key)!=0; };
        // Older caches may be readable but have no pack or subject labels.
        deckIndex=true;
        for (auto key : decks)
            if (key && !has(key)) deckIndex=false;
        for (const auto& entry : packs) {
            const auto* row=lookup(entry.id);
            if (!row || !has(row->labels[Name]) || !has(row->labels[Subject])) {
                deckIndex=false;
                break;
            }
        }
        vehicleIndex=has(0x3B1882F9) && has(0x5D8ADFDA);
        for (const auto& cls : vehicleClasses)
            vehicleIndex &= has(cls.label);
        for (const auto& row : models)
            if (row.progress) vehicleIndex &= has(row.progress) && has(row.description);
        for (const auto& theme : themes) vehicleIndex &= has(theme.label);
        for (const auto& row : standouts) vehicleIndex &= has(row.label) && has(row.description);
        for (const auto& row : extraPresets) vehicleIndex &= has(row.label) && has(row.description);
        if (!vehicleIndex && !english.empty()) util::log("Catalog: rebuild the vehicle text cache for the Progress menu");
    }
    selected = language=="en-US" ? Labels{} : readLabels(language);
    captions.clear();
    animalLabels.clear();
    modelLabels.clear();
    weaponLabels.clear();
    for (const auto& row : models) {
        auto name=text(row.progress);
        if (name.empty()) name=text(row.label);
        // The Progress name includes the make. The trainer only knows the
        // short model name, so keep the full English label in Turkish.
        if (missingLocal(row.progress) && (language!="tr-TR" || !row.progress)) {
            if (row.label && selected.count(row.label)) name=text(row.label);
            else name=i18n::name("vehicle",row.model,name);
        }
        if (!name.empty()) modelLabels.emplace(row.model,std::move(name));
    }
    distinguish(modelLabels,[](const auto& model){ return i18n::name("vehicle",model,""); });
    for (const auto& row : details) {
        if (pack(row.id) || weapons::variantPictureBase(row.id)) continue;
        auto name=text(row.labels[Name]);
        if (missingLocal(row.labels[Name])) name=i18n::nameHash("weapon",row.id,name);
        if (!name.empty()) weaponLabels.emplace(row.id,std::move(name));
    }
    distinguish(weaponLabels,[](uint32_t id) {
        return i18n::nameHash("weapon", id, weapons::catalogName(id));
    });
    items::refreshLabels();
    util::log("Catalog: %s, native text index %zu, English %zu (previous %s)", language.c_str(), selected.size(),
              english.size(), previous.empty() ? "none" : previous.c_str());
}
bool ready() { return deckIndex; }
bool vehicleCatalogReady() { return vehicleIndex; }
const std::string& catalogLanguage() { return language; }

// Localized names can contain nonbreaking and narrow nonbreaking spaces.
// Keep the original typography on screen, but accept a normal space when typing.
std::string searchKey(std::string s) {
    size_t out = 0;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = s[i++];
        if (c == 0xC2 && i < s.size() && (unsigned char)s[i] == 0xA0) {
            ++i;
            s[out++] = ' ';
        } else if (c == 0xE2 && s.compare(i, 2, "\x80\xAF") == 0) {
            i += 2;
            s[out++] = ' ';
        } else {
            s[out++] = char(c >= 'A' && c <= 'Z' ? c + 32 : c);
        }
    }
    s.resize(out);
    return s;
}
std::string text(uint32_t key) { return clean(raw(key)); }
std::string baseModelLabel() {
    // A missing native language pack must not mask a translated trainer label.
    constexpr uint32_t key = 0x00C8182E;
    if (!missingLocal(key)) {
        auto label = text(key);
        if (!label.empty()) return label;
    }
    return language=="en-US" ? "Base Model" : i18n::tr("Base model");
}
std::string caption(Section id) {
    // Navigation only. These names describe the organization of the trainer.
    static const char* const en[]={"Standard Vehicles","Standout Vehicles","Special Variants","Standard Weapons","Unique Weapons","Unassigned","Preset not verified in game.","Other Models"};
    return i18n::tr(en[id]);
}
std::string field(uint32_t id, Field f) {
    auto row=lookup(id);
    if (!row) return {};
    if (f==Name) {
        auto it=weaponLabels.find(id);
        if (it!=weaponLabels.end()) return it->second;
    }
    auto value=text(row->labels[f]);
    if (!missingLocal(row->labels[f])) return value;
    if (f==Name) return i18n::nameHash(pack(id)?"item":"weapon",id,value);
    // Kerosene’s variant summaries identify a seller, not this artwork’s blurb.
    if (f==Description && !pack(id) && !weapons::variantPictureBase(id)) return i18n::nameHash("weapon_desc",id,value);
    if (f==Class || f==Caliber || f==Fire || f==Maker)
        return i18n::name("weapon_label",value,value);
    return value;
}
std::string itemName(uint32_t id,const std::string& original) {
    auto name=field(id,Name);
    return name.empty() ? original : name;
}
std::string description(uint32_t id) {return field(id,Description);}
std::string standoutName(const StandoutRow& v) {
    auto s=text(v.label);
    return s.empty()?util::fmt("%s [%08X]",v.model,v.preset):s;
}
std::string themeName(const Theme& v) {
    auto title=text(v.label);
    return title.empty()?util::fmt("%08X",v.label):title;
}
std::string vehicleName(const std::string& model,const std::string& setup,const std::string& original) {
    if (!setup.empty()) {
        const auto* special=kitRow(model,setup);
        if (!special) return original;
        auto name=text(special->label);
        if (!name.empty() && !missingLocal(special->label)) return name;
        const auto pos = setup.find("presets=");
        if (pos == std::string::npos) return name.empty() ? original : name;
        auto fallback=name.empty() ? original : name;
        if (name.empty() && setup.rfind("name=",0)==0 && pos>6 && setup[pos-1]==';')
            fallback=setup.substr(5,pos-6);
        return i18n::name("vehicle_variant",model+"|"+setup.substr(pos+8),fallback);
    }
    auto it=modelLabels.find(model);
    return it!=modelLabels.end()?it->second:original;
}
const StandoutRow* standout(uint64_t model,const std::string& setup) {
    if (setup.empty()) return nullptr;
    static const auto byModel = [] {
        std::unordered_multimap<uint64_t, const StandoutRow*> index;
        index.reserve(standouts.size()+extraPresets.size());
        for (const auto& v : extraPresets) index.emplace(v.baseKey, &v);
        for (const auto& v : standouts) index.emplace(v.baseKey, &v);
        return index;
    }();
    // Preserve favorites saved with the former scooter preset typo.
    if (model==0x3CBD42C50F146E14ULL && setup=="preset=0xD46930C2")
        return standout(model,"preset=0xF7F4B8EE");
    auto range = byModel.equal_range(model);
    for (auto it = range.first; it != range.second; ++it)
        if (setup == it->second->setup) return it->second;
    return nullptr;
}
std::string packName(int index) {
    auto s=index>=0 && size_t(index)<std::size(decks)?text(decks[index]):std::string();
    return !s.empty()?s: index==int(std::size(decks))-1?caption(Other):std::to_string(index+1);
}
const PackEntry* pack(uint32_t id) {
    // Keep the menu order in packs; look up a single ID without walking all decks.
    static const auto index = [] {
        std::unordered_map<uint32_t, const PackEntry*> byId;
        byId.reserve(std::size(packs));
        for (const auto& row : packs) byId.emplace(row.id, &row);
        return byId;
    }();
    auto it = index.find(id);
    return it == index.end() ? nullptr : it->second;
}
namespace {
CardCaption parseCaption(uint32_t id) {
    auto name=field(id,Subject);
    auto full=field(id,Name);
    if (name.empty()) return {full,{}};
    // The short in-game label is unqualified on all single editions. The long
    // label adds "Standard" even there, so only read its suffix on variants.
    size_t left=name.rfind("（"), end=name.rfind("）");
    size_t step=3;
    if (left==std::string::npos) {
        left=name.rfind('('); end=name.rfind(')'); step=1;
    }
    bool multi=left!=std::string::npos && end!=std::string::npos && end>left && end+step==name.size();
    std::string title=multi?trimLabel(name.substr(0,left)):name;
    std::string edition=multi?trimLabel(name.substr(left+step,end-left-step)):"";
    const auto* row=lookup(id);
    const bool useFullName=row && missingLocal(row->labels[Subject]);
    if (multi || useFullName) {
        // Pick the rightmost separator, even if the name itself contains a dash.
        size_t pos=std::string::npos, step=0;
        for (const std::string sep:{"：",": "," - "," – ","\xC2\xA0– "," — "}) {
            auto p=full.rfind(sep);
            if (p!=std::string::npos && p && (pos==std::string::npos || p>pos)) {
                pos=p;
                step=sep.size();
            }
        }
        if (pos!=std::string::npos) {
            if (useFullName) title=trimLabel(full.substr(0,pos));
            if (multi) {
                const auto suffix=trimLabel(full.substr(pos+step));
                if (!suffix.empty()) edition=suffix;
                if (edition.size()>2 && edition.front()=='(' && edition.back()==')')
                    edition=trimLabel(edition.substr(1,edition.size()-2));
            }
        }
    }
    return {title,edition};
}
CardCaption makeCaption(uint32_t id) {
    // A few translations spell the same subject differently on one foil.
    // Keep its grade, and use the in-game spelling shared by the other editions.
    auto c=parseCaption(id);
    const auto* row=pack(id);
    if (c.edition.empty() || !row) return c;
    std::map<std::string,int> names;
    for (const auto& other:packs) {
        if (other.deck!=row->deck || other.subject!=row->subject) continue;
        auto name=parseCaption(other.id).title;
        if (!name.empty()) ++names[name];
    }
    int highest=names[c.title];
    for (auto& pair:names) if (pair.second>highest) { highest=pair.second; c.title=pair.first; }
    return c;
}
CardCaption cardCaption(uint32_t id) {
    if (!ready() || !pack(id)) return {};
    auto it = captions.find(id);
    if (it != captions.end()) return it->second;
    return captions.emplace(id, makeCaption(id)).first->second;
}
}
std::string subject(uint32_t id) {return cardCaption(id).title;}
std::string cardLabel(uint32_t id) {
    auto c=cardCaption(id);
    if (c.edition.empty()) return c.title;
    if (language=="zh-CN" || language=="zh-TW" || language=="ja-JP") return c.title+"（"+c.edition+"）";
    return c.title+" ("+c.edition+")";
}
std::string itemTitle(uint32_t key,const std::string& fallback) {
    if (missingLocal(key) && !fallback.empty()) return fallback;
    auto name=text(key);
    return name.empty() ? fallback : name;
}
std::string goodName(uint32_t id,const std::string& fallback) {
    auto row=record(goods,id);
    return row ? itemTitle(row->name,fallback) : fallback;
}
std::string goodInfo(uint32_t id) {
    auto row = record(goods, id);
    if (row && row->description) return text(row->description);
    const auto* book = record(printLabels, id);
    if (!book) return {};
    // A cover may repeat its title. Use the first different heading and
    // the back text, falling back to the front only when the back is blank.
    auto body = raw(book->back);
    if (body.empty()) body = raw(book->front);
    std::string result;
    auto append = [&](const std::string& lines, bool heading) {
        for (size_t start = 0; start < lines.size();) {
            const auto end = lines.find("~n~", start);
            auto line = clean(lines.substr(start, end - start));
            if (!line.empty() && (!heading || line != text(row ? row->name : id))) {
                result = join(result, line);
                if (heading) break;
            }
            if (end == std::string::npos) break;
            start = end + 3;
        }
    };
    append(raw(book->title), true);
    append(body, false);
    return result;
}
// Resolve shared species titles once, after peds.txt has loaded. Keep the
// model-specific name (sex or number) in the list, favorites and picture.
std::string animalTitle(uint64_t id) {
    if (!record(fauna,id)) return {};
    if (animalLabels.empty()) {
        auto byModel=[](uint64_t key) {
            auto a=record(fauna,key);
            if (!a) return std::string{};
            auto local=i18n::name("ped",a->model,"");
            if (!local.empty()) return local;
            if (language!="en-US" && language!="tr-TR") return std::string{};
            auto m=models::find(models::PEDS,key);
            if (!m || m->name!=a->model) return std::string{};
            auto i=m->setup.find("name=");
            if (i==std::string::npos) return std::string{};
            i+=5;
            return m->setup.substr(i,m->setup.find(';',i)-i);
        };
        for (const auto& a:fauna) {
            auto name=text(a.name);
            if (name.empty() || missingLocal(a.name)) {
                auto local=byModel(a.id);
                if (!local.empty()) name=local;
            }
            if (!name.empty()) animalLabels.emplace(a.id,std::move(name));
        }
        distinguish(animalLabels,byModel);
    }
    auto it=animalLabels.find(id);
    return it==animalLabels.end()?std::string{}:it->second;
}
Data animal(uint64_t id) {
    Data out;
    auto a=record(fauna,id);
    if (!a) return out;
    out.kind=Data::Animal;
    out.title=animalTitle(id);
    out.description=text(a->description);
    add(out.tags,i18n::name("category","Animals","Animals"));
    add(out.tags,i18n::name("category",a->category,a->category));
    return out;
}
Data vehicle(const std::string& model,const std::string& category,const std::string& setup,const StandoutRow* v) {
    Data out;
    const auto* b=baseRow(model);
    if (!b || (v && (model!=v->model ||
        (setup!=v->setup && standout(v->baseKey,setup)!=v)))) return out;
    out.kind=Data::Vehicle;
    const auto* kit = !v && !setup.empty() ? kitRow(model,setup) : nullptr;
    const bool taxi = kit && kit->taxi;
    const bool listed = v && v->theme>=0 && size_t(v->theme)<themes.size();
    const bool standard = taxi || (setup.empty() && b->progress);
    add(out.tags,caption(listed ? Standout : standard ? StandardVehicle : setup.empty() ? OtherModels : Special));
    if (listed) add(out.tags,themeName(themes[v->theme]));
    const auto cls = text(taxi ? transportClass : b->category);
    add(out.tags,cls.empty() ? category : cls);
    basePerformance(out,model,v || !setup.empty());
    if (!v && !setup.empty()) {
        out.title=vehicleName(model,setup,{});
        if (kit) out.description=text(kit->description);
        if (taxi && out.description.empty()) out.description=taxiDescription();
        return out;
    }
    const auto baseName=vehicleName(model,{},text(b->label));
    out.title=v?text(v->label):baseName;
    out.line=text(b->progress).empty()?join(text(b->make),baseName):baseName;
    out.maker=text(b->era);
    out.description=text(v?v->description:b->description);
    if (out.title==out.line) out.line.clear();
    return out;
}
Data weapon(uint32_t id,uint32_t base,const std::string& category) {
    Data out;
    auto r=lookup(id);
    if (!r || pack(id)) return out;
    if (base!=weapons::variantPictureBase(id)) return out;
    out.kind=Data::Weapon;
    add(out.tags,caption(base?UniqueGun:StandardGun));
    add(out.tags,category);
    out.title=field(id,Name);
    out.line=field(id,Class);
    if (base) out.line=join(out.line,field(base,Name));
    out.maker=field(id,Maker);
    out.description=description(id);
    if (out.line==out.title) out.line.clear();
    out.fittings=r->fittings;
    add(out.specs,field(id,Caliber));
    add(out.specs,field(id,Fire));
    if (r->stats[4] && !base) {
        auto label=text(0xD69B1071);
        if (missingLocal(0xD69B1071)) label=i18n::tr(label);
        if (!label.empty()) add(out.specs,label+" "+std::to_string(r->stats[4]));
    }
    if (!base && r->stats[0]) {
        constexpr uint32_t keys[]={0xE6802F30,0x11C4AAB3,0xF0F0D04D,0x13838836};
        for (int i=0;i<4;++i) {
            auto label=text(keys[i]);
            if (missingLocal(keys[i])) label=i18n::tr(label);
            if (!label.empty()) out.metrics.emplace_back(label,std::to_string(r->stats[i]));
        }
    }
    return out;
}
Data collectible(uint32_t id) {
    Data out;
    auto p=pack(id);
    auto r=lookup(id);
    if (!p || !r || !ready()) return out;
    out.kind=Data::Card;
    auto caption=cardCaption(id);
    out.title=caption.title;
    out.edition=caption.edition;
    if (decks[p->deck]) out.line=packName(p->deck);
    out.description=description(id);
    cardBack(out,raw(r->labels[Back]),p->deck);
    return out;
}
} // namespace cards

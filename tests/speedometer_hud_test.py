"""Compile the real speedometer with mock vehicle, settings and overlay APIs in a VS developer prompt."""
from pathlib import Path
import subprocess
import tempfile
import sys

root = Path(__file__).resolve().parents[1]
source = (root / "src/speedometer.cpp").read_text(encoding="utf8")
code = r"""
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>
#include <string>
#include <functional>
using namespace std;
namespace util {
map<string,string> db;
wstring dataDir(){return {};}
struct Ini {
    bool load(wstring){return true;}
    void save(wstring,void*){}
    void set(string k,string v){db[k]=v;}
    void seti(string k,int v){set(k,to_string(v));}
    string get(string k,string d){return db.count(k)?db[k]:d;}
    int geti(string k,int d){return stoi(get(k,to_string(d)));}
};
string lower(string s){return s;}
string trim(string s){return s;}
double now(){return 10;}
void notify(string){}
template<class... T> void log(T...){}
template<class... T> string fmt(const char* f,T... args){char buf[256];snprintf(buf,sizeof buf,f,args...);return buf;}
}
namespace engine {
struct Vec3 {};
struct Handle {int id=0;bool valid()const{return id!=0;}bool operator!=(Handle b)const{return b.id!=id;}};
float dist(Vec3,Vec3){return 0;}
namespace world {int id=1; Handle playerVehicle(){return {id};}}
namespace entity {
float raw=10;
int model(Handle){return 0;}
bool exists(Handle){return true;}
float speed(Handle){return raw;}
Vec3 position(Handle){return {};}
}
}
namespace models {
struct Model{};int VEHICLES;
Model* find(int,uint64_t){return nullptr;}
string vehicleName(Model){return "";}
}
namespace i18n {string tr(string s){return s;}}
namespace ui {
map<string,function<void()>> callbacks;
map<string,int*> options;
struct Menu {
    Menu& list(string n,int* p,vector<string> v,string,function<void()> f){
        if(n=="Units")assert((v==vector<string>{"mph","km/h"}));
        if(n=="Style")assert((v==vector<string>{"Classic","Aero Dial","Track Strip"}));
        options[n]=p;callbacks[n]=f;return *this;
    }
    Menu& toggle(string n,bool*,string,function<void()> f){callbacks[n]=f;return *this;}
    Menu& action(string n,string,function<void()> f){callbacks[n]=f;return *this;}
    template<class T> Menu& info(string,string,T){return *this;}
} menu;
int create(string,string){return 1;}
Menu& get(int){return menu;}
bool hide=false,poly=true;
bool hidden(){return hide;}
float aspect=16.f/9;
float winAspect(){return aspect;}
float PX(float a){return a/1920;}
float PY(float a){return a/1080;}
unsigned accent(){return 0;}
unsigned accent2(){return 0;}
float textWidth(string s,float h){return s.size()*h*.61f/aspect;}
vector<string> labels;
FILE* svg=nullptr;
int polygons,rects;
float xmin,xmax,ymin,ymax;
void check(float x,float y){assert(x>=0 && x<=1 && y>=0 && y<=1);}
void rect(float x,float y,float w,float h,unsigned c){
    ++rects;check(x,y);check(x+w,y+h);
    if(svg)fprintf(svg,"<rect x='%f' y='%f' width='%f' height='%f' fill='#%06x'/>",1920*x,1080*y,1920*w,1080*h,c>>8);
}
bool hudPolygon(const float* p,int n,unsigned c){
    if(!poly)return false;
    assert(n>=3 && n<=64);++polygons;
    if(svg)fprintf(svg,"<polygon fill='#%06x' points='",c>>8);
    for(int i=0;i<n;i++){
        check(p[2*i],p[2*i+1]);
        xmin=min(xmin,p[2*i]);xmax=max(xmax,p[2*i]);ymin=min(ymin,p[2*i+1]);ymax=max(ymax,p[2*i+1]);
        if(svg)fprintf(svg,"%f,%f ",1920*p[2*i],1080*p[2*i+1]);
    }
    if(svg)fprintf(svg,"'/>");
    return true;
}
void text(string s,float x,float y,float h,unsigned c,int align){
    check(x,y);labels.push_back(s);
    if(svg)fprintf(svg,"<text x='%f' y='%f' font-size='%f' fill='#%06x' text-anchor='%s'>%s</text>",
        1920*x,1080*y,1080*h,c>>8,align==1?"middle":align?"end":"start",s.c_str());
}
void clear(){xmin=ymin=1;xmax=ymax=0;labels.clear();polygons=rects=0;}
bool has(string s){return count(labels.begin(),labels.end(),s)>0;}
}
""" + source[source.index("namespace speedometer {"):] + r"""
int main(int argc,char** argv){
    using namespace speedometer;
    using namespace ui;
    buildMenu();load();assert(g_style==CLASSIC && !enabled());
    g_on=true;tick(1);draw();assert(!polygons && rects==2 && has("22"));
    util::db["speedo_units"]="m/s";util::db["speedo_pos"]="2";load();
    assert(g_units==KMH && g_place==TOP_RIGHT && enabled());
    for(int expected:{KMH,MPH,KMH}){
        assert(g_units==expected);callbacks.at("Units")();
        assert(util::db["speedo_units"]==kUnitNames[expected]);
        g_units=MPH;load();assert(g_units==expected && g_place==TOP_RIGHT);
        *options.at("Units")=(g_units+1)%UNIT_COUNT;
    }
    util::db.clear();g_units=MPH;g_place=BOTTOM_RIGHT;load();assert(g_units==MPH);
    for(int style:{AERO,TRACK}){
        *options.at("Style")=style;callbacks.at("Style")();
        g_style=CLASSIC;load();assert(g_style==style);
        for(float a:{4.f/3,21.f/9,16.f/9})for(int place=0;place<3;++place)for(int u=0;u<2;++u){
            aspect=a;g_place=place;g_units=u;g_shown=10;g_peak=20;clear();draw();
            assert(abs((xmax-xmin)*aspect-(style==TRACK?.304f*.85f:.232f))<.0001f);
            assert(abs(ymax-ymin-(style==TRACK?.158f*.85f:.232f))<.0001f);
            if(style==TRACK)assert(!has("LIVE SPEED") && labels.size()==6 && rects>=24);
            if(place==BOTTOM_CENTRE)assert(abs(xmin+xmax-1)<.001 && abs(ymax-.940)<.001);
            else assert(abs((1-xmax)*aspect-.030)<.001 && (place==TOP_RIGHT?abs(ymin-.05):abs(ymax-.925))<.001);
            assert(polygons && has(kUnitLabels[u]) && has(u==0?"22":"36"));
            assert(has(u==0?"PEAK 45":"PEAK 72"));
            g_shown=g_peak=499;clear();draw();assert(has(u==0?"1280":"1920"));
        }
        engine::entity::raw=0;tick(500);assert(isfinite(g_shown) && g_shown>=0);
        g_units=KMH;g_place=BOTTOM_CENTRE;g_shown=128/3.6f;g_peak=45;
        if(argc>1){
            svg=fopen((string(argv[1])+(style==AERO?"/Aero.svg":"/Track.svg")).c_str(),"w");assert(svg);
            fprintf(svg,"<svg xmlns='http://www.w3.org/2000/svg' viewBox='770 745 380 295' font-family='Segoe UI' font-weight='bold' dominant-baseline='central'>");
            draw();fprintf(svg,"</svg>");fclose(svg);svg=nullptr;
        }
        callbacks.at("Reset Peak Speed")();assert(g_peak==0);
        hide=true;clear();draw();assert(!polygons && labels.empty());hide=false;
        poly=false;clear();draw();assert(rects==2);poly=true;
        engine::world::id=0;tick(2);clear();draw();assert(labels.empty() && !polygons);
        engine::world::id=style+1;engine::entity::raw=0;tick(3);assert(g_peak==0 && g_shown==0);
        engine::entity::raw=50;tick(4);assert(g_peak>40 && g_peak==g_shown);
    }
    util::db["speedo_style"]="111";load();assert(g_style==CLASSIC);
}
"""
with tempfile.TemporaryDirectory() as folder:
    Path(folder, "hud.cpp").write_text(code, encoding="utf8")
    subprocess.run(["cl", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/D_CRT_SECURE_NO_WARNINGS", "hud.cpp"], cwd=folder, check=True)
    subprocess.run([str(Path(folder, "hud.exe")), *sys.argv[1:]], check=True)
print("Speedometer rendering, units, scale, positions, visibility, settings and peak passed")

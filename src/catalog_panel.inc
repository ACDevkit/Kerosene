// Included beside drawPictureCard. All dimensions use the same card scale, including type and HUD glyphs.
void catalogPanel(const Card& card, float x,float top,float w,float space) {
    const auto& d=card.detail;
    const bool portrait=d.kind==cards::Data::Card;
    const bool gun=d.kind==cards::Data::Weapon;
    const bool car=d.kind==cards::Data::Vehicle;
    const bool image=card.tex>=0;
    const auto ax=accent(), bx=accent2();
    const float scale=w*g_winW/(portrait?310.f:356.f);
    auto X=[scale](float px){return PX(px*scale);};
    auto Y=[scale](float px){return PY(px*scale);};
    const float faceH=image ? w*g_winW/g_winH/(portrait?5.f/7.f:2.f) : 0.f;
    const float l=x+X(13), inner=w-X(26), r=l+inner;
    float y=top+faceH;
    if (space<faceH || inner<=0) return;
    // Use the KR row font for every string, including years and both HUD scores.
    TextScope scope(S(PRow));
    bool scopeDrawn=false;
    auto put=[&](const std::string& value,float px,float cy,float width,float size,uint32_t col,int align=0) {
        if (value.empty() || width<=0) return;
        float height=Y(size);
        float measured=estW(value,height);
        // Font hinting rounds in pixels. Re-measure after shrinking.
        for (int pass=0; pass<3 && measured>width; ++pass) {
            height*=width/measured;
            measured=estW(value,height);
        }
        text(value,px,cy,height,col,align);
    };
    auto tags=[&](float ty) {
        float total=0;
        for (auto& tag:d.tags) total+=estW(tag,Y(12))+X(20);
        float ratio=total>inner?inner/total:1.f;
        float left=l;
        for (size_t i=0;i<d.tags.size();++i) {
            float width=(estW(d.tags[i],Y(12))+X(15))*ratio;
            if (!i) hgrad(left,ty,width,Y(19),ax,bx);
            else {
                rect(left,ty,width,Y(19),WithA(th::Panel,218));
                rect(left,ty,X(2),Y(19),bx);
            }
            put(d.tags[i],left+width*.5f,ty+Y(9.5f),width-X(8)*ratio,12*ratio,i?th::Text:0xffffffff,1);
            left+=width+X(5)*ratio;
        }
    };
    const Style& frame=S(PMenu);
    if (image) {
        drawShadow(frame,x,top,w,faceH);
        bool mask=frame.rounded() && haveMask();
        if (mask) {
            const MaskGrid& m=maskGrid(pixelBox(x,top,w,faceH,frame.radius),nullptr);
            g_sh.maskOn(m.grid.data(),m.gw,m.gh);
        }
        if ((gun || d.kind==cards::Data::Good) && card.iconAspect>0 && (card.iconAspect<1.9f || card.iconAspect>2.1f)) {
            vgrad(x,top,w,faceH,th::TitleBar,th::Panel);
            const float ih=std::min({faceH*.60f,w*.90f*g_winW/g_winH/card.iconAspect,
                d.kind==cards::Data::Good && card.iconAspect==1.f ? PY(64.f) : faceH}), iw=ih*g_winH/g_winW*card.iconAspect;
            drawImage(card.tex,x+(w-iw)*.5f,top+faceH*.48f-ih*.5f,iw,ih,g_alpha);
        } else drawImage(card.tex,x,top,w,faceH,g_alpha);
        if (!portrait) {
            vgrad(x,y-faceH*.46f,w,faceH*.46f,0x06040C00,0x06040CE8);
            tags(top+Y(11));
            float edge=r;
            if (gun && d.fittings) {
                static int icons[6]={-2,-2,-2,-2,-2,-2};
                static const char* const parts[]={"sight","muzzle","mag","grip","stock","accessory"};
                for (int i=5;i>=0;--i) if (d.fittings&(1<<i)) {
                    if (icons[i]==-2) icons[i]=loadTexture(std::string("cache/catalog/blip_weapon_mod_")+parts[i]+"_on.png");
                    if (icons[i]<0) continue;
                    edge-=X(21);
                    drawImage(icons[i],SnapX(edge),SnapY(y-Y(34)),X(21),Y(21),g_alpha);
                    edge-=X(4);
                }
            }
            if (car && d.road && d.offroad) {
                static const int icons[]={loadTexture("cache/catalog/blip_activity_racing_class_offroad.png"),
                                          loadTexture("cache/catalog/blip_activity_racing_class_street.png")};
                if (icons[0]>=0 && icons[1]>=0) {
                    for (int i=1;i>=0;--i) {
                        edge-=X(18);
                        drawImage(icons[i],SnapX(edge),SnapY(y-Y(29)),X(18),Y(18),g_alpha);
                        edge-=X(3);
                        auto value=std::to_string(i?d.road:d.offroad);
                        auto width=estW(value,Y(15));
                        put(value,edge,y-Y(20),width,15,0xFFFFFFFF,2);
                        edge-=width+X(8);
                    }
                    if (!d.ratingScope.empty()) {
                        const float size=std::max(8.f,8.f/(g_winH*Y(1)));
                        const float width=estW(d.ratingScope,Y(size));
                        if (edge-width-X(15)>l+estW(card.title,Y(22))) {
                            rect(edge,y-Y(25),X(1),Y(10),0xFFFFFF50);
                            edge-=X(6);
                            put(d.ratingScope,edge,y-Y(20),width,size,0xffffffbd,2);
                            edge-=width+X(7);
                        } else {
                            // A long title or locale uses a second line over the two scores.
                            edge=std::min(edge,r-width-X(3));
                            put(d.ratingScope,r,y-Y(38),r-edge,size,0xffffffcf,2);
                        }
                        scopeDrawn=true;
                    }
                }
            }
            float limit=edge-l-X(4);
            if (estW(card.title,Y(15))>limit) {
                // Allow long localized vehicle names to fit beside both ratings.
                float size=16.f;
                auto name=wrap(card.title,limit,Y(size),car ? 3 : 2);
                while (name.size()>2 && size>12.f) {
                    size-=1.f;
                    name=wrap(card.title,limit,Y(size),size>12.f ? 3 : 2);
                }
                for (size_t i=0;i<name.size();++i)
                    put(name[i],l,y-Y(float(17+(name.size()-1-i)*19)),limit,size,0xFFFFFFFF);
            } else put(card.title,l,y-Y(24),limit,24,0xFFFFFFFF);
            hgrad(x,top,w,Y(2),ax,bx);
        }
        if (mask) g_sh.maskOff();
        drawFrameBorder(frame,x,top,w,y,faceH);
    }
    const bool title=portrait || !image;
    const bool line=!d.line.empty() || !d.maker.empty();
    const bool role=!d.role.empty(), specs=!d.specs.empty(), stats=!d.metrics.empty();
    float maker=d.maker.empty()?0:std::min(inner*.36f,estW(d.maker,Y(14))+X(10));
    const bool stackMaker=maker>0 && estW(d.maker,Y(11))>maker-X(6);
    if (stackMaker) maker=0;
    bool tallLine=line && estW(d.line,Y(12))>inner-maker;
    // Reserve the actual number of lines, including long compound names.
    const auto modelLines=tallLine ? wrap(d.line,inner-maker,Y(13),6) : std::vector<std::string>{};
    const int lineHeight=(tallLine?int(modelLines.size())*19+5:25)+(stackMaker?18:0);
    bool tallStats=false;
    if (portrait || gun) for (const auto& pair:d.metrics) {
        float avail=(inner-X(18))*.5f-X(6)-estW(pair.second,Y(15));
        if (estW(pair.first,Y(11))>avail) tallStats=true;
    }
    const float labels=title && !d.tags.empty()?Y(26):0;
    const float head=labels+(title?Y(30):0)+(line?Y(float(lineHeight)):0)+(role?Y(20):0);
    const bool scopeBelow=car && !scopeDrawn && !d.ratingScope.empty();
    const float footer=(scopeBelow?Y(16):0)+(specs?Y(30):0)+(stats?Y(car?d.metrics.size()*21.f:tallStats?(gun?130:98):gun?64:58):0);
    if (!title && !line && !role && d.description.empty() && !specs && !stats) return;
    const float room=space-faceH;
    float gap=head>0 && (!d.description.empty() || footer>0)?Y(18):0;
    const float fixed=Y(18)+head+gap+footer+(!d.description.empty() && footer>0?Y(9):0);
    if (fixed>room) return;
    float size=portrait?14.f:14.5f;
    std::vector<std::string> lines;
    if (!d.description.empty()) {
        do {
            lines=wrap(d.description,inner,Y(size),64);
            if (lines.size()*Y(size*1.4f)<=room-fixed || size<=12) break;
            size-=.5f;
        } while (true);
        auto maxLines=size_t(std::max(0.f,(room-fixed)/Y(size*1.4f)));
        if (!maxLines) lines.clear();
        else if (lines.size()>maxLines) lines=wrap(d.description,inner,Y(size),maxLines);
    }
    float height=fixed+lines.size()*Y(size*1.4f);
    vgrad(x,y,w,height,th::TitleBar,th::Panel);
    hgrad(x,y,w,Y(2),ax,bx);
    y+=Y(9);
    if (labels>0) { tags(y); y+=labels; }
    if (title) {
        float badge=d.edition.empty()?0:std::min(inner*.38f,estW(d.edition,Y(12))+X(16));
        put(card.title,l,y+Y(15),inner-badge-X(6),21,th::TextSel);
        if (badge>0) {
            hgrad(r-badge,y+Y(5),badge,Y(20),ax,bx);
            put(d.edition,r-badge*.5f,y+Y(15),badge-X(8),12,0xffffffff,1);
        }
        y+=Y(30);
    }
    if (line) {
        if (tallLine) {
            for (size_t i=0;i<modelLines.size();++i)
                put(modelLines[i],l,y+Y(float(11+19*i)),inner-maker,13,th::TextSel);
        } else put(d.line,l,y+Y(12.5f),inner-maker,float(portrait?15:18),portrait?th::Text:th::TextSel);
        if (maker>0) put(d.maker,r,y+Y(12.5f),maker-X(6),14,th::TextDim,2);
        if (stackMaker) put(d.maker,l,y+Y(float(lineHeight-9)),inner,13,th::TextDim);
        y+=Y(float(lineHeight));
    }
    if (role) { put(d.role,l,y+Y(10),inner,13,th::TextDim); y+=Y(20); }
    if (gap>0) {
        hgrad(x+w*.10f,y+gap*.5f-Y(1.5f),w*.8f,Y(3),ax,bx);
        y+=gap;
    }
    for (const auto& s:lines) {
        put(s,l,y+Y(size*.7f),inner,size,th::Text);
        y+=Y(size*1.4f);
    }
    if (!lines.empty() && footer>0) y+=Y(9);
    if (specs) {
        float cell=inner/d.specs.size();
        for (size_t i=0;i<d.specs.size();++i)
            put(d.specs[i],l+cell*(float(i)+.5f),y+Y(14),cell-X(6),13,th::TextSel,1);
        y+=Y(30);
    }
    if (stats && car) {
        if (scopeBelow) {
            put(d.ratingScope,r,y+Y(7),inner,10,th::TextDim,2);
            y+=Y(16);
        }
        float legend=X(88);
        for (auto& pair:d.metrics) legend=std::max(legend,estW(pair.first,Y(12)));
        legend=std::min(legend,inner*.54f);
        float left=l+legend+X(9), bar=r-left-X(38);
        for (const auto& pair:d.metrics) {
            put(pair.first,l,y+Y(10),legend,12,th::TextDim);
            put(pair.second,r,y+Y(10),X(35),14,th::TextSel,2);
            float ratio=std::clamp(float(atof(pair.second.c_str()))*.1f,0.f,1.f);
            rect(left,y+Y(8),bar,Y(5),th::Track);
            if (ratio>0) hgrad(left,y+Y(8),bar*ratio,Y(5),ax,bx);
            for (int j=1;j<5;++j) rect(left+bar*j/5,y+Y(8),X(1),Y(5),th::Panel);
            y+=Y(21);
        }
    } else if (stats) {
        float cell=(inner-X(18))*.5f;
        for (size_t i=0;i<d.metrics.size() && i<4;++i) {
            float left=l+(cell+X(18))*(i%2);
            float cy=y+Y(float((gun?10:14)+(gun?32:29)*(i/2)));
            const auto& pair=d.metrics[i];
            if (tallStats) {
                float rowCenter=y+Y(float(12+i*(gun?32:24)));
                float number=std::min(inner*.36f,estW(pair.second,Y(15)));
                put(pair.first,l,rowCenter,inner-number-X(8),12,th::TextDim);
                put(pair.second,r,rowCenter,number,15,th::TextSel,2);
                if (gun) {
                    const auto fraction=std::clamp(float(atoi(pair.second.c_str()))*.01f,0.f,1.f);
                    rect(l,rowCenter+Y(11),inner,Y(4),th::Track);
                    if (fraction>0) hgrad(l,rowCenter+Y(11),inner*fraction,Y(4),ax,bx);
                }
                continue;
            }
            float number=std::min(cell*.52f,estW(pair.second,Y(15)));
            put(pair.first,left,cy,cell-number-X(6),12,th::TextDim);
            put(pair.second,left+cell,cy,number,15,th::TextSel,2);
            if (gun) {
                float fraction=std::clamp(float(atoi(pair.second.c_str()))*.01f,0.f,1.f);
                rect(left,cy+Y(11),cell,Y(4),th::Track);
                if (fraction>0) hgrad(left,cy+Y(11),cell*fraction,Y(4),ax,bx);
                for (int j=1;j<5;++j) rect(left+cell*j/5,cy+Y(11),X(1),Y(4),th::Panel);
            }
        }
    }
}

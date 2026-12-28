#include "panel.hpp"
#include <stdio.h>
#include <string.h>
namespace fez {
namespace {
using S=Screen;
using L=Label;
constexpr unsigned White=0xffffff,Dim=0x868686;
#include "logos.inc"

void border(Canvas& c,int x,int y,int w,int h,unsigned color=White) {
    c.rect(x,y,w,1,color);
    c.rect(x,y+h-1,w,1,color);
    c.rect(x,y+1,1,h-2,color);
    c.rect(x+w-1,y+1,1,h-2,color);
}
void append(char16_t* dst,const char16_t* s) {
    unsigned n=0;
    while (dst[n] && n<157) ++n;
    while (*s && n<158) dst[n++]=*s++;
    dst[n]=0;
}
void number(char16_t* dst,unsigned n,unsigned pad=1) {
    char tmp[16];
    snprintf(tmp,sizeof(tmp),"%0*u",int(pad),n);
    char16_t str[16]{};
    for (unsigned i=0;tmp[i];++i) str[i]=tmp[i];
    append(dst,str);
}
L screenTitle(S s) {
    switch (s) {
        case S::Main: return L::MainMenu;
        case S::Pause: return L::PauseMenuTitle;
        case S::Options: return L::HelpOptions;
        case S::Audio: return L::AudioSettings;
        case S::Settings: return L::GameSettings;
        case S::Slots: return L::SaveSlotTitle;
        case S::Controls: return L::Controls;
        case S::Management: return L::SaveManagementTitle;
        case S::CopyFrom: return L::SaveCopySourceTitle;
        case S::CopyTo: return L::SaveCopyDestTitle;
        case S::Clear: case S::ConfirmClear: return L::SaveClearTitle;
        case S::ConfirmCopy: return L::SaveCopyTitle;
        case S::ConfirmNew: return L::StartNewGame;
        case S::ConfirmExit: return L::ExitConfirmationTitle;
        case S::ConfirmReturn: return L::BackToMainMenuTitle;
        case S::Corrupt: return L::CorruptedFileTitle;
        case S::Change: return L::SaveChangeSlot;
        default: return L::None;
    }
}
L notice(S s) {
    switch (s) {
        case S::ConfirmExit: return L::ReturnToArcadeTextLine;
        case S::ConfirmReturn: return L::BackToMainMenuTextLine;
        case S::ConfirmNew: return L::StartNewGameTextLine;
        case S::ConfirmCopy: return L::SaveCopyWarning;
        case S::ConfirmClear: return L::SaveClearWarning;
        case S::Change: return L::SaveChangeWarning;
        case S::Corrupt: return L::CorruptedFile;
        default: return L::None;
    }
}

void controls(Canvas& c) {
    struct Row { const char16_t* key; L action; };
    static const Row rows[]={
        {u"\ue008",L::ControlsMove},{u"\ue009",L::ControlsLook},
        {u"\ue000",L::ControlsJump},{u"\ue002",L::ControlsAction},
        {u"\ue001",L::ControlsTalk},{u"\ue003",L::ControlsInventory},
        {u"L",L::ControlsRotateLeft},{u"R",L::ControlsRotateRight},
        {u"SELECT",L::Map_Title},{u"START",L::ControlsPause},
        {u"ZR",L::ControlsClampLook}
    };
    for (int i=0;i<11;++i) {
        int y=57+i/2*25;
        auto& row=rows[i];
        const auto* label=c.font.text(row.action);
        // Preserve the gutter after long left-hand labels. Move only a
        // right-hand row that would otherwise extend past the frame.
        int width=c.width(label)+c.width(row.key)+6;
        int right=231+width>380 ? 380-width : 231;
        int x=i==10 ? 200-width/2 : (i&1) ? right : 20;
        c.label(x,y,row.key,White);
        c.label(x+c.width(row.key)+6,y,label,White);
    }
}

void saveRow(Canvas& c,const Store& store,unsigned index,int y) {
    auto& save=store.slots[index];
    char16_t s[160]{};
    const auto* prefix=c.font.text(L::SaveSlotPrefix);
    if (c.width(prefix)<100) append(s,prefix);
    else append(s,u"#");
    append(s,u" ");
    number(s,index+1);
    c.label(31,y,s,White);
    if (store.corrupt[index]) {
        c.centered(245,y,c.font.text(L::CorruptedFileTitle),White);
    } else if (save.used()) {
        // The Russian slot label reaches x=126 for the wider digits.
        // Reserve the same two icon / count columns in every row.
        constexpr int gold=130,anti=gold+55;
        char16_t buf[160]{};
        number(buf,save.bits/8,2);
        c.image(Art::Cube,gold,y-9,28,28);
        c.label(gold+27,y,buf,White);
        buf[0]=0;
        number(buf,save.anti,2);
        c.image(Art::Anti,anti,y-9,28,28);
        c.label(anti+27,y,buf,White);
        buf[0]=0;
        unsigned sec=unsigned(save.seconds);
        number(buf,sec/3600,2); append(buf,u":");
        number(buf,(sec/60)%60,2); append(buf,u":");
        number(buf,sec%60,2);
        c.label(366-c.width(buf),y,buf,White);
    } else c.label(156,y,c.font.text(L::NewSlot),Dim);
}
} // namespace

void Panel::emblem(uint32_t* tiled,const Flow& f) const {
    Canvas c{*this,tiled};
    c.clear();
    if (f.screen==S::Polytron) polytron(c,f.time);
    if (f.screen==S::Trixel) trixel(c,f.time);
}

void Panel::splash(uint32_t* tiled,const Flow& f) const {
    Canvas c{*this,tiled};
    c.clear();
    switch (f.screen) {
        case S::Polytron: splashImage(c,Art::Polytron,170); break;
        case S::Trapdoor: splashImage(c,Art::Trapdoor,66); break;
        case S::Trixel: splashImage(c,Art::Trixel,17); break;
        case S::SaveNotice:
            c.centered(200,114,text(L::SaveIndicator),0,1,22);
            break;
        case S::Fez:
        case S::Stars: {
            // Original anchor is 150 source pixels right of centre.
            // Keep the longer Cyrillic prompt clear of the projected F.
            auto prompt=text(L::SplashStart);
            int x=138+c.width(prompt)/2;
            c.centered(x<250 ? 250 : x,192,prompt,0);
            break;
        }
        default: break;
    }
}

static float selectorStep(float t) {
    t=bounded(t);
    if (t<.5f) return .5f-.5f*cosf(float(M_PI)*t);
    t=2*(1-t);
    return 1-.5f*t*t*t;
}

const char16_t* Panel::setting(Setting key) const {
    // Older single-language imports predate the language bank.
    if (language<LanguageCount) return settings[unsigned(key)];
    constexpr const char16_t* en[]={u"",u"WORLD SCALE",u"ORIGINAL",u"ORIG.",u"IN FRONT OF SCREEN",
                                    u"BEHIND SCREEN",u"TEXT SIZE",u"ANAGLYPH  ON",u"ANAGLYPH  OFF"};
    constexpr const char16_t* ru[]={u"",u"МАСШТАБ МИРА",u"ОРИГИНАЛЬНЫЙ",u"ОРИГ.",u"ПЕРЕД ЭКРАНОМ",
                                    u"ЗА ЭКРАНОМ",u"РАЗМЕР ТЕКСТА",u"АНАГЛИФ  ВКЛ",u"АНАГЛИФ  ВЫКЛ"};
    char16_t first=text(Label::GameSettings)[0];
    return (first>=0x400 && first<0x500 ? ru : en)[unsigned(key)];
}

void Panel::menu(uint32_t* tiled,const Game& g,MenuBox* selector) const {
    if (selector) *selector={};
    auto& f=g.flow;
    S s=f.screen;
    Canvas c{*this,tiled};
    c.clear();
    auto highlight=[&](int x,int y,int w,int h) {
        if (selector) *selector={float(x),float(y),float(w),float(h)};
        else border(c,x,y,w,h);
    };
    if (f.paused && s!=S::Credits) {
        c.image(Art::Stars,0,0,400,240);
        if (f.openingPause() && f.time<.75f) {
            // MenuBase grows the side strokes first. The horizontal
            // halves then travel inward until they meet in the middle.
            float t=selectorStep(f.time/.75f);
            int height=int(roundf(85*bounded(2*t)));
            int width=int(roundf(190*bounded(2*t-1)));
            for (int x=10;x<=389;x+=379) {
                c.rect(x,125-height,1,height*2+1,White);
                for (int y=40;y<=210;y+=170)
                    c.rect(x==10 ? x : x+1-width,y,width,1,White);
            }
            return;
        }
    }
    if (s==S::Credits) {
        int y=240-int(f.time*31);
        if (y<240 && y>-128) c.image(Art::FEZ,136,y,128,128);
        y+=142;
        for (unsigned i=0;i<creditCount;++i) {
            const auto& q=credits[i];
            if (q.heading) y+=19;
            if (y>240) break;
            if (y>-14) c.centered(200,y,q.line,q.heading ? 0xbfbfbf : White);
            y+=q.heading ? 24 : 18;
        }
        // The FEZ texture is a black wordmark. Invert it for the credits.
        for (int j=0;j<240;++j) for (int i=136;i<264;++i) {
            auto& p=tiled[Canvas::offset(i,j)];
            if (p && (p>>8)<0x808080) p=0xffffffff;
        }
        return;
    }
    const auto* title=text(screenTitle(s));
    bool split=false;
    for (auto* p=title;*p;++p) if (*p=='\n') split=true;
    int scale=c.width(title)<=180 && !split ? 2 : 1;
    int titleY=split ? 6 : 17;
    if (scale==2) {
        // Accents and CJK punctuation can reach above the Latin cap line.
        int top=0,bottom=10;
        for (auto* p=title;*p;++p) if (const auto* ch=find(*p)) {
            if (*p==u' ' || !ch->height) continue;
            int y=ch->top-8;
            if (y<top) top=y;
            if (y+ch->height>bottom) bottom=y+ch->height;
        }
        if (bottom-top>18) scale=1;
        else titleY=20-top-bottom;
    }
    c.centered(200,titleY,title,White,scale);
    border(c,10,40,380,171);
    auto* back=text(s==S::Audio || s==S::Settings ? L::MenuSaveWithGlyph : L::MenuBackWithGlyph);
    c.label(387-c.width(back),220,back,White);
    if (f.writeError) c.label(12,220,u"SD !",0xff8c78);
    if (s==S::Controls) { controls(c); return; }
    if (notice(s)!=L::None) {
        c.centered(200,s==S::Corrupt ? 56 : 84,text(notice(s)));
        if (s!=S::Corrupt) {
            L yes=s==S::ConfirmNew ? L::StartNewGameWithGlyph :
                  s==S::ConfirmReturn ? L::BackToMenuWithGlyph :
                  s==S::ConfirmExit ? L::ExitChoiceYes : L::MenuApplyWithGlyph;
            c.centered(200,174,text(yes));
        }
    }
    constexpr L main[]={L::ContinueGame,L::StartNewGame,L::HelpOptions,L::Credits,L::ExitConfirmationTitle};
    constexpr L pause[]={L::ResumeGame,L::HelpOptions,L::Credits,L::BackToMainMenuTitle};
    constexpr L options[]={L::Controls,L::GameSettings,L::AudioSettings,L::SaveManagementTitle};
    constexpr L saves[]={L::SaveChangeSlot,L::SaveCopyTitle,L::SaveClearTitle};
    for (unsigned i=0;i<f.rows();++i) {
        bool selected=i==f.choice;
        auto color=f.enabled(i)?White:Dim;
        int y=120+(int(i*2)-int(f.rows())+1)*15;
        if (s==S::Slots || s==S::CopyFrom || s==S::CopyTo || s==S::Clear) {
            y=76+i*44;
            if (selected) highlight(20,y-12,360,35);
            saveRow(c,f.store,i,y);
            continue;
        }
        char16_t buf[160]{};
        const char16_t* label=nullptr;
        if (s==S::Main) label=text(f.plus() && i==2 ? L::StartNewGamePlus : main[i-unsigned(f.plus() && i>2)]);
        if (s==S::Pause) label=text(pause[i]);
        if (s==S::Options) label=text(options[i]);
        if (s==S::Management) label=text(saves[i]);
        if (s==S::Settings) {
            const bool redCyan=f.stereoUnlocked && f.store.anaglyph;
            const bool seven=f.rows()==7;
            constexpr int rows[]={49,73,121,145,169,193};
            constexpr int full[]={50,71,111,131,151,171,191};
            y=seven ? full[i] : rows[i]+(f.rows()==5 ? 12 : 0);
            bool comma=language<LanguageCount ? language>=1 && language<=6 :
                       title[0]>=0x400 && title[0]<0x500;
            if (!i) label=text(f.store.stereo && !redCyan ? L::Stereo3DOn : L::Stereo3DOff);
            else if (f.languageRow(i)) label=setting(Setting::Language);
            else if (i==2 || i==3) {
                append(buf,setting(i==2 ? Setting::Front : Setting::Back));
                append(buf,u"  ");
                number(buf,10*(i==2 ? f.store.frontDepth : f.store.backDepth));
                append(buf,u"%");
                label=buf;
            } else if (i==4) {
                append(buf,setting(Setting::Text));
                append(buf,u"  ");
                append(buf,f.store.largeText ? (comma ? u"1,4" : u"1.4") : u"1");
                append(buf,find(u'×') ? u"×" : u"x");
                label=buf;
            } else if (i==5) {
                label=setting(redCyan ? Setting::RedOn : Setting::RedOff);
            } else {
                unsigned value=f.store.worldScale;
                append(buf,setting(Setting::Scale));
                append(buf,u" ");
                const bool original=value==Store::OriginalScale;
                if (original) append(buf,setting(Setting::Original));
                else {
                    append(buf,u" ");
                    number(buf,value/4);
                    if (value%4) {
                        append(buf,comma ? u"," : u".");
                        number(buf,value%4==2 ? 5 : 25*(value%4));
                    }
                    append(buf,find(u'×') ? u"×" : u"x");
                }
                label=buf;
                constexpr int start=115,step=36;
                constexpr int end=start+(Store::MaxScale-Store::OriginalScale)*step;
                const int mark=start+int(value-Store::OriginalScale)*step;
                const int track=y+(seven ? 25 : 30);
                c.centered(start-40,track-5,setting(Setting::ShortOriginal),original ? White : Dim);
                c.centered(end+27,track-5,u"2x",Dim);
                c.rect(start,track,end-start,2,Dim);
                c.rect(start,track,mark-start,2,White);
                for (int tick=start;tick<=end;tick+=step)
                    c.rect(tick-1,track-2,2,6,tick<=mark ? White : Dim);
                c.rect(start-1,track-8,3,18,0xffcf43);
                c.rect(mark-5,track-4,10,10,0);
                border(c,mark-5,track-4,10,10,White);
                c.rect(mark-2,track-1,4,4,White);
            }
        }
        if (s==S::Audio) {
            const auto* raw=text(i?L::MusicVolume:L::SoundVolume);
            for (unsigned j=0;raw[j] && raw[j]!='{' && j<112;++j) buf[j]=raw[j];
            number(buf,unsigned(i?f.store.music:f.store.sound)*10);
            append(buf,u"%");
            label=buf;
        }
        if (s==S::Corrupt) {
            label=text(i ? L::CorruptedFileNo : L::CorruptedFileYes);
            y=138+i*31;
        }
        if (!label) continue;
        int w=c.width(label);
        if (selected) {
            bool compact=s==S::Settings && f.rows()==7;
            int height=compact ? 20 : 24;
            for (auto* p=label;*p;++p) if (*p=='\n') {
                height+=18;
                int b=c.width(p+1);
                if (b>w) w=b;
            }
            if (f.openingPause()) {
                float t=selectorStep((f.time-.75f)*2.5f);
                auto blend=[&](int a,int b){ return int(roundf(a+(b-a)*t)); };
                border(c,blend(10,200-w/2-9),blend(40,y-7),blend(380,w+18),blend(171,height));
            } else highlight(200-w/2-9,y-(compact ? 6 : 7),w+18,height);
            if (s==S::Audio || s==S::Settings) {
                bool depth=s==S::Settings && (i==2 || i==3);
                unsigned value=i==2 ? f.store.frontDepth : f.store.backDepth;
                if (depth ? value>0 : s!=S::Settings || i!=1 || f.store.worldScale>Store::OriginalScale)
                    c.label(200-w/2-28,y,u"<",White);
                if (depth ? value<Store::MaxDepth : s!=S::Settings || i!=1 || f.store.worldScale<Store::MaxScale)
                    c.label(200+w/2+15,y,u">",White);
            }
        }
        c.centered(200,y,label,color);
    }
}


void Panel::inventory(uint32_t* tiled,const Game& g) const {
    Canvas c{*this,tiled};
    c.clear();
    if (g.overlay!=Overlay::Inventory) return;
    unsigned f=g.nav.face;
    if (g.nav.time<.75f || fabsf(g.nav.angle-g.nav.target)>.015f) return;
    if (!f) {
        char16_t key[160]{};
        number(key,g.inventory.keys);
        c.image(Art::TinyKey,190,60,12,12);
        c.centered(206,63,key);
    }
    if (!f || (f==3 && g.inventory.anti)) {
        char16_t total[160]{};
        number(total,f ? g.inventory.anti : g.inventory.bits/8);
        c.centered(200,115,total);
    }
}

#include "lower.inc"
} // namespace fez

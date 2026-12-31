#pragma once
#include "gfx.h"

#define PER_PAGE 6
enum { FILTER_ALL,FILTER_LIGHTS,FILTER_SWITCHES,FILTER_SCENES };
static const char *filterNames[]={"ALL","LIGHTS","SWITCHES","SCENES"};
enum { CONN_SETUP,CONN_CONNECTING,CONN_ONLINE,CONN_ERROR };
typedef struct {
    EntityList list;
    int connection;
    char message[192];
    bool messageError;
    bool busy;
    char pending[128];
    uint64_t updated;
} View;

static Config cfg;
static View view;
static int filter=0,page=0,selected=0;
static bool wifi=false;
static int wifiBars=0,pressed=-1;
static int battery=-1;

enum {
 A_NONE=-1,
 A_TILE=0,
 A_PREV=10,A_NEXT,A_REFRESH,A_EDIT,A_EXIT,
 A_FILTER=20
};
typedef struct {int x,y,w,h;} Box;
static bool inside(Box b,int x,int y){return x>=b.x&&y>=b.y&&x<b.x+b.w&&y<b.y+b.h;}
static Box tileBox(int i){return (Box){6+(i%2)*157,32+(i/2)*54,151,50};}
static Box filterBox(int i){return (Box){6+i*78,4,74,23};}
static const Box prevBox={6,193,76,20},nextBox={238,193,76,20};
static Box footerBox(int i){
    static const Box b[]={{6,217,110,21},{121,217,98,21},{224,217,90,21}};
    return b[i];
}
static bool needsSetup(void){return !hasToken(&cfg)&& (cfg.valid||!cfg.exists||!cfg.token[0]);}

static int filtered(int *idx){
    int n=0;
    for(int i=0;i<view.list.count;i++){
        Entity *e=&view.list.items[i];
        if(filter==FILTER_ALL||e->domain==filter-1)idx[n++]=i;
    }
    return n;
}
static int indices[2048];
static int visibleCount(void){return filtered(indices);}
static int pageCount(int n){return n?(n+PER_PAGE-1)/PER_PAGE:1;}
static void clampPage(void){
    int n=visibleCount(),pc=pageCount(n);
    page=clampi(page,0,pc-1);
    if(selected>=n-page*PER_PAGE)selected=0;
    if(selected<0)selected=0;
}
static Entity *tileEntity(int i){
    int n=visibleCount(),k=page*PER_PAGE+i;
    if(i<0||i>=PER_PAGE||k<0||k>=n)return NULL;
    return &view.list.items[indices[k]];
}

static void circle(Canvas *c,int cx,int cy,int r,Color col){
    for(int y=-r-1;y<=r+1;y++)for(int x=-r-1;x<=r+1;x++){
        float d=sqrtf((float)(x*x+y*y));
        float a=clampf((float)r-d+.5f,0,1);
        if(a>0)blend(c,cx+x,cy+y,col,(int)(a*255));
    }
}
static void stroke(Canvas *c,float x0,float y0,float x1,float y1,float width,Color col){
    int minx=(int)floorf(fminf(x0,x1)-width-1),maxx=(int)ceilf(fmaxf(x0,x1)+width+1);
    int miny=(int)floorf(fminf(y0,y1)-width-1),maxy=(int)ceilf(fmaxf(y0,y1)+width+1);
    float dx=x1-x0,dy=y1-y0,ll=dx*dx+dy*dy;
    for(int y=miny;y<=maxy;y++)for(int x=minx;x<=maxx;x++){
        float t=ll>0?clampf(((x-x0)*dx+(y-y0)*dy)/ll,0,1):0;
        float px=x0+t*dx-x,py=y0+t*dy-y;
        float a=clampf(width*.5f-sqrtf(px*px+py*py)+.5f,0,1);
        if(a>0)blend(c,x,y,col,(int)(a*255));
    }
}
static void panel(Canvas *c,Box b,int r,Color fill,Color border){
    roundrect(c,b.x,b.y,b.w,b.h,r,border);
    roundrect(c,b.x+1,b.y+1,b.w-2,b.h-2,r>0?r-1:0,fill);
}
static void fit(char *out,size_t cap,int f,const char *s,int maxw){
    copystr(out,cap,s);
    if(textw(f,out)<=maxw)return;
    size_t n=strlen(out);
    while(n>0){
        n--;
        if(n+4>cap)continue;
        memcpy(out+n,"...",4);
        if(textw(f,out)<=maxw)return;
    }
    if(cap)out[0]=0;
}
static void label(Canvas *c,int f,int x,int y,int w,Color col,const char *s){
    char b[256];fit(b,sizeof b,f,s,w);text(c,f,x,y,col,b);
}
static void logo(Canvas *c,int x,int y,int s){
    roundrect(c,x,y,s,s,s/4,HA);
    float k=(float)s/28.0f;
    Color w=0xFFFFFF;
    stroke(c,x+5*k,y+13*k,x+14*k,y+5*k,2.2f*k,w);
    stroke(c,x+14*k,y+5*k,x+23*k,y+13*k,2.2f*k,w);
    stroke(c,x+7*k,y+12*k,x+7*k,y+23*k,2.2f*k,w);
    stroke(c,x+21*k,y+12*k,x+21*k,y+23*k,2.2f*k,w);
    stroke(c,x+7*k,y+23*k,x+21*k,y+23*k,2.2f*k,w);
    stroke(c,x+14*k,y+19*k,x+14*k,y+12*k,1.6f*k,w);
    stroke(c,x+10*k,y+16*k,x+14*k,y+16*k,1.6f*k,w);
    stroke(c,x+14*k,y+14*k,x+18*k,y+14*k,1.6f*k,w);
    circle(c,(int)(x+14*k),(int)(y+11*k),1,w);
    circle(c,(int)(x+10*k),(int)(y+16*k),1,w);
    circle(c,(int)(x+18*k),(int)(y+14*k),1,w);
    circle(c,(int)(x+14*k),(int)(y+19*k),1,w);
}
static Color domainColor(int d){return d==D_LIGHT?GOLD:d==D_SWITCH?HA:PURPLE;}
static void domainIcon(Canvas *c,int d,int cx,int cy,Color col){
    if(d==D_LIGHT){
        circle(c,cx,cy-2,5,col);
        rect(c,cx-2,cy+2,5,3,col);
        stroke(c,cx-2,cy+7,cx+2,cy+7,1.5f,col);
    }else if(d==D_SWITCH){
        /* Power symbol. */
        for(int i=0;i<24;i++){
            float a0=(-45.0f+270.0f*i/24.0f)*3.14159265f/180.0f;
            float a1=(-45.0f+270.0f*(i+1)/24.0f)*3.14159265f/180.0f;
            /* Start at upper right and sweep clockwise; screen y grows downward. */
            a0+=3.14159265f/2; a1+=3.14159265f/2;
            stroke(c,cx+6*cosf(a0),cy+6*sinf(a0),cx+6*cosf(a1),cy+6*sinf(a1),1.7f,col);
        }
        stroke(c,cx,cy-7,cx,cy,1.8f,col);
    }else{
        stroke(c,cx,cy-7,cx,cy+7,1.8f,col);
        stroke(c,cx-7,cy,cx+7,cy,1.8f,col);
        stroke(c,cx-4,cy-4,cx+4,cy+4,1.5f,col);
        stroke(c,cx-4,cy+4,cx+4,cy-4,1.5f,col);
    }
}
static void stateText(const Entity *e,char *out,size_t n){
    if(unavailable(e))copystr(out,n,"UNAVAILABLE");
    else if(e->domain==D_SCENE)copystr(out,n,"SCENE");
    else if(!strcmp(e->state,"on"))copystr(out,n,"ON");
    else if(!strcmp(e->state,"off"))copystr(out,n,"OFF");
    else {
        copystr(out,n,e->state);
        for(char *p=out;*p;p++)*p=(char)toupper((unsigned char)*p);
    }
}
static void drawWifi(Canvas *c,int x,int y){
    for(int i=0;i<3;i++){
        int h=4+i*4;
        Color col=wifi&&wifiBars>i?HA:wifi&&wifiBars==0&&i==0?HA:BORDER;
        roundrect(c,x+i*5,y+12-h,3,h,1,col);
    }
}
static void drawTop(void){
    Canvas *c=&top;rect(c,0,0,400,240,BG);
    rect(c,0,0,400,39,HEADER);rect(c,0,39,400,1,BORDER);
    logo(c,9,6,27);
    text(c,F_MED,43,7,WHITE,"HA Remote");
    text(c,F_SMALL,44,25,MUTED,"Home Assistant");

    const char *status="Setup needed";Color sc=GOLD;
    if(view.connection==CONN_ONLINE){status=view.busy?"Syncing":"Connected";sc=GREEN;}
    else if(view.connection==CONN_CONNECTING){status="Connecting";sc=HA;}
    else if(view.connection==CONN_ERROR){status="Offline";sc=CORAL;}
    int sw=textw(F_SMALL,status)+21;
    roundrect(c,222,11,sw,18,9,PANEL);
    circle(c,231,20,3,sc);text(c,F_SMALL,239,17,sc,status);

    drawWifi(c,318,13);
    text(c,F_SMALL,337,17,wifi?MUTED:CORAL,wifi?"Wi-Fi":"No Wi-Fi");
    if(battery>=0){
        char b[16];FMT(b,"%d%%",battery);
        right(c,F_SMALL,392,17,battery<=15?CORAL:MUTED,b);
    }

    if(needsSetup()){
        text(c,F_MED,14,50,WHITE,"Connect your home");
        text(c,F_BODY,14,72,MUTED,"Add your Home Assistant details to the SD card:");
        panel(c,(Box){12,88,376,76},7,PANEL,BORDER);
        text(c,F_BOLD,23,97,HA,"sdmc:/3ds/ha-remote/config.txt");
        text(c,F_BODY,23,115,WHITE,"host=homeassistant.local");
        text(c,F_BODY,23,130,WHITE,"port=8123");
        text(c,F_BODY,23,145,WHITE,"token=YOUR_LONG_LIVED_TOKEN");
        text(c,F_BODY,14,174,WHITE,"Create a token in Home Assistant:");
        text(c,F_BODY,14,189,MUTED,"Your profile > Security > Long-lived access tokens");
        text(c,F_BODY,14,204,MUTED,"Use your server's local IP if its hostname is not found.");
        rect(c,0,221,400,19,HEADER);
        label(c,F_SMALL,12,227,376,cfg.error[0]?CORAL:MUTED,
              cfg.error[0]?cfg.error:"Save the file, then tap REFRESH. Your token stays on the SD card.");
        return;
    }

    for(int i=0;i<4;i++){
        int x=10+i*75;
        if(i==filter)roundrect(c,x,46,70,20,5,HA);
        else roundrect(c,x,46,70,20,5,PANEL);
        center(c,F_SMALL,x+35,52,i==filter?HEADER:MUTED,filterNames[i]);
    }
    int n=visibleCount(),on=0;
    for(int i=0;i<view.list.count;i++){
        Entity *e=&view.list.items[i];
        if(e->domain!=D_SCENE&&!strcmp(e->state,"on"))on++;
    }
    char b[192];
    FMT(b,"%d on",on);right(c,F_BODY,389,51,on?GOLD:MUTED,b);

    if(!n){
        panel(c,(Box){10,73,380,140},8,PANEL,BORDER);
        const char *title="No devices to show";
        const char *sub="Try another filter or tap REFRESH.";
        if(!cfg.valid){title="Check your configuration";sub=cfg.error;}
        else if(view.connection==CONN_CONNECTING){title="Connecting to Home Assistant";sub="Loading your lights, switches and scenes...";}
        else if(view.connection==CONN_ERROR){title="Can't reach Home Assistant";sub="Check your Wi-Fi or tap EDIT HOST.";}
        else if(view.connection==CONN_ONLINE){title="No matching entities";sub="Lights, switches and scenes will appear here.";}
        logo(c,185,88,30);
        center(c,F_MED,200,132,WHITE,title);
        fit(b,sizeof b,F_BODY,sub,350);center(c,F_BODY,200,158,MUTED,b);
        FMT(b,"%s:%d",cfg.host,cfg.port);
        fit(b,sizeof b,F_SMALL,b,350);center(c,F_SMALL,200,184,DIM,b);
    }else{
        for(int i=0;i<PER_PAGE;i++){
            Entity *e=tileEntity(i);if(!e)break;
            int y=71+i*24;
            bool active=e->domain!=D_SCENE&&!strcmp(e->state,"on");
            roundrect(c,10,y,380,22,4,i==selected?PANEL2:PANEL);
            if(i==selected)roundrect(c,10,y+3,3,16,1,HA);
            Color dc=unavailable(e)?DIM:domainColor(e->domain);
            /* Small domain badges. */
            const char *dn=e->domain==D_LIGHT?"LIGHT":e->domain==D_SWITCH?"SWITCH":"SCENE";
            roundrect(c,18,y+3,49,16,4,mix(PANEL,dc,35));
            center(c,F_SMALL,42,y+8,dc,dn);
            label(c,F_BODY,76,y+6,205,unavailable(e)?DIM:WHITE,e->name);
            if(e->domain==D_LIGHT&&active&&e->brightness>=0){
                FMT(b,"%d%%",e->brightness);right(c,F_SMALL,315,y+8,MUTED,b);
            }
            stateText(e,b,sizeof b);
            Color st=unavailable(e)?CORAL:active?GOLD:e->domain==D_SCENE?PURPLE:MUTED;
            right(c,F_SMALL,381,y+8,st,b);
        }
    }
    rect(c,0,219,400,21,HEADER);
    char host[160];FMT(host,"%s:%d",cfg.host,cfg.port);
    char hf[160];fit(hf,sizeof hf,F_SMALL,host,145);
    right(c,F_SMALL,390,226,DIM,hf);
    const char *msg=view.message;
    char autoMsg[96];
    if(!msg[0]){
        FMT(autoMsg,"%d %s  |  Page %d of %d",n,n==1?"entity":"entities",page+1,pageCount(n));
        msg=autoMsg;
    }
    label(c,F_SMALL,11,226,390-textw(F_SMALL,hf)-23,view.messageError?CORAL:MUTED,msg);
}
static void button(Canvas *c,Box b,const char *s,int action,bool enabled,bool accent){
    Color fill=accent?0x123E52:PANEL2;
    if(pressed==action&&enabled)fill=0x31516C;
    panel(c,b,5,enabled?fill:PANEL,accent&&enabled?0x167D9E:BORDER);
    int f=F_SMALL;
    center(c,f,b.x+b.w/2,b.y+(b.h-7)/2,enabled?(accent?HA:WHITE):0x526176,s);
}
static void toggleSwitch(Canvas *c,int x,int y,bool on,bool disabled){
    roundrect(c,x,y,25,13,6,disabled?BORDER:on?HA:0x46566B);
    circle(c,on?x+18:x+6,y+6,4,disabled?DIM:WHITE);
}
static void drawBottom(void){
    Canvas *c=&bottom;rect(c,0,0,320,240,BG);
    if(needsSetup()){
        logo(c,10,10,26);
        text(c,F_MED,44,15,WHITE,"Let's get connected");
        panel(c,(Box){8,46,304,160},7,PANEL,BORDER);
        const char *steps[]={
            "1. Open config.txt on your SD card.",
            "2. Enter your Home Assistant IP.",
            "3. Paste your long-lived access token.",
            "4. Save, then tap REFRESH below."
        };
        for(int i=0;i<4;i++)text(c,F_BODY,18,58+i*22,WHITE,steps[i]);
        rect(c,18,145,284,1,BORDER);
        text(c,F_SMALL,18,155,MUTED,"You can also set the address right here:");
        char host[160];FMT(host,"%s:%d",cfg.host,cfg.port);
        label(c,F_BOLD,18,171,284,HA,host);
        text(c,F_SMALL,18,190,DIM,"Tap EDIT HOST to use the on-screen keyboard.");
    }else{
        for(int i=0;i<4;i++){
            Box b=filterBox(i);
            bool active=filter==i;
            roundrect(c,b.x,b.y,b.w,b.h,6,active?HA:pressed==A_FILTER+i?BORDER:PANEL);
            center(c,F_SMALL,b.x+b.w/2,b.y+8,active?HEADER:MUTED,filterNames[i]);
        }
        int n=visibleCount();
        for(int i=0;i<PER_PAGE;i++){
            Entity *e=tileEntity(i);if(!e)break;
            Box b=tileBox(i);
            bool on=e->domain!=D_SCENE&&!strcmp(e->state,"on");
            bool off=unavailable(e);
            bool pending=!strcmp(view.pending,e->id);
            Color fill=on?0x183C50:PANEL;
            Color border=on?0x187B9C:BORDER;
            if(pressed==i||pending){fill=0x2B5065;border=HA;}
            panel(c,b,7,fill,border);
            Color dc=off?DIM:domainColor(e->domain);
            roundrect(c,b.x+7,b.y+7,23,23,6,mix(fill,dc,on||e->domain==D_SCENE?48:25));
            domainIcon(c,e->domain,b.x+18,b.y+18,on||e->domain==D_SCENE?dc:mix(dc,MUTED,100));

            /* Wrap names onto two lines when possible. */
            const char *name=e->name;
            int nx=b.x+36,nw=b.w-43;
            if(textw(F_BOLD,name)<=nw){
                text(c,F_BOLD,nx,b.y+9,off?DIM:WHITE,name);
            }else{
                char first[96];copystr(first,sizeof first,name);
                int cut=0,lastSpace=-1;
                for(int k=1;name[k-1];k++){
                    first[k]=0;
                    if(textw(F_BOLD,first)>nw)break;
                    cut=k;if(name[k]==' ')lastSpace=k;
                    first[k]=name[k];
                }
                if(lastSpace>0)cut=lastSpace;
                if(cut<1)cut=1;
                memcpy(first,name,(size_t)cut);first[cut]=0;
                text(c,F_BOLD,nx,b.y+5,off?DIM:WHITE,first);
                const char *rest=name+cut;while(*rest==' ')rest++;
                label(c,F_BODY,nx,b.y+20,nw,off?DIM:WHITE,rest);
            }
            char st[64];
            if(pending)copystr(st,sizeof st,"Working...");
            else if(off)copystr(st,sizeof st,"Unavailable");
            else if(e->domain==D_SCENE)copystr(st,sizeof st,"Tap to activate");
            else if(on&&e->domain==D_LIGHT&&e->brightness>=0)FMT(st,"On  |  %d%%",e->brightness);
            else if(on)copystr(st,sizeof st,"On");
            else if(!strcmp(e->state,"off"))copystr(st,sizeof st,"Off");
            else copystr(st,sizeof st,"Unknown");
            text(c,F_SMALL,b.x+9,b.y+36,pending?HA:off?CORAL:on?HA:MUTED,st);
            if(e->domain==D_SCENE){
                stroke(c,b.x+b.w-17,b.y+35,b.x+b.w-12,b.y+39,1.6f,dc);
                stroke(c,b.x+b.w-12,b.y+39,b.x+b.w-17,b.y+43,1.6f,dc);
            }else toggleSwitch(c,b.x+b.w-34,b.y+33,on,off);
        }
        if(!n){
            panel(c,(Box){6,32,308,158},7,PANEL,BORDER);
            center(c,F_BOLD,160,91,WHITE,view.busy?"Loading your home...":"Nothing here yet");
            center(c,F_BODY,160,113,MUTED,"Tap REFRESH to try again.");
            center(c,F_BODY,160,130,MUTED,"X changes the filter.");
        }
        button(c,prevBox,"< PREV (L)",A_PREV,page>0,false);
        button(c,nextBox,"NEXT (R) >",A_NEXT,page+1<pageCount(n),false);
        char b[40];FMT(b,"%d / %d",page+1,pageCount(n));
        center(c,F_BODY,160,198,MUTED,b);
    }
    button(c,footerBox(0),"REFRESH (Y)",A_REFRESH,true,true);
    button(c,footerBox(1),"EDIT HOST",A_EDIT,true,false);
    button(c,footerBox(2),"EXIT (START)",A_EXIT,true,false);
}
static void render(void){clampPage();drawTop();drawBottom();}

static int hitButton(int x,int y){
    for(int i=0;i<3;i++)if(inside(footerBox(i),x,y))return A_REFRESH+i;
    if(needsSetup())return A_NONE;
    for(int i=0;i<4;i++)if(inside(filterBox(i),x,y))return A_FILTER+i;
    for(int i=0;i<PER_PAGE;i++)if(inside(tileBox(i),x,y)&&tileEntity(i))return A_TILE+i;
    if(inside(prevBox,x,y))return A_PREV;
    if(inside(nextBox,x,y))return A_NEXT;
    return A_NONE;
}
static void setFilter(int f){filter=(f+4)%4;page=0;selected=0;}
static void changePage(int d){
    int pc=pageCount(visibleCount());
    int p=clampi(page+d,0,pc-1);
    if(p!=page){page=p;selected=0;}
}

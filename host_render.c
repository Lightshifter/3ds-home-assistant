#include "source/main.c"
#include <assert.h>

static void save(Canvas *c,const char *path){
    FILE *f=fopen(path,"wb");assert(f);
    fprintf(f,"P6\n%d 240\n255\n",c->w);
    for(int y=0;y<240;y++)for(int x=0;x<c->w;x++){
        Color v=c->px[y*400+x];
        unsigned char b[3]={(unsigned char)(v>>16),(unsigned char)(v>>8),(unsigned char)v};
        fwrite(b,1,3,f);
    }
    fclose(f);
}
static void output(const char *name){
    char b[128];render();
    FMT(b,"build/%s-top.ppm",name);save(&top,b);
    FMT(b,"build/%s-bottom.ppm",name);save(&bottom,b);
}
static Entity *find(const char *id){
    for(int i=0;i<view.list.count;i++)if(!strcmp(view.list.items[i].id,id))return &view.list.items[i];
    return NULL;
}
int main(int argc,char **argv){
    assert(argc==2);
    remove(CFG_PATH);remove(CFG_BAK);remove(CFG_TMP);
    loadConfig(&cfg);
    assert(cfg.exists&&cfg.valid&&!hasToken(&cfg));
    assert(!strcmp(cfg.host,"homeassistant.local")&&cfg.port==8123);
    wifi=true;wifiBars=3;battery=78;
    view.connection=CONN_SETUP;
    output("setup");
    assert(hitButton(20,40)==A_NONE);
    assert(hitButton(130,225)==A_EDIT);

    int port=atoi(argv[1]);
    FILE *f=fopen(CFG_PATH,"wb");assert(f);
    fprintf(f,"\xEF\xBB\xBF# keep this comment\r\nhost = 127.0.0.1\r\nport=%d\r\ntoken=test-token-for-local-server\r\ncustom=value\r\n",port);
    fclose(f);
    loadConfig(&cfg);
    assert(cfg.valid&&hasToken(&cfg)&&cfg.port==port);
    loadConfig(&cfg);
    assert(saveHost("127.0.0.1",port));
    bool missing=false;char *saved=readConfig(&missing);assert(saved);
    assert(strstr(saved,"# keep this comment"));
    assert(strstr(saved,"token=test-token-for-local-server"));
    assert(strstr(saved,"custom=value"));
    freeConfigText(saved);

    char err[160];
    if(!fetchEntities(&cfg,&view.list,err,sizeof err)){fprintf(stderr,"fetch: %s\n",err);return 1;}
    assert(view.list.count==9);
    assert(find("light.kitchen"));
    assert(!strcmp(find("light.kitchen")->name,"Kitchen"));
    assert(!strcmp(find("light.office")->name,"Office \"Desk\""));
    view.connection=CONN_ONLINE;
    output("main");

    for(int i=0;i<6;i++){Box b=tileBox(i);assert(hitButton(b.x+b.w/2,b.y+b.h/2)==i);}
    assert(hitButton(10,200)==A_PREV);
    assert(hitButton(250,200)==A_NEXT);
    assert(hitButton(20,225)==A_REFRESH);
    assert(hitButton(240,225)==A_EXIT);
    for(int i=0;i<4;i++){Box b=filterBox(i);assert(hitButton(b.x+2,b.y+2)==A_FILTER+i);}

    assert(activateEntity(&cfg,find("light.kitchen"),err,sizeof err));
    assert(fetchEntities(&cfg,&view.list,err,sizeof err));
    assert(!strcmp(find("light.kitchen")->state,"off"));
    assert(activateEntity(&cfg,find("switch.fan"),err,sizeof err));
    assert(activateEntity(&cfg,find("scene.movie"),err,sizeof err));
    assert(!activateEntity(&cfg,find("switch.garage"),err,sizeof err));

    setFilter(FILTER_LIGHTS);assert(visibleCount()==4);
    setFilter(FILTER_SWITCHES);assert(visibleCount()==3);
    setFilter(FILTER_SCENES);assert(visibleCount()==2);
    setFilter(FILTER_ALL);changePage(1);assert(page==1);
    changePage(1);assert(page==1);
    output("page2");
    changePage(-1);

    EntityList fav={0};
    const char *json="[{\"entity_id\":\"switch.b\",\"state\":\"on\",\"attributes\":{}},{\"entity_id\":\"light.a\",\"state\":\"off\",\"attributes\":{\"friendly_name\":\"Caf\\u00e9 \\ud83d\\udca1\"}}]";
    assert(parseEntities(json,strlen(json),"switch.b, light.a",&fav));
    assert(fav.count==2&&!strcmp(fav.items[0].id,"switch.b"));
    assert(!strcmp(fav.items[1].name,"Cafe "));
    assert(!parseEntities("[{\"entity_id\":",14,"",&fav));
    assert(!parseEntities("[] trailing",11,"",&fav));
    assert(!parseEntities("[1,]",4,"",&fav));
    freeList(&fav);

    char h[128];int pp=8123;
    assert(parseHost("http://192.168.1.20:8124/",h,sizeof h,&pp)&&!strcmp(h,"192.168.1.20")&&pp==8124);
    assert(!parseHost("https://example.com",h,sizeof h,&pp));
    assert(!parseHost("bad\r\nHost: evil",h,sizeof h,&pp));

    Config bad=cfg;copystr(bad.token,sizeof bad.token,"wrong-test-token");
    assert(!fetchEntities(&bad,&view.list,err,sizeof err));
    assert(strstr(err,"Access denied"));

    Response r;
    assert(httpRequest(&cfg,"GET","/test/close",NULL,&r,err,sizeof err));
    assert(!strcmp(r.body.data,"[]"));freeResponse(&r);
    assert(!httpRequest(&cfg,"GET","/test/truncated",NULL,&r,err,sizeof err));freeResponse(&r);
    assert(!httpRequest(&cfg,"GET","/test/redirect",NULL,&r,err,sizeof err));freeResponse(&r);

    view.connection=CONN_ERROR;
    copystr(view.message,sizeof view.message,"Cannot connect. Check the host, port and Wi-Fi.");
    view.messageError=true;
    freeList(&view.list);
    output("error");
    freeList(&view.list);
    puts("Host tests passed: config, JSON, HTTP, authentication, toggles, scenes and touch targets.");
    return 0;
}

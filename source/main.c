#include "core.h"
#include "ui.h"

#ifndef HOST_PREVIEW
#include <malloc.h>

#define QUEUE_MAX 8
static LightLock lock;
static Config sharedCfg;
static View sharedView;
static unsigned generation=1,version=1;
static bool quitting=false,refreshRequested=false,currentRefresh=false,interrupted=false;
static Entity actions[QUEUE_MAX];
static int actionCount=0;
static volatile bool restored=false;
static uint64_t keepMessageUntil=0;

static void changed(void){version++;}
static void setMessage(View *v,const char *m,bool error){copystr(v->message,sizeof v->message,m);v->messageError=error;}

static void applyConfig(const Config *c){
    LightLock_Lock(&lock);
    bool different=!sameConfig(&sharedCfg,c);
    sharedCfg=*c;
    if(different){
        generation++;
        atomic_store(&netCancel,true);
        actionCount=0;
        freeList(&sharedView.list);
        sharedView.pending[0]=0;
        sharedView.updated=0;
        setMessage(&sharedView,"",false);
    }
    if(!c->valid){
        sharedView.connection=CONN_ERROR;
        setMessage(&sharedView,c->error,true);
    }else if(!hasToken(c)){
        sharedView.connection=CONN_SETUP;
        setMessage(&sharedView,"",false);
    }else if(different||sharedView.connection==CONN_SETUP){
        sharedView.connection=CONN_CONNECTING;
    }
    refreshRequested=c->valid&&hasToken(c);
    changed();
    LightLock_Unlock(&lock);
}

static void worker(void *arg){
    (void)arg;
    u32 *soc=memalign(0x1000,0x100000);
    bool socReady=false;
    uint64_t last=clockMs();
    static Config jobCfg;
    static Entity action;

    for(;;){
        bool run=false,isAction=false;
        unsigned gen=0;
        LightLock_Lock(&lock);
        if(quitting){LightLock_Unlock(&lock);break;}
        bool ready=sharedCfg.valid&&hasToken(&sharedCfg);
        uint64_t interval=sharedView.connection==CONN_ERROR?10000:5000;
        if(ready&&(actionCount||refreshRequested||clockMs()-last>=interval)){
            run=true;gen=generation;jobCfg=sharedCfg;
            atomic_store(&netCancel,false);
            interrupted=false;
            if(actionCount){
                isAction=true;action=actions[0];
                memmove(actions,actions+1,(size_t)(actionCount-1)*sizeof(Entity));
                actionCount--;
                copystr(sharedView.pending,sizeof sharedView.pending,action.id);
            }else sharedView.pending[0]=0;
            refreshRequested=false;
            currentRefresh=!isAction;
            sharedView.busy=true;
            changed();
        }
        LightLock_Unlock(&lock);
        if(!run){sleepMs(25);continue;}

        char err[160]={0},msg[192]={0};
        bool ok=false,actionOk=false;
        EntityList fresh={0};
        if(!socReady&&soc)socReady=R_SUCCEEDED(socInit(soc,0x100000));
        if(!socReady)copystr(err,sizeof err,"Could not start networking. Check Wi-Fi and retry.");
        else{
            if(isAction){
                actionOk=activateEntity(&jobCfg,&action,err,sizeof err);
                if(actionOk){
                    FMT(msg,action.domain==D_SCENE?"Activated %s":"Toggled %s",action.name);
                    sleepMs(150);
                }
            }
            if(!isAction||actionOk)ok=fetchEntities(&jobCfg,&fresh,err,sizeof err);
        }

        LightLock_Lock(&lock);
        if(gen==generation&&!quitting){
            bool skip=interrupted&&!isAction;
            if(!skip){
                if(ok){
                    freeList(&sharedView.list);
                    sharedView.list=fresh;fresh=(EntityList){0};
                    sharedView.connection=CONN_ONLINE;
                    sharedView.updated=clockMs();
                    if(isAction){setMessage(&sharedView,msg,false);keepMessageUntil=clockMs()+4000;}
                    else if(clockMs()>=keepMessageUntil&&(sharedView.messageError||!sharedView.message[0]))setMessage(&sharedView,"",false);
                }else{
                    if(isAction&&!actionOk){
                        /* A failed action may still leave the server reachable. */
                        setMessage(&sharedView,err,true);
                        keepMessageUntil=clockMs()+6000;
                        refreshRequested=true;
                    }else{
                        sharedView.connection=CONN_ERROR;
                        if(isAction&&actionOk){
                            char b[192];FMT(b,"Command sent; refresh failed. %s",err);
                            setMessage(&sharedView,b,true);
                        }else setMessage(&sharedView,err,true);
                    }
                }
            }
        }else if(gen!=generation){
            /* The new configuration already scheduled its own refresh. */
        }
        freeList(&fresh);
        currentRefresh=false;
        sharedView.busy=actionCount>0;
        if(!actionCount)sharedView.pending[0]=0;
        changed();
        LightLock_Unlock(&lock);
        wipe(&jobCfg,sizeof jobCfg);
        last=clockMs();
    }
    if(socReady)socExit();
    free(soc);
}

static void queueAction(const Entity *e){
    if(!e)return;
    if(unavailable(e)){
        LightLock_Lock(&lock);
        setMessage(&sharedView,"This device is unavailable in Home Assistant.",true);
        changed();LightLock_Unlock(&lock);return;
    }
    LightLock_Lock(&lock);
    if(actionCount<QUEUE_MAX){
        actions[actionCount++]=*e;
        if(currentRefresh){
            interrupted=true;
            atomic_store(&netCancel,true);
        }
        if(!sharedView.pending[0])copystr(sharedView.pending,sizeof sharedView.pending,e->id);
        sharedView.busy=true;
    }else setMessage(&sharedView,"Please wait for the current commands to finish.",true);
    changed();
    LightLock_Unlock(&lock);
}

static unsigned seenVersion=0;
static bool syncView(void){
    bool did=false;
    LightLock_Lock(&lock);
    if(seenVersion!=version){
        EntityList old=view.list;
        view=sharedView;
        view.list=old;
        if(!copyList(&view.list,&sharedView.list)){
            freeList(&view.list);
            setMessage(&view,"Not enough memory to display devices.",true);
        }
        seenVersion=version;did=true;
    }
    LightLock_Unlock(&lock);
    return did;
}

static void present(Canvas *c,gfxScreen_t screen){
    u8 *fb=gfxGetFramebuffer(screen,GFX_LEFT,NULL,NULL);
    if(!fb)return;
    for(int x=0;x<c->w;x++){
        u8 *p=fb+x*240*3;
        for(int y=239;y>=0;y--){
            Color col=c->px[y*400+x];
            *p++=(u8)(col&255);
            *p++=(u8)((col>>8)&255);
            *p++=(u8)((col>>16)&255);
        }
    }
}
static void showError(const char *s){
    LightLock_Lock(&lock);
    setMessage(&sharedView,s,true);changed();
    LightLock_Unlock(&lock);
    if(needsSetup())copystr(cfg.error,sizeof cfg.error,s);
}
static void manualRefresh(void){
    static Config next;
    loadConfig(&next);
    cfg=next;wipe(&next,sizeof next);
    applyConfig(&cfg);
    clampPage();
}
static SwkbdCallbackResult hostCallback(void *user,const char **message,const char *input,size_t len){
    (void)user;(void)len;
    char host[128];int port=cfg.port;
    if(parseHost(input,host,sizeof host,&port))return SWKBD_CALLBACK_OK;
    *message="Enter a local IP or hostname, for example 192.168.1.20";
    return SWKBD_CALLBACK_CONTINUE;
}
static void editHost(void){
    static SwkbdState kbd;
    char out[256]={0};
    swkbdInit(&kbd,SWKBD_TYPE_WESTERN,2,160);
    swkbdSetValidation(&kbd,SWKBD_NOTEMPTY_NOTBLANK,SWKBD_FILTER_CALLBACK,0);
    swkbdSetFilterCallback(&kbd,hostCallback,NULL);
    swkbdSetFeatures(&kbd,SWKBD_DEFAULT_QWERTY|SWKBD_DARKEN_TOP_SCREEN);
    swkbdSetHintText(&kbd,"Home Assistant IP or hostname");
    swkbdSetInitialText(&kbd,cfg.host);
    swkbdSetButton(&kbd,SWKBD_BUTTON_LEFT,"Cancel",false);
    swkbdSetButton(&kbd,SWKBD_BUTTON_RIGHT,"Save",true);
    SwkbdButton result=swkbdInputText(&kbd,out,sizeof out);
    if(result==SWKBD_BUTTON_CONFIRM){
        char host[128];int port=cfg.port;
        static Config latest;
        loadConfig(&latest);
        port=latest.port;
        if(parseHost(out,host,sizeof host,&port)){
            if(saveHost(host,port)){
                loadConfig(&cfg);
                applyConfig(&cfg);
            }else showError("Could not save the host to the SD card.");
        }
        wipe(&latest,sizeof latest);
    }
    pressed=-1;
}

static void onApt(APT_HookType hook,void *param){
    (void)param;
    if(hook==APTHOOK_ONRESTORE||hook==APTHOOK_ONWAKEUP)restored=true;
}

int main(void){
    osSetSpeedupEnable(true);
    gfxInitDefault();
    gfxSetScreenFormat(GFX_TOP,GSP_BGR8_OES);
    gfxSetScreenFormat(GFX_BOTTOM,GSP_BGR8_OES);
    gfxSet3D(false);
    bool acReady=R_SUCCEEDED(acInit());
    bool mcuReady=R_SUCCEEDED(mcuHwcInit());
    bool ptmReady=R_SUCCEEDED(ptmuInit());
    aptHookCookie cookie;
    aptHook(&cookie,onApt,NULL);

    LightLock_Init(&lock);
    atomic_init(&netCancel,false);
    loadConfig(&cfg);
    applyConfig(&cfg);

    s32 prio=0x30;
    svcGetThreadPriority(&prio,CUR_THREAD_HANDLE);
    Thread th=threadCreate(worker,NULL,128*1024,prio<0x3F?prio+1:prio,-2,false);
    if(!th)showError("Could not start the network worker. Restart the app.");

    bool running=true,dirty=true;
    uint64_t lastPoll=0,pressUntil=0;
    int touchStart=A_NONE;
    while(running&&aptMainLoop()){
        hidScanInput();
        u32 down=hidKeysDown(),held=hidKeysHeld(),up=hidKeysUp();
        if(syncView()){clampPage();dirty=true;}
        int action=A_NONE;
        if(down&KEY_START)break;
        if(down&KEY_Y)action=A_REFRESH;
        if(down&KEY_X){setFilter(filter+1);dirty=true;}
        if(down&KEY_SELECT)action=A_EDIT;
        if(!needsSetup()){
            if(down&KEY_L){changePage(-1);dirty=true;}
            if(down&KEY_R){changePage(1);dirty=true;}
            int move=0;
            if(down&(KEY_DRIGHT|KEY_CPAD_RIGHT))move=1;
            if(down&(KEY_DLEFT|KEY_CPAD_LEFT))move=-1;
            if(down&(KEY_DDOWN|KEY_CPAD_DOWN))move=2;
            if(down&(KEY_DUP|KEY_CPAD_UP))move=-2;
            if(move){
                int next=selected+move;
                if(next>=0&&next<PER_PAGE&&tileEntity(next))selected=next;
                dirty=true;
            }
            if(down&KEY_A)action=selected;
        }
        touchPosition pos={0};
        if(held&KEY_TOUCH)hidTouchRead(&pos);
        if(down&KEY_TOUCH){
            touchStart=hitButton(pos.px,pos.py);
            pressed=touchStart;dirty=true;
            /* Device tiles act immediately on touch-down. */
            if(touchStart>=A_TILE&&touchStart<A_TILE+PER_PAGE){
                action=touchStart;
                touchStart=A_NONE;
                pressUntil=clockMs()+150;
            }
        }
        if((held&KEY_TOUCH)&&touchStart>=0){
            int p=hitButton(pos.px,pos.py)==touchStart?touchStart:A_NONE;
            if(p!=pressed){pressed=p;dirty=true;}
        }
        if(up&KEY_TOUCH){
            if(touchStart>=0&&pressed==touchStart)action=touchStart;
            touchStart=A_NONE;
            if(clockMs()>=pressUntil)pressed=A_NONE;
            dirty=true;
        }
        if(pressUntil&&clockMs()>=pressUntil){
            pressUntil=0;
            if(!(held&KEY_TOUCH))pressed=A_NONE;
            dirty=true;
        }

        if(action>=A_TILE&&action<A_TILE+PER_PAGE){
            Entity *e=tileEntity(action);
            if(e){selected=action;queueAction(e);dirty=true;}
        }else if(action>=A_FILTER&&action<A_FILTER+4){
            setFilter(action-A_FILTER);dirty=true;
        }else switch(action){
            case A_PREV:changePage(-1);dirty=true;break;
            case A_NEXT:changePage(1);dirty=true;break;
            case A_REFRESH:manualRefresh();dirty=true;break;
            case A_EDIT:editHost();dirty=true;break;
            case A_EXIT:running=false;break;
            default:break;
        }

        if(restored){restored=false;manualRefresh();dirty=true;}
        uint64_t now=clockMs();
        if(!lastPoll||now-lastPoll>=1000){
            u32 w=0;
            bool nw=acReady&&R_SUCCEEDED(ACU_GetWifiStatus(&w))&&w!=0;
            int bars=osGetWifiStrength();if(bars>3)bars=3;
            int bat=-1;u8 v=0;
            if(mcuReady&&R_SUCCEEDED(MCUHWC_GetBatteryLevel(&v))&&v<=100)bat=v;
            else if(ptmReady&&R_SUCCEEDED(PTMU_GetBatteryLevel(&v))&&v<=5)bat=v*20;
            if(nw!=wifi||bars!=wifiBars||bat!=battery)dirty=true;
            if(nw&&!wifi&&cfg.valid&&hasToken(&cfg)){
                LightLock_Lock(&lock);refreshRequested=true;LightLock_Unlock(&lock);
            }
            wifi=nw;wifiBars=bars;battery=bat;lastPoll=now;
        }
        if(syncView()){clampPage();dirty=true;}
        if(dirty&&running){
            render();
            present(&top,GFX_TOP);present(&bottom,GFX_BOTTOM);
            gfxFlushBuffers();gfxSwapBuffers();gspWaitForVBlank();
            dirty=false;
        }
        sleepMs(20);
    }
    LightLock_Lock(&lock);
    quitting=true;atomic_store(&netCancel,true);
    LightLock_Unlock(&lock);
    if(th){
        /* DNS resolution cannot always be interrupted; don't leave the user stuck. */
        if(R_SUCCEEDED(threadJoin(th,U64_MAX)))threadFree(th);
    }
    aptUnhook(&cookie);
    if(acReady)acExit();
    if(mcuReady)mcuHwcExit();
    if(ptmReady)ptmuExit();
    wipe(&cfg,sizeof cfg);
    gfxExit();
    return 0;
}
#endif

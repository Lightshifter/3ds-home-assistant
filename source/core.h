#pragma once
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>
#include <strings.h>

#ifdef HOST_PREVIEW
#include <time.h>
static uint64_t clockMs(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000+(uint64_t)t.tv_nsec/1000000;}
static void sleepMs(int ms){usleep((useconds_t)ms*1000);}
#define CLOSESOCK close
#else
#include <3ds.h>
static uint64_t clockMs(void){return (uint64_t)((double)svcGetSystemTick()*1000.0/(double)SYSCLOCK_ARM11);}
static void sleepMs(int ms){svcSleepThread((s64)ms*1000000LL);}
#define CLOSESOCK closesocket
#endif

static void fmt(char *out,size_t n,const char *f,...){va_list ap;va_start(ap,f);vsnprintf(out,n,f,ap);va_end(ap);}
#define FMT(buf,...) fmt(buf,sizeof(buf),__VA_ARGS__)
static void copystr(char *d,size_t n,const char *s){if(n){size_t l=strlen(s);if(l>=n)l=n-1;memmove(d,s,l);d[l]=0;}}
static void wipe(void *p,size_t n){volatile unsigned char *v=p;while(n--)*v++=0;}

#ifdef HOST_PREVIEW
#define CFG_DIR "build/sd"
#else
#define CFG_DIR "sdmc:/3ds/ha-remote"
#endif
#define CFG_PATH CFG_DIR "/config.txt"
#define CFG_TMP CFG_DIR "/config.tmp"
#define CFG_BAK CFG_DIR "/config.bak"
#define MAX_CFG 16384

typedef struct {
    char host[128];
    int port;
    char token[2048];
    char favorites[2048];
    bool valid, exists;
    char error[160];
} Config;

static char *trim(char *s){
    while(*s&&isspace((unsigned char)*s))s++;
    size_t n=strlen(s);
    while(n&&isspace((unsigned char)s[n-1]))s[--n]=0;
    return s;
}
static bool parsePort(const char *s,int *out){
    if(!*s)return false;
    int v=0;
    for(;*s;s++){if(!isdigit((unsigned char)*s))return false;v=v*10+(*s-'0');if(v>65535)return false;}
    if(v<1)return false;
    *out=v;return true;
}
/* Accept a hostname or IPv4 address, optionally prefixed by http:// and followed by :port. */
static bool parseHost(const char *input,char *host,size_t hn,int *port){
    char b[256];
    if(strlen(input)>=sizeof b)return false;
    copystr(b,sizeof b,input);
    char *s=trim(b);
    if(!strncasecmp(s,"http://",7))s+=7;
    size_t n=strlen(s);
    if(n&&s[n-1]=='/')s[--n]=0;
    int p=*port;
    char *colon=strchr(s,':');
    if(colon){*colon=0;if(!parsePort(colon+1,&p))return false;}
    n=strlen(s);
    if(!n||n>=hn||s[0]=='.'||s[0]=='-'||s[n-1]=='-')return false;
    for(size_t i=0;i<n;i++){
        unsigned char c=(unsigned char)s[i];
        if(!(isalnum(c)||c=='.'||c=='-'||c=='_'))return false;
        if(c=='.'&&i&&s[i-1]=='.')return false;
    }
    copystr(host,hn,s);*port=p;return true;
}
static bool hasToken(const Config *c){
    return c->token[0]&&strcasecmp(c->token,"YOUR_LONG_LIVED_TOKEN")&&strcasecmp(c->token,"YOUR_TOKEN");
}
static bool ensureDir(const char *path){
    struct stat st;
    if(stat(path,&st)==0)return S_ISDIR(st.st_mode);
    if(mkdir(path,0777)==0)return true;
    return stat(path,&st)==0&&S_ISDIR(st.st_mode);
}
static bool ensureDirs(void){
#ifndef HOST_PREVIEW
    if(!ensureDir("sdmc:/3ds"))return false;
#endif
    return ensureDir(CFG_DIR);
}
static char *readConfig(bool *missing){
    *missing=false;
    FILE *f=fopen(CFG_PATH,"rb");
    if(!f){
        if(errno==ENOENT){
            /* Recover if power was lost while replacing the configuration. */
            if(rename(CFG_BAK,CFG_PATH)==0)f=fopen(CFG_PATH,"rb");
            else {*missing=true;return NULL;}
        }
        if(!f)return NULL;
    }
    char *b=malloc(MAX_CFG+1);
    if(!b){fclose(f);return NULL;}
    size_t n=fread(b,1,MAX_CFG+1,f);
    bool bad=ferror(f)||n>MAX_CFG;
    fclose(f);
    if(bad){wipe(b,MAX_CFG+1);free(b);return NULL;}
    b[n]=0;return b;
}
static void freeConfigText(char *b){if(b){wipe(b,strlen(b));free(b);}}

static bool splitLine(char *line,char **key,char **val){
    if((unsigned char)line[0]==0xEF&&(unsigned char)line[1]==0xBB&&(unsigned char)line[2]==0xBF)line+=3;
    char *s=trim(line);
    if(!*s||*s=='#'||*s==';')return false;
    char *eq=strchr(s,'=');
    if(!eq)return false;
    *eq=0;*key=trim(s);*val=trim(eq+1);
    size_t n=strlen(*val);
    if(n>=2&&(((*val)[0]=='"'&&(*val)[n-1]=='"')||((*val)[0]=='\''&&(*val)[n-1]=='\''))){
        (*val)[n-1]=0;(*val)++;
    }
    return true;
}
static void parseConfig(const char *textData,Config *c){
    wipe(c,sizeof *c);
    copystr(c->host,sizeof c->host,"homeassistant.local");
    c->port=8123;c->valid=true;c->exists=true;
    char *b=strdup(textData);
    if(!b){c->valid=false;copystr(c->error,sizeof c->error,"Not enough memory to read config.");return;}
    char host[256]="homeassistant.local";
    int port=8123;
    char *p=b;
    while(p&&*p){
        char *end=strchr(p,'\n');
        if(end)*end=0;
        char *k,*v;
        if(splitLine(p,&k,&v)){
            if(!strcasecmp(k,"host")){
                if(strlen(v)>=sizeof host){c->valid=false;copystr(c->error,sizeof c->error,"The host name is too long.");}
                else copystr(host,sizeof host,v);
            }else if(!strcasecmp(k,"port")){
                if(!parsePort(v,&port)){c->valid=false;copystr(c->error,sizeof c->error,"port must be a number from 1 to 65535.");}
            }else if(!strcasecmp(k,"token")){
                if(strlen(v)>=sizeof c->token){c->valid=false;copystr(c->error,sizeof c->error,"The token is too long.");}
                else copystr(c->token,sizeof c->token,v);
            }else if(!strcasecmp(k,"entities")){
                if(strlen(v)>=sizeof c->favorites){c->valid=false;copystr(c->error,sizeof c->error,"The entities list is too long.");}
                else copystr(c->favorites,sizeof c->favorites,v);
            }
        }
        p=end?end+1:NULL;
    }
    /* An explicit port line takes precedence unless the host itself includes a port. */
    if(!parseHost(host,c->host,sizeof c->host,&port)){
        c->valid=false;
        if(!c->error[0])copystr(c->error,sizeof c->error,"Use a local hostname or IPv4 address with HTTP.");
    }
    c->port=port;
    for(const unsigned char *t=(const unsigned char*)c->token;*t;t++){
        if(*t<=32||*t>=127){c->valid=false;copystr(c->error,sizeof c->error,"The token contains spaces or invalid characters.");break;}
    }
    freeConfigText(b);
}
static void loadConfig(Config *c){
    bool missing=false;
    char *b=readConfig(&missing);
    if(!b&&missing){
        bool ok=ensureDirs();
        int fd=ok?open(CFG_PATH,O_WRONLY|O_CREAT|O_EXCL,0600):-1;
        if(fd>=0){
            const char *tpl="host=homeassistant.local\nport=8123\ntoken=YOUR_LONG_LIVED_TOKEN\n";
            size_t n=strlen(tpl);
            ssize_t w=write(fd,tpl,n);
            int cl=close(fd);
            ok=w==(ssize_t)n&&cl==0;
        }else ok=false;
        if(ok)b=readConfig(&missing);
        if(!b){
            parseConfig("host=homeassistant.local\nport=8123\ntoken=YOUR_LONG_LIVED_TOKEN\n",c);
            c->exists=false;
            copystr(c->error,sizeof c->error,"Could not create the config file on the SD card.");
            return;
        }
    }
    if(!b){
        parseConfig("",c);c->valid=false;c->exists=false;
        copystr(c->error,sizeof c->error,"Could not read config.txt from the SD card.");
        return;
    }
    parseConfig(b,c);freeConfigText(b);
}
static bool sameConfig(const Config *a,const Config *b){
    return !strcmp(a->host,b->host)&&a->port==b->port&&!strcmp(a->token,b->token)&&
        !strcmp(a->favorites,b->favorites)&&a->valid==b->valid&&a->exists==b->exists;
}
/* Rewrite only host/port lines, preserving the token, comments and other settings. */
static bool saveHost(const char *host,int port){
    bool missing=false;
    char *old=readConfig(&missing);
    if(!old&&!missing)return false;
    if(!old){
        if(!ensureDirs())return false;
        old=strdup("host=homeassistant.local\nport=8123\ntoken=YOUR_LONG_LIVED_TOKEN\n");
        if(!old)return false;
    }
    size_t cap=strlen(old)+512;
    char *out=malloc(cap);
    if(!out){freeConfigText(old);return false;}
    out[0]=0;
    bool wroteHost=false,wrotePort=false;
    char *p=old;
    while(*p){
        char *end=strchr(p,'\n');
        size_t len=end?(size_t)(end-p):strlen(p);
        char *ln=malloc(len+1);
        if(!ln){freeConfigText(old);wipe(out,cap);free(out);return false;}
        memcpy(ln,p,len);ln[len]=0;
        char *k,*v;
        size_t used=strlen(out);
        bool split=splitLine(ln,&k,&v);
        if(split&&!strcasecmp(k,"host")){
            if(!wroteHost)snprintf(out+used,cap-used,"host=%s\n",host);
            wroteHost=true;
        }else if(split&&!strcasecmp(k,"port")){
            if(!wrotePort)snprintf(out+used,cap-used,"port=%d\n",port);
            wrotePort=true;
        }else{
            memcpy(out+used,p,len);out[used+len]='\n';out[used+len+1]=0;
        }
        wipe(ln,len);free(ln);
        p=end?end+1:p+len;
    }
    size_t used=strlen(out);
    if(!wroteHost){snprintf(out+used,cap-used,"host=%s\n",host);used=strlen(out);}
    if(!wrotePort)snprintf(out+used,cap-used,"port=%d\n",port);
    freeConfigText(old);

    FILE *f=fopen(CFG_TMP,"wb");
    bool ok=false;
    if(f){
        size_t n=strlen(out);
        ok=fwrite(out,1,n,f)==n;
        if(fflush(f)!=0)ok=false;
        if(fclose(f)!=0)ok=false;
    }
    wipe(out,cap);free(out);
    if(!ok){remove(CFG_TMP);return false;}
    remove(CFG_BAK);
    bool hadOld=rename(CFG_PATH,CFG_BAK)==0;
    if(!hadOld&&errno!=ENOENT){remove(CFG_TMP);return false;}
    if(rename(CFG_TMP,CFG_PATH)!=0){
        if(hadOld)rename(CFG_BAK,CFG_PATH);
        remove(CFG_TMP);return false;
    }
    if(hadOld)remove(CFG_BAK);
    return true;
}

/* ---------- Home Assistant entity parsing ---------- */
enum { D_LIGHT=0,D_SWITCH=1,D_SCENE=2 };
static const char *domainNames[]={"light","switch","scene"};
typedef struct {
    char id[128];
    char name[96];
    char state[32];
    int domain;
    int brightness;
} Entity;
typedef struct { Entity *items; int count,cap; } EntityList;

static void freeList(EntityList *l){free(l->items);memset(l,0,sizeof *l);}
static bool copyList(EntityList *dst,const EntityList *src){
    Entity *p=NULL;
    if(src->count){
        p=malloc((size_t)src->count*sizeof(Entity));
        if(!p)return false;
        memcpy(p,src->items,(size_t)src->count*sizeof(Entity));
    }
    free(dst->items);dst->items=p;dst->count=src->count;dst->cap=src->count;return true;
}
static bool unavailable(const Entity *e){return !strcmp(e->state,"unavailable");}

typedef struct { const char *p,*end; bool ok; } Json;
static void jws(Json *j){while(j->p<j->end&&(*j->p==' '||*j->p=='\n'||*j->p=='\r'||*j->p=='\t'))j->p++;}
static bool jtake(Json *j,char c){jws(j);if(j->p<j->end&&*j->p==c){j->p++;return true;}return false;}
static int hexval(char c){
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
static int jhex4(Json *j){
    if(j->end-j->p<4){j->ok=false;return 0;}
    int v=0;
    for(int i=0;i<4;i++){int h=hexval(*j->p++);if(h<0){j->ok=false;return 0;}v=v*16+h;}
    return v;
}
static void jput(char *out,size_t cap,size_t *n,const char *s,size_t len){
    if(out&&cap&&*n+len<cap){memcpy(out+*n,s,len);*n+=len;}
    else if(out&&cap){ /* Keep a truncated string valid; mark by filling with a sentinel below. */ }
}
static bool jstring(Json *j,char *out,size_t cap){
    if(!jtake(j,'"')){j->ok=false;return false;}
    size_t n=0;bool truncated=false;
    while(j->p<j->end){
        unsigned char c=(unsigned char)*j->p++;
        if(c=='"'){
            if(out&&cap)out[n]=0;
            return true;
        }
        if(c<32){j->ok=false;break;}
        char bytes[4];size_t len=1;bytes[0]=(char)c;
        if(c=='\\'){
            if(j->p>=j->end){j->ok=false;break;}
            char e=*j->p++;
            switch(e){
                case '"':case '\\':case '/':bytes[0]=e;break;
                case 'b':case 'f':case 'n':case 'r':case 't':bytes[0]=' ';break;
                case 'u':{
                    unsigned u=(unsigned)jhex4(j);
                    if(u>=0xD800&&u<=0xDBFF){
                        if(j->end-j->p>=6&&j->p[0]=='\\'&&j->p[1]=='u'){
                            j->p+=2;unsigned lo=(unsigned)jhex4(j);
                            if(lo>=0xDC00&&lo<=0xDFFF)u=0x10000+((u-0xD800)<<10)+(lo-0xDC00);
                            else u='?';
                        }else u='?';
                    }else if(u>=0xDC00&&u<=0xDFFF)u='?';
                    if(u<0x80){bytes[0]=(char)(u?u:' ');len=1;}
                    else if(u<0x800){bytes[0]=(char)(0xC0|(u>>6));bytes[1]=(char)(0x80|(u&63));len=2;}
                    else if(u<0x10000){bytes[0]=(char)(0xE0|(u>>12));bytes[1]=(char)(0x80|((u>>6)&63));bytes[2]=(char)(0x80|(u&63));len=3;}
                    else {bytes[0]=(char)(0xF0|(u>>18));bytes[1]=(char)(0x80|((u>>12)&63));bytes[2]=(char)(0x80|((u>>6)&63));bytes[3]=(char)(0x80|(u&63));len=4;}
                    break;
                }
                default:j->ok=false;break;
            }
        }else if(c>=0x80){
            len=(c&0xE0)==0xC0?2:(c&0xF0)==0xE0?3:(c&0xF8)==0xF0?4:1;
            for(size_t i=1;i<len;i++){
                if(j->p<j->end&&((unsigned char)*j->p&0xC0)==0x80)bytes[i]=*j->p++;
                else {len=i;bytes[0]='?';len=1;break;}
            }
        }
        if(!j->ok)break;
        if(out&&cap&&!truncated){
            if(n+len<cap)jput(out,cap,&n,bytes,len);
            else truncated=true;
        }
    }
    j->ok=false;
    if(out&&cap)out[n]=0;
    return false;
}
static bool jskip(Json *j,int depth);
static bool jnumber(Json *j,char *out,size_t cap){
    jws(j);const char *s=j->p;
    if(j->p<j->end&&*j->p=='-')j->p++;
    if(j->p>=j->end||!isdigit((unsigned char)*j->p)){j->ok=false;return false;}
    if(*j->p=='0')j->p++;
    else while(j->p<j->end&&isdigit((unsigned char)*j->p))j->p++;
    if(j->p<j->end&&*j->p=='.'){
        j->p++;
        if(j->p>=j->end||!isdigit((unsigned char)*j->p)){j->ok=false;return false;}
        while(j->p<j->end&&isdigit((unsigned char)*j->p))j->p++;
    }
    if(j->p<j->end&&(*j->p=='e'||*j->p=='E')){
        j->p++;
        if(j->p<j->end&&(*j->p=='+'||*j->p=='-'))j->p++;
        if(j->p>=j->end||!isdigit((unsigned char)*j->p)){j->ok=false;return false;}
        while(j->p<j->end&&isdigit((unsigned char)*j->p))j->p++;
    }
    if(out&&cap){size_t n=(size_t)(j->p-s);if(n>=cap)n=cap-1;memcpy(out,s,n);out[n]=0;}
    return true;
}
static bool jliteral(Json *j,const char *s){
    size_t n=strlen(s);
    if((size_t)(j->end-j->p)>=n&&!memcmp(j->p,s,n)){j->p+=n;return true;}
    return false;
}
static bool jskip(Json *j,int depth){
    jws(j);
    if(!j->ok||j->p>=j->end||depth>64){j->ok=false;return false;}
    char c=*j->p;
    if(c=='"')return jstring(j,NULL,0);
    if(c=='{'||c=='['){
        j->p++;char close=c=='{'?'}':']';
        if(jtake(j,close))return true;
        do{
            if(c=='{'){
                if(!jstring(j,NULL,0)||!jtake(j,':')){j->ok=false;return false;}
            }
            if(!jskip(j,depth+1))return false;
            if(jtake(j,close))return true;
        }while(jtake(j,','));
        j->ok=false;return false;
    }
    if(jliteral(j,"true")||jliteral(j,"false")||jliteral(j,"null"))return true;
    return jnumber(j,NULL,0);
}
static bool jpeek(Json *j,char c){jws(j);return j->p<j->end&&*j->p==c;}
static void jfield(Json *j,char *out,size_t cap){
    if(jpeek(j,'"'))jstring(j,out,cap);
    else {out[0]=0;jskip(j,1);}
}
/* The built-in font covers ASCII; transliterate common accented Latin letters. */
static void displayText(char *out,size_t cap,const char *s){
    static const char latin[]="AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    size_t n=0;
    while(*s&&n+1<cap){
        unsigned char c=(unsigned char)*s++;
        if(c<128){out[n++]=(char)(c<32?' ':c);continue;}
        unsigned u=0;int more=0;
        if((c&0xE0)==0xC0){u=c&31;more=1;}
        else if((c&0xF0)==0xE0){u=c&15;more=2;}
        else if((c&0xF8)==0xF0){u=c&7;more=3;}
        else {out[n++]='?';continue;}
        bool good=true;
        for(int i=0;i<more;i++){
            if(((unsigned char)*s&0xC0)!=0x80){good=false;break;}
            u=(u<<6)|((unsigned char)*s++&63);
        }
        if(!good){out[n++]='?';continue;}
        if(u>=0xC0&&u<=0xFF)out[n++]=latin[u-0xC0];
        else if(u==0x101)out[n++]='a';
        else if(u==0x113)out[n++]='e';
        else if(u==0x12B)out[n++]='i';
        else if(u==0x14D)out[n++]='o';
        else if(u==0x16B)out[n++]='u';
        else if(u==0x100)out[n++]='A';
        else if(u==0x112)out[n++]='E';
        else if(u==0x12A)out[n++]='I';
        else if(u==0x14C)out[n++]='O';
        else if(u==0x16A)out[n++]='U';
        else if(u==0x2018||u==0x2019)out[n++]='\'';
        else if(u==0x201C||u==0x201D)out[n++]='"';
        else if(u==0x2013||u==0x2014)out[n++]='-';
        else if(u==0xA0)out[n++]=' ';
        else if(u==0xFE0F||u==0x200D)continue;
        else if(u>=0x1F000)continue;
        else out[n++]='?';
    }
    if(cap)out[n]=0;
}
static bool validEntityId(const char *s){
    if(!*s)return false;
    for(;*s;s++)if(!(islower((unsigned char)*s)||isdigit((unsigned char)*s)||*s=='_'||*s=='.'))return false;
    return true;
}
static int favoriteIndex(const char *favorites,const char *id){
    int idx=0;const char *p=favorites;
    while(*p){
        while(*p&&(*p==','||isspace((unsigned char)*p)))p++;
        const char *s=p;
        while(*p&&*p!=','&&!isspace((unsigned char)*p))p++;
        size_t n=(size_t)(p-s);
        if(n){if(strlen(id)==n&&!strncmp(s,id,n))return idx;idx++;}
    }
    return -1;
}
static int compareEntities(const void *a,const void *b){
    const Entity *x=a,*y=b;
    if(x->domain!=y->domain)return x->domain-y->domain;
    int c=strcasecmp(x->name,y->name);
    return c?c:strcmp(x->id,y->id);
}
static bool parseEntities(const char *data,size_t len,const char *favorites,EntityList *out){
    Json j={data,data+len,true};
    EntityList l={0};
    if(!jtake(&j,'['))return false;
    if(!jtake(&j,']')){
        do{
            if(!jtake(&j,'{')){j.ok=false;break;}
            char id[160]={0},state[96]={0},name[256]={0};
            int brightness=-1;
            if(!jtake(&j,'}')){
                do{
                    char key[64];
                    if(!jstring(&j,key,sizeof key)||!jtake(&j,':')){j.ok=false;break;}
                    if(!strcmp(key,"entity_id"))jfield(&j,id,sizeof id);
                    else if(!strcmp(key,"state"))jfield(&j,state,sizeof state);
                    else if(!strcmp(key,"attributes")&&jtake(&j,'{')){
                        if(!jtake(&j,'}')){
                            do{
                                char ak[64];
                                if(!jstring(&j,ak,sizeof ak)||!jtake(&j,':')){j.ok=false;break;}
                                if(!strcmp(ak,"friendly_name"))jfield(&j,name,sizeof name);
                                else if(!strcmp(ak,"brightness")){
                                    jws(&j);
                                    if(j.p<j.end&&(isdigit((unsigned char)*j.p)||*j.p=='-')){
                                        char num[32];
                                        if(jnumber(&j,num,sizeof num)){
                                            double v=atof(num);
                                            if(v>=0&&v<=255)brightness=(int)(v*100.0/255.0+.5);
                                        }
                                    }else jskip(&j,2);
                                }else jskip(&j,2);
                            }while(j.ok&&jtake(&j,',')?true:(jtake(&j,'}')?false:(j.ok=false)));
                        }
                    }else jskip(&j,1);
                }while(j.ok&&jtake(&j,',')?true:(jtake(&j,'}')?false:(j.ok=false)));
            }
            if(!j.ok)break;
            int domain=-1;
            for(int d=0;d<3;d++){
                size_t n=strlen(domainNames[d]);
                if(!strncmp(id,domainNames[d],n)&&id[n]=='.'&&id[n+1])domain=d;
            }
            if(domain>=0&&strlen(id)<sizeof(((Entity*)0)->id)&&validEntityId(id)&&
               (!favorites||!*favorites||favoriteIndex(favorites,id)>=0)){
                if(l.count>=2048){j.ok=false;break;}
                if(l.count==l.cap){
                    int cap=l.cap?l.cap*2:32;
                    Entity *p=realloc(l.items,(size_t)cap*sizeof(Entity));
                    if(!p){j.ok=false;break;}
                    l.items=p;l.cap=cap;
                }
                Entity *e=&l.items[l.count++];
                memset(e,0,sizeof *e);
                copystr(e->id,sizeof e->id,id);
                displayText(e->state,sizeof e->state,state);
                if(name[0])displayText(e->name,sizeof e->name,name);
                if(!e->name[0]){
                    copystr(e->name,sizeof e->name,strchr(id,'.')+1);
                    for(char *q=e->name;*q;q++)if(*q=='_')*q=' ';
                    e->name[0]=(char)toupper((unsigned char)e->name[0]);
                }
                e->domain=domain;e->brightness=brightness;
            }
        }while(j.ok&&jtake(&j,',')?true:(jtake(&j,']')?false:(j.ok=false)));
    }
    jws(&j);
    if(!j.ok||j.p!=j.end){freeList(&l);return false;}
    if(l.count>1)qsort(l.items,(size_t)l.count,sizeof(Entity),compareEntities);
    if(favorites&&*favorites&&l.count>1){
        /* Stable insertion ordering by the user's optional favorites list. */
        for(int i=1;i<l.count;i++){
            Entity e=l.items[i];int ei=favoriteIndex(favorites,e.id),k=i;
            while(k>0&&favoriteIndex(favorites,l.items[k-1].id)>ei){l.items[k]=l.items[k-1];k--;}
            l.items[k]=e;
        }
    }
    freeList(out);*out=l;return true;
}

/* ---------- HTTP over TCP ---------- */
static atomic_bool netCancel;
typedef struct { char *data;size_t len,cap; } Buffer;
#define MAX_BODY (8u*1024u*1024u)
static bool bufAdd(Buffer *b,const void *data,size_t n,size_t limit){
    if(n>limit||b->len>limit-n)return false;
    size_t need=b->len+n+1;
    if(need>b->cap){
        size_t cap=b->cap?b->cap:4096;
        while(cap<need)cap*=2;
        char *p=realloc(b->data,cap);
        if(!p)return false;
        b->data=p;b->cap=cap;
    }
    if(n)memcpy(b->data+b->len,data,n);
    b->len+=n;b->data[b->len]=0;return true;
}
static bool retryable(int e){return e==EAGAIN||e==EWOULDBLOCK||e==EINTR||e==EINPROGRESS||e==EALREADY;}

/* Fallback for .local names when the console's DNS resolver does not support mDNS. */
static bool mdnsResolve(const char *host,struct in_addr *addr){
    size_t n=strlen(host);
    if(n<7||strcasecmp(host+n-6,".local"))return false;
    unsigned char q[512]={0};
    unsigned id=(unsigned)(clockMs()&0xFFFF);
    q[0]=(unsigned char)(id>>8);q[1]=(unsigned char)id;q[5]=1;
    size_t pos=12;const char *p=host;
    while(*p){
        const char *dot=strchr(p,'.');size_t l=dot?(size_t)(dot-p):strlen(p);
        if(!l||l>63||pos+l+6>=sizeof q)return false;
        q[pos++]=(unsigned char)l;memcpy(q+pos,p,l);pos+=l;
        if(!dot)break;
        p=dot+1;
    }
    q[pos++]=0;q[pos++]=0;q[pos++]=1;q[pos++]=0x80;q[pos++]=1;
    int fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if(fd<0)return false;
    struct sockaddr_in to;memset(&to,0,sizeof to);
    to.sin_family=AF_INET;to.sin_port=htons(5353);inet_pton(AF_INET,"224.0.0.251",&to.sin_addr);
    bool found=false;
    if(sendto(fd,q,pos,0,(struct sockaddr*)&to,sizeof to)==(ssize_t)pos){
        uint64_t end=clockMs()+1200;
        while(!found&&!atomic_load(&netCancel)&&clockMs()<end){
            struct pollfd pf={.fd=fd,.events=POLLIN};
            if(poll(&pf,1,100)<=0)continue;
            unsigned char r[1500];
            ssize_t got=recvfrom(fd,r,sizeof r,0,NULL,NULL);
            if(got<12)continue;
            size_t len=(size_t)got;
            if(!(r[2]&0x80))continue;
            unsigned qd=(unsigned)(r[4]<<8|r[5]),an=(unsigned)(r[6]<<8|r[7]);
            size_t o=12;bool ok=true;
            for(unsigned i=0;i<qd+an&&ok;i++){
                char name[256]={0};size_t nn=0,cur=o;bool jumped=false;
                for(int steps=0;;steps++){
                    if(steps>128||cur>=len){ok=false;break;}
                    unsigned c=r[cur];
                    if(!c){cur++;break;}
                    if((c&0xC0)==0xC0){
                        if(cur+1>=len){ok=false;break;}
                        size_t ptr=(size_t)((c&63)<<8|r[cur+1]);
                        if(!jumped)o=cur+2;
                        jumped=true;cur=ptr;continue;
                    }
                    if(c>63||cur+1+c>len||nn+c+2>=sizeof name){ok=false;break;}
                    if(nn)name[nn++]='.';
                    memcpy(name+nn,r+cur+1,c);nn+=c;name[nn]=0;cur+=1+c;
                }
                if(!ok)break;
                if(!jumped)o=cur;
                if(i<qd){if(o+4>len){ok=false;break;}o+=4;continue;}
                if(o+10>len)break;
                unsigned type=(unsigned)(r[o]<<8|r[o+1]),cl=(unsigned)((r[o+2]&127)<<8|r[o+3]);
                unsigned rd=(unsigned)(r[o+8]<<8|r[o+9]);o+=10;
                if(o+rd>len)break;
                if(type==1&&cl==1&&rd==4&&!strcasecmp(name,host)){
                    memcpy(addr,r+o,4);found=true;break;
                }
                o+=rd;
            }
        }
    }
    CLOSESOCK(fd);return found;
}

typedef struct {
    int status;
    Buffer body;
} Response;

typedef struct {
    Buffer headers;
    Response *res;
    bool headerDone,chunked,hasLength,done;
    size_t length;
    int chunkState;
    size_t chunkLeft,chunkLineLen;
    char chunkLine[128];
    bool trailerStart;
    size_t trailerLen;
    char error[160];
} HttpParser;

static bool httpFail(HttpParser *h,const char *msg){copystr(h->error,sizeof h->error,msg);return false;}
static bool parseHttpHeaders(HttpParser *h){
    char *s=h->headers.data;
    char *end=strstr(s,"\r\n");
    if(!end)return httpFail(h,"Invalid HTTP response.");
    if(strncmp(s,"HTTP/1.",7)||strlen(s)<12||s[8]!=' '||!isdigit((unsigned char)s[9])||
       !isdigit((unsigned char)s[10])||!isdigit((unsigned char)s[11]))
        return httpFail(h,"The server did not return HTTP.");
    h->res->status=(s[9]-'0')*100+(s[10]-'0')*10+(s[11]-'0');
    char *p=end+2;
    while(*p){
        char *e=strstr(p,"\r\n");
        if(!e)return httpFail(h,"Invalid HTTP headers.");
        if(e==p)break;
        *e=0;
        char *colon=strchr(p,':');
        if(!colon)return httpFail(h,"Invalid HTTP headers.");
        *colon=0;char *v=trim(colon+1);
        if(!strcasecmp(p,"Content-Length")){
            if(!*v)return httpFail(h,"Invalid HTTP content length.");
            size_t n=0;
            for(;*v;v++){
                if(!isdigit((unsigned char)*v))return httpFail(h,"Invalid HTTP content length.");
                n=n*10+(size_t)(*v-'0');
                if(n>MAX_BODY)return httpFail(h,"Home Assistant response is too large.");
            }
            if(h->hasLength&&h->length!=n)return httpFail(h,"Conflicting HTTP content lengths.");
            h->hasLength=true;h->length=n;
        }else if(!strcasecmp(p,"Transfer-Encoding")){
            if(strcasecmp(v,"chunked"))return httpFail(h,"Unsupported HTTP transfer encoding.");
            h->chunked=true;
        }else if(!strcasecmp(p,"Content-Encoding")&&strcasecmp(v,"identity")){
            return httpFail(h,"Unsupported compressed HTTP response.");
        }
        p=e+2;
    }
    h->headerDone=true;
    if(h->res->status==204||h->res->status==304){h->done=true;}
    else if(!h->chunked&&h->hasLength&&h->length==0)h->done=true;
    return true;
}
static bool addBody(HttpParser *h,const char *p,size_t n){
    if(!bufAdd(&h->res->body,p,n,MAX_BODY))return httpFail(h,"Response too large or not enough memory.");
    return true;
}
static bool httpFeed(HttpParser *h,const char *data,size_t n){
    size_t i=0;
    while(i<n&&!h->done){
        if(!h->headerDone){
            if(!bufAdd(&h->headers,data+i,1,16384))return httpFail(h,"HTTP headers are too large.");
            i++;
            size_t l=h->headers.len;
            if(l>=4&&!memcmp(h->headers.data+l-4,"\r\n\r\n",4)){
                if(!strncmp(h->headers.data,"HTTP/1.",7)&&l>=12&&h->headers.data[9]=='1'){
                    h->headers.len=0;h->headers.data[0]=0;continue;
                }
                if(!parseHttpHeaders(h))return false;
            }
            continue;
        }
        if(h->chunked){
            if(h->chunkState==1){
                size_t take=n-i;if(take>h->chunkLeft)take=h->chunkLeft;
                if(!addBody(h,data+i,take))return false;
                i+=take;h->chunkLeft-=take;
                if(!h->chunkLeft)h->chunkState=2;
                continue;
            }
            char c=data[i++];
            if(h->chunkState==0){
                if(c=='\n'){
                    size_t l=h->chunkLineLen;
                    if(!l||h->chunkLine[l-1]!='\r')return httpFail(h,"Invalid chunked HTTP response.");
                    h->chunkLine[l-1]=0;
                    char *semi=strchr(h->chunkLine,';');if(semi)*semi=0;
                    char *z=h->chunkLine;size_t size=0;
                    if(!*z)return httpFail(h,"Invalid HTTP chunk size.");
                    for(;*z;z++){
                        int v=hexval(*z);
                        if(v<0)return httpFail(h,"Invalid HTTP chunk size.");
                        size=size*16+(size_t)v;
                        if(size>MAX_BODY)return httpFail(h,"Home Assistant response is too large.");
                    }
                    h->chunkLeft=size;h->chunkLineLen=0;
                    if(size)h->chunkState=1;
                    else {h->chunkState=4;h->trailerStart=true;h->trailerLen=0;}
                }else{
                    if(h->chunkLineLen+1>=sizeof h->chunkLine)return httpFail(h,"Invalid HTTP chunk size.");
                    h->chunkLine[h->chunkLineLen++]=c;
                }
            }else if(h->chunkState==2){
                if(c!='\r')return httpFail(h,"Invalid HTTP chunk ending.");
                h->chunkState=3;
            }else if(h->chunkState==3){
                if(c!='\n')return httpFail(h,"Invalid HTTP chunk ending.");
                h->chunkState=0;
            }else if(h->chunkState==4){
                if(++h->trailerLen>16384)return httpFail(h,"HTTP trailers are too large.");
                if(c=='\n'){
                    if(h->trailerStart)h->done=true;
                    h->trailerStart=true;
                }else if(c!='\r')h->trailerStart=false;
            }
        }else{
            size_t take=n-i;
            if(h->hasLength){
                size_t left=h->length-h->res->body.len;
                if(take>left)take=left;
            }
            if(!addBody(h,data+i,take))return false;
            i+=take;
            if(h->hasLength&&h->res->body.len==h->length)h->done=true;
        }
    }
    return true;
}

static bool waitSocket(int fd,short events,uint64_t deadline,char *err,size_t en){
    for(;;){
        if(atomic_load(&netCancel)){copystr(err,en,"Request cancelled.");return false;}
        uint64_t now=clockMs();
        if(now>=deadline){copystr(err,en,"Home Assistant timed out. Check the host and Wi-Fi.");return false;}
        int wait=(int)(deadline-now);if(wait>100)wait=100;
        struct pollfd p={.fd=fd,.events=events};
        int r=poll(&p,1,wait);
        if(r>0)return true;
        if(r<0&&errno!=EINTR){copystr(err,en,"Network polling failed.");return false;}
    }
}

static bool httpRequest(const Config *c,const char *method,const char *path,const char *body,Response *res,char *err,size_t en){
    memset(res,0,sizeof *res);err[0]=0;
    struct sockaddr_in addr;memset(&addr,0,sizeof addr);
    addr.sin_family=AF_INET;addr.sin_port=htons((uint16_t)c->port);
    if(inet_pton(AF_INET,c->host,&addr.sin_addr)!=1){
        /* Prefer mDNS for .local names, then fall back to the system resolver. */
        bool resolved=mdnsResolve(c->host,&addr.sin_addr);
        if(!resolved&&!atomic_load(&netCancel)){
            struct hostent *he=gethostbyname(c->host);
            if(he&&he->h_addrtype==AF_INET&&he->h_addr_list&&he->h_addr_list[0]){
                memcpy(&addr.sin_addr,he->h_addr_list[0],sizeof addr.sin_addr);resolved=true;
            }
        }
        if(!resolved){copystr(err,en,"Host not found. Tap EDIT HOST and enter its local IP.");return false;}
    }
    if(atomic_load(&netCancel)){copystr(err,en,"Request cancelled.");return false;}
    int fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if(fd<0){copystr(err,en,"Could not open a network socket.");return false;}
    bool ok=false;
    HttpParser h;memset(&h,0,sizeof h);h.res=res;
    char *req=malloc(4096);
    uint64_t deadline=clockMs()+10000;
    if(!req){copystr(err,en,"Not enough memory.");goto finish;}
    if(fcntl(fd,F_SETFL,O_NONBLOCK)<0){copystr(err,en,"Could not configure the network socket.");goto finish;}
    if(connect(fd,(struct sockaddr*)&addr,sizeof addr)<0){
        if(!retryable(errno)){copystr(err,en,"Cannot connect. Check the host, port and Wi-Fi.");goto finish;}
        uint64_t cd=clockMs()+4000;
        if(!waitSocket(fd,POLLOUT,cd,err,en))goto finish;
        struct sockaddr_in peer;socklen_t pl=sizeof peer;
        if(getpeername(fd,(struct sockaddr*)&peer,&pl)<0){
            copystr(err,en,"Cannot connect. Check the host, port and Wi-Fi.");goto finish;
        }
    }
    int n;
    if(body)n=snprintf(req,4096,
        "%s %s HTTP/1.1\r\nHost: %s:%d\r\nAuthorization: Bearer %s\r\n"
        "Accept: application/json\r\nAccept-Encoding: identity\r\nConnection: close\r\n"
        "User-Agent: HA-Remote-3DS/1.0\r\nContent-Type: application/json\r\nContent-Length: %u\r\n\r\n%s",
        method,path,c->host,c->port,c->token,(unsigned)strlen(body),body);
    else n=snprintf(req,4096,
        "%s %s HTTP/1.1\r\nHost: %s:%d\r\nAuthorization: Bearer %s\r\n"
        "Accept: application/json\r\nAccept-Encoding: identity\r\nConnection: close\r\n"
        "User-Agent: HA-Remote-3DS/1.0\r\n\r\n",
        method,path,c->host,c->port,c->token);
    if(n<0||n>=4096){copystr(err,en,"Request is too large.");goto finish;}
    for(int sent=0;sent<n;){
        if(!waitSocket(fd,POLLOUT,deadline,err,en))goto finish;
        ssize_t w=send(fd,req+sent,(size_t)(n-sent),0);
        if(w>0)sent+=(int)w;
        else if(w<0&&retryable(errno))continue;
        else {copystr(err,en,"Could not send the request to Home Assistant.");goto finish;}
    }
    wipe(req,4096);
    while(!h.done){
        if(!waitSocket(fd,POLLIN,deadline,err,en))goto finish;
        char chunk[4096];
        ssize_t r=recv(fd,chunk,sizeof chunk,0);
        if(r>0){
            if(!httpFeed(&h,chunk,(size_t)r)){copystr(err,en,h.error);goto finish;}
        }else if(r==0){
            if(h.headerDone&&!h.chunked&&!h.hasLength){h.done=true;break;}
            copystr(err,en,"Connection closed before the response finished.");goto finish;
        }else if(!retryable(errno)){
            copystr(err,en,"Network error while reading from Home Assistant.");goto finish;
        }
    }
    if(!res->body.data&&!bufAdd(&res->body,"",0,MAX_BODY)){copystr(err,en,"Not enough memory.");goto finish;}
    int st=res->status;
    if(st>=200&&st<300)ok=true;
    else if(st==401||st==403)copystr(err,en,"Access denied. Check the token in config.txt.");
    else if(st>=300&&st<400)copystr(err,en,"Server redirected the request. Use its direct HTTP address.");
    else if(st==404)copystr(err,en,"Not found. Check the address and Home Assistant entity.");
    else snprintf(err,en,"Home Assistant returned HTTP %d.",st);
finish:
    CLOSESOCK(fd);
    if(req){wipe(req,4096);free(req);}
    free(h.headers.data);
    return ok;
}
static void freeResponse(Response *r){free(r->body.data);memset(r,0,sizeof *r);}
static bool fetchEntities(const Config *c,EntityList *out,char *err,size_t en){
    Response r;
    bool ok=httpRequest(c,"GET","/api/states",NULL,&r,err,en);
    if(ok&&!parseEntities(r.body.data,r.body.len,c->favorites,out)){
        copystr(err,en,"Could not read the entity list from Home Assistant.");ok=false;
    }
    freeResponse(&r);return ok;
}
static bool activateEntity(const Config *c,const Entity *e,char *err,size_t en){
    if(e->domain<0||e->domain>2||!validEntityId(e->id)){copystr(err,en,"Invalid entity.");return false;}
    if(unavailable(e)){copystr(err,en,"This device is currently unavailable.");return false;}
    char path[96],body[192];
    FMT(path,"/api/services/%s/%s",domainNames[e->domain],e->domain==D_SCENE?"turn_on":"toggle");
    FMT(body,"{\"entity_id\":\"%s\"}",e->id);
    Response r;
    bool ok=httpRequest(c,"POST",path,body,&r,err,en);
    freeResponse(&r);return ok;
}

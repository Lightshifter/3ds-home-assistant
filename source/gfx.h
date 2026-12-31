#pragma once
#include "fonts.h"
typedef uint32_t Color;
#define BG       0x111827
#define HEADER   0x0D1420
#define PANEL    0x1C2738
#define PANEL2   0x243247
#define BORDER   0x34445A
#define WHITE    0xF3F7FC
#define MUTED    0xB0BFD0
#define DIM      0x8293A8
#define HA       0x18BCF2
#define GOLD     0xFFC857
#define CORAL    0xFF7B7B
#define GREEN    0x45D6A0
#define PURPLE   0xB9A0FF
typedef struct { int w; Color px[400*240]; } Canvas;
static Canvas top = { .w=400 }, bottom = { .w=320 };
static int clampi(int v,int a,int b){return v<a?a:(v>b?b:v);}
static float clampf(float v,float a,float b){return v<a?a:(v>b?b:v);}
static Color mix(Color a,Color b,int alpha){
    if(alpha<=0)return a;
    if(alpha>=255)return b;
    int r=(((a>>16)&255)*(255-alpha)+((b>>16)&255)*alpha+127)/255;
    int g=(((a>>8)&255)*(255-alpha)+((b>>8)&255)*alpha+127)/255;
    int bl=((a&255)*(255-alpha)+(b&255)*alpha+127)/255;
    return (Color)((r<<16)|(g<<8)|bl);
}
static void blend(Canvas *c,int x,int y,Color col,int a){
    if(x<0||y<0||x>=c->w||y>=240)return;
    Color *p=&c->px[y*400+x];
    *p=mix(*p,col,a);
}
static void rect(Canvas *c,int x,int y,int w,int h,Color col){
    int x0=clampi(x,0,c->w),x1=clampi(x+w,0,c->w);
    int y0=clampi(y,0,240),y1=clampi(y+h,0,240);
    for(int j=y0;j<y1;j++)for(int i=x0;i<x1;i++)c->px[j*400+i]=col;
}
static void roundrect(Canvas *c,int x,int y,int w,int h,int r,Color col){
    if(w<=0||h<=0)return;
    if(r*2>w)r=w/2;
    if(r*2>h)r=h/2;
    for(int j=0;j<h;j++)for(int i=0;i<w;i++){
        float dx=0,dy=0;
        if(i<r)dx=r-(i+.5f);else if(i>=w-r)dx=i+.5f-(w-r);
        if(j<r)dy=r-(j+.5f);else if(j>=h-r)dy=j+.5f-(h-r);
        if(dx==0&&dy==0)blend(c,x+i,y+j,col,255);
        else {
            float dist=sqrtf(dx*dx+dy*dy);
            float cov=clampf(r-dist+.5f,0,1);
            if(cov>0)blend(c,x+i,y+j,col,(int)(cov*255));
        }
    }
}
static const Glyph *glyph(int f,unsigned char ch){
    if(ch<32||ch>126)ch='?';
    return &fonts[f].glyphs[ch-32];
}
static int textw(int f,const char *s){
    int w=0;for(;*s;s++)w+=glyph(f,(unsigned char)*s)->advance;return w;
}
/* y is the top of capital letters, giving consistent visual alignment. */
static void text(Canvas *c,int f,int x,int y,Color col,const char *s){
    int baseline=y-glyph(f,'H')->y;
    for(;*s;s++){
        const Glyph *g=glyph(f,(unsigned char)*s);
        for(int j=0;j<g->h;j++)for(int i=0;i<g->w;i++){
            int a=font_pixels[g->offset+j*g->w+i];
            if(a)blend(c,x+g->x+i,baseline+g->y+j,col,a);
        }
        x+=g->advance;
    }
}
static void right(Canvas *c,int f,int x,int y,Color col,const char *s){text(c,f,x-textw(f,s),y,col,s);}
static void center(Canvas *c,int f,int x,int y,Color col,const char *s){text(c,f,x-textw(f,s)/2,y,col,s);}

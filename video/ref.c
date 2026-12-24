/* Draws captured arcade video memory the way MAME's psikyosh driver does, and reports what is used.
 * ref gfx.bin dump.vram out.rgb [first count]      (records of 86784 bytes, longwords little-endian)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
#define REC (0x10000+0x5000+0x200+0x100)
static u8 *gfx; static u32 ram[REC/4]; static u32 *spr=ram,*pal=ram+0x4000,*zoomr=ram+0x5400,*regs;
static u8 img[240][320][3]; static u16 zb[240][320];
static int bits6(int v){return v<<2|v>>4;}
static int atab(int p){return p<0xC0?255:bits6(0x3F-(p-0xC0));}
static void put(int x,int y,u32 c,int a){
    int s[3]={c>>16&255,c>>8&255,c&255};
    for(int i=0;i<3;i++) img[y][x][i]= a==255? s[i] : (s[i]*a+img[y][x][i]*(256-a))>>8;
}
static u32 colour(int i){return pal[i]>>8;}
static int texel(u32 t,int d,int x,int y){
    u32 o=d? t*256+y*16+x : t*128+y*8+x/2;
    if(o>=0x3000000) return 0;
    return d? gfx[o] : x&1? gfx[o]&15 : gfx[o]>>4;
}
static void sprites(int pri,int fr){
    const u32 *v=regs;
    for(int i=0;i<0x400;i++){
        u32 w=spr[0x3800/4+i/2]>>(i&1?0:16)&0xFFFF; const u32 *s=spr+(w&0x3FF)*4;
        int y0=(int)(s[0]<<6)>>22,x0=(int)(s[0]<<22)>>22,h=(s[1]>>24&15)+1,wd=(s[1]>>8&15)+1;
        int bp=s[1]>>12&3, p=(v[2]>>(28-4*bp))&15;
        if(p==pri){
            int zi=s[1]>>16&255,zj=s[1]&255; u32 zy=zoomr[zi/2]>>(zi&1?0:16)&0xFFFF,zx=zoomr[zj/2]>>(zj&1?0:16)&0xFFFF;
            int al=s[2]>>20&7,av=v[al/4]>>(24-8*(al&3))&255,a=av&0x80?-1:bits6(0x3F-(av&0x3F)),d=s[2]>>23&1;
            int c=(s[2]>>24)*16; u32 t=s[2]&0x7FFFF;
            if(zx&&zy){
                int H=(int)(((long)h*16<<20)/zy+0x200)>>10,W=(int)(((long)wd*16<<20)/zx+0x200)>>10;
                printf("S %d %d %d %d %d %d %d %x %d %d %d %d %d %x %d%d\n",fr,i,x0,y0,wd,h,d,t,W,H,a,p,s[1]>>28&3,c/16,s[1]>>15&1,s[1]>>31);
                for(int y=0;y<H;y++)for(int x=0;x<W;x++){
                    int X=x0+x,Y=y0+y; if(X<0||X>319||Y<0||Y>239)continue;
                    int u=(s[1]>>15&1?W-1-x:x)*zx>>10,q=(s[1]>>31?H-1-y:y)*zy>>10; if(u>=wd*16||q>=h*16)continue;
                    int k=texel(t+(q/16)*wd+u/16,d,u&15,q&15);
                    if(!k||i<zb[Y][X])continue;
                    put(X,Y,colour((c+k)%0x1400),a<0?atab(k):a); zb[Y][X]=i;
                }
            }
        }
        if(w&0x4000)break;
    }
}
static void layers(int pri,int fr){
    const u32 *v=regs;
    for(int l=0;l<4;l++){
        int en=v[7]>>(12-4*l)&15; if(!(en&8))continue;
        int lb=v[6]>>(24-8*l)&255, big=en&1, d=en>>2&1; int b=lb&0x7F; if(b>31)continue;
        for(int y=0;y<240;y++){
            int r=(lb&0x80?y:0xFC+l)&255; u32 sc=spr[b*0x200+r],pz=spr[b*0x200+0x100+r];
            if((int)(pz>>24)!=pri)continue;
            if(y==0||!(lb&0x80)&&0) printf("B %d %d en%x lb%x sc%08x pz%08x\n",fr,l,en,lb,sc,pz);
            int tb=pz&255; if(tb<10||tb>31)continue;
            int sx=sc&0x1FF,sy=sc>>16&0x1FF,z=64*0x400/((pz>>16&255)+64),am=pz>>15&1,a=bits6(0x3F-(pz>>8&0x3F));
            int yy=(y-sy)&(big?511:255);
            for(int x=0;x<320;x++){
                int xx=((x*z>>10)-sx)&511; u32 t=spr[((tb+(yy>>8))&31)*0x200+((yy&255)>>4)*32+(xx>>4)];
                int k=texel(t&0x7FFFF,d,xx&15,yy&15); if(!k)continue;
                int c=d? ((t>>28)*256+((t>>24&15)<<4)+k)&0xFFF : ((t>>24)*16+k)&0xFFF;
                put(x,y,colour(c),am?atab(k):a);
            }
        }
    }
}
int main(int c,char**v){
    FILE*f=fopen(v[1],"rb"); gfx=malloc(0x3000000); if(fread(gfx,1,0x3000000,f)!=0x3000000)return 1; fclose(f);
    f=fopen(v[2],"rb"); FILE*o=fopen(v[3],"wb"); regs=ram+0x5480+0x38;
    int a=c>4?atoi(v[4]):0,n=c>5?atoi(v[5]):1<<30; fseek(f,(long)a*REC,SEEK_SET);
    for(int fr=a;fr<a+n&&fread(ram,1,REC,f)==REC;fr++){
        memset(zb,0,sizeof zb);
        int b=regs[7]>>24; if(b>31)b=8;
        printf("F %d",fr); for(int i=0;i<8;i++)printf(" %08x",regs[i]); puts("");
        for(int y=0;y<240;y++)for(int x=0;x<320;x++){u32 l=spr[b*0x200+y]>>8; img[y][x][0]=l>>16;img[y][x][1]=l>>8;img[y][x][2]=l;}
        for(int p=0;p<8;p++){ sprites(p,fr); layers(p,fr);
            if((int)(regs[2]&15)==p) for(int y=0;y<240;y++){u32 q=spr[b*0x200+0x100+y]; int m=q&0x80?255:(q&0x7F)*2;
                if(y==0||y==120) printf("L %d pre%08x post%08x p%d\n",fr,spr[b*0x200+y],q,p);
                if(m)for(int x=0;x<320;x++)put(x,y,q>>8,m);} }
        fwrite(img,1,sizeof img,o);
    }
}

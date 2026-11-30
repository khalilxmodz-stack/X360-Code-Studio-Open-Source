#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/splash.h"
#include "xsdk/text.h"

#define LINES 24
#define COLS 96
static char code[LINES][COLS];
static unsigned count=1, line=0, col=0, keyrow=0;
static bool keyboard=false;
static const char *keys[]={"abcdefghij","klmnopqrst","uvwxyz0123","456789_+-","{}[]();:#","<>/*&%!?=","., \"'\t"};
static const uint32_t white=0xFFE5E7EB, muted=0xFF9CA3AF, blue=0xFF60A5FA, bg=0xFF111827;
static void add(char c){unsigned n=strlen(code[line]); if(n+1>=COLS||col>n)return; for(unsigned i=n;i>col;i--)code[line][i]=code[line][i-1];code[line][col++]=c;code[line][n+1]=0;}
static void erase(void){if(col){unsigned n=strlen(code[line]);for(unsigned i=col-1;i<n;i++)code[line][i]=code[line][i+1];col--;}else if(line&&count>1){unsigned n=strlen(code[line-1]);strcat(code[line-1],code[line]);line--;col=n;for(unsigned i=line+1;i<count;i++)strcpy(code[i-1],code[i]);code[--count][0]=0;}}
static void newline(void){if(count>=LINES)return;unsigned n=strlen(code[line]);strcpy(code[count],code[line]+col);code[line][col]=0;for(unsigned i=count;i>line+1;i--)strcpy(code[i],code[i-1]);count++;line++;col=0;(void)n;}
static bool is_kw(const char *s){const char *k[]={"int","void","char","float","double","bool","return","if","else","while","for","break","continue","struct","const","static","unsigned","true","false",0};for(unsigned j=0;k[j];j++)if(!strcmp(s,k[j]))return true;return false;}
static void render(uint32_t w,uint32_t h){(void)h;xsdk_text_draw(24,16,1,white,"X360 CODE STUDIO");xsdk_text_draw(24,40,1,muted,"File   Edit   View   Project");xsdk_text_draw(24,70,1,blue,"EXPLORER");xsdk_text_draw(24,96,1,white,"> main.cpp");xsdk_text_draw(24,122,1,muted,"X: New file");xsdk_text_draw(24,146,1,muted,"Y: New folder");xsdk_text_draw(280,70,1,blue,"main.cpp  | C++");char buf[120];for(unsigned i=0;i<count&&i<LINES;i++){snprintf(buf,sizeof buf,"%2u",i+1);xsdk_text_draw(280,100+i*22,1,muted,buf);const char *s=code[i];int px=316;unsigned j=0;while(s[j]){if(s[j]=='/'&&s[j+1]=='/'){xsdk_text_draw(px,100+i*22,1,0xFF6B7280,s+j);break;}if(s[j]=='"'||s[j]=='\\'){unsigned k=j+1;while(s[k]&&s[k]!=s[j])k++;if(s[k])k++;char t[COLS];unsigned n=k-j;if(n>=COLS)n=COLS-1;memcpy(t,s+j,n);t[n]=0;xsdk_text_draw(px,100+i*22,1,0xFFFBBF24,t);px+=n*10;j=k;continue;}if((s[j]>='a'&&s[j]<='z')||(s[j]>='A'&&s[j]<='Z')||(s[j]>='0'&&s[j]<='9')||s[j]=='_'){unsigned k=j;while((s[k]>='a'&&s[k]<='z')||(s[k]>='A'&&s[k]<='Z')||(s[k]>='0'&&s[k]<='9')||s[k]=='_')k++;char t[COLS];unsigned n=k-j;if(n>=COLS)n=COLS-1;memcpy(t,s+j,n);t[n]=0;uint32_t color=(t[0]>='0'&&t[0]<='9')?0xFF22D3EE:(is_kw(t)?0xFFC084FC:white);xsdk_text_draw(px,100+i*22,1,color,t);px+=n*10;j=k;continue;}char t[2]={s[j],0};xsdk_text_draw(px,100+i*22,1,white,t);px+=10;j++;}}snprintf(buf,sizeof buf,"Ln %u Col %u",line+1,col+1);xsdk_text_draw(w-180,16,1,muted,buf);xsdk_text_draw(24,680,1,muted,"A keyboard  B erase  X newline  BACK exit");if(keyboard){xsdk_text_draw(280,540,1,blue,"Controller keyboard (X insert, Y newline)");for(unsigned r=0;r<7;r++){snprintf(buf,sizeof buf,"%c %s",r==keyrow?'>':' ',keys[r]);xsdk_text_draw(280,568+r*22,1,r==keyrow?white:muted,buf);}xsdk_text_draw(280,730,1,muted,"D-pad rows  X insert  B erase  A close");}}
static void run(uint32_t w,uint32_t h){uint16_t prev=0;for(;;){INPUT_STATE in={0};if(XamInputGetState(0,0,&in)!=ERROR_SUCCESS)in=(INPUT_STATE){0};uint16_t b=in.gamepad.buttons,p=b&~prev;prev=b;if(p&INPUT_GAMEPAD_BACK)break;if(p&INPUT_GAMEPAD_A)keyboard=!keyboard;if(keyboard){if(p&INPUT_GAMEPAD_DPAD_UP)keyrow=(keyrow+6)%7;if(p&INPUT_GAMEPAD_DPAD_DOWN)keyrow=(keyrow+1)%7;if(p&INPUT_GAMEPAD_X)add(keys[keyrow][0]);if(p&INPUT_GAMEPAD_Y)newline();if(p&INPUT_GAMEPAD_B)erase();}else{if(p&INPUT_GAMEPAD_DPAD_UP)line=line?line-1:0;if(p&INPUT_GAMEPAD_DPAD_DOWN)line=line+1<count?line+1:line;if(p&INPUT_GAMEPAD_DPAD_LEFT)col=col?col-1:0;if(p&INPUT_GAMEPAD_DPAD_RIGHT){unsigned n=strlen(code[line]);col=col<n?col+1:n;}if(p&INPUT_GAMEPAD_B)erase();if(p&INPUT_GAMEPAD_X)newline();}uint32_t addr=0;NTSTATUS s=xsdk_present_begin(&addr,5000);if(!NT_SUCCESS(s))break;xsdk_gpu_set_target(w,h);render(w,h);xsdk_gpu_resolve(addr,w,h,bg);xsdk_present_end();}}
int main(void){(void)xsdk_splash_show(1000);NTSTATUS s=xsdk_gpu_open();if(!NT_SUCCESS(s))return 1;uint32_t w=0,h=0;s=xsdk_present_open(XSDK_DISPLAY_720P,2,1,&w,&h);if(!NT_SUCCESS(s)){xsdk_gpu_close();return 1;}s=xsdk_text_open();if(!NT_SUCCESS(s)){xsdk_present_close();xsdk_gpu_close();return 1;}run(w,h);xsdk_text_close();xsdk_present_close();xsdk_gpu_close();return 0;}

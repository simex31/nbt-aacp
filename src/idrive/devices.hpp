// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
//
// devices.hpp - the devices of Settings > Connections (owner 2026-12-21): which USB devices CarPlay / Android Auto
// are used with. For both that show the menu (the plugin, the web server). This build is wired only: the Bluetooth
// phone list of the wireless page is gone; "Reset" still removes <package>/bt/ that an older install left.
//   USB: <package>/usb/<id> is a device native_service has seen (line 1 its name, line 2 "iphone" / "android" or
//     nothing; only native_service writes it); <id> is its USB serial ([A-Za-z0-9._-], at most 64). <id>.on beside
//     it: use it over USB, the menu's file. "Manage USB devices" forgets the marked ones (both files); the marks are
//     in RAM (kForgetMark + id), so the plugin and the web page see the same ones.
// No STL (the plugin is built without exceptions). Host-tested (test_devices_host.cpp).
#ifndef NBT_DEVICES_HPP
#define NBT_DEVICES_HPP

#include "settings.hpp"

namespace devices {

const int kMaxUsb=32;
const char* const kForgetMark="/fs/ram3/bcl-usb-forget.";
struct Usb { char id[68]; char name[64]; char kind[12]; bool on, forget; };

inline bool idChar(char c) { return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-'; }
inline bool ends(const char* s,const char* tail) { const size_t n=strlen(s),t=strlen(tail);return n>=t&&!strcmp(s+n-t,tail); }
// a device's file name (not its ".on", not a ".tmp" being written)
inline bool goodId(const char* s) {
    const size_t n=strlen(s);
    if(!n||n>64||s[0]=='.'||ends(s,".on")||ends(s,".tmp"))return false;
    for(size_t i=0;i<n;++i)if(!idChar(s[i]))return false;
    return true;
}
inline void usbPath(const char* id,const char* suffix,char* out,size_t size) { snprintf(out,size,"%s%susb/%s%s",settings::g_top,settings::kPkgDir,id,suffix); }
inline void markPath(const char* id,char* out,size_t size) { snprintf(out,size,"%s%s%s",settings::g_top,kForgetMark,id); }
inline void fileSet(const char* path,bool there) {
    if(!there){unlink(path);return;}
    const int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd>=0)close(fd);
}
// a line of text without its end and without control characters, cut to the buffer on a character's boundary
inline void cleanLine(const char* from,size_t n,char* out,size_t size) {
    size_t o=0,i=0;
    for(;i<n&&from[i]&&from[i]!='\n'&&from[i]!='\r';++i){
        if((unsigned char)from[i]<0x20)continue;
        if(o+1>=size)break;
        out[o++]=from[i];
    }
    if(i<n&&from[i]&&from[i]!='\n'&&from[i]!='\r'){   // cut: the last character goes whole (it may be cut in two)
        while(o>0&&((unsigned char)out[o-1]&0xC0)==0x80)--o;
        if(o>0&&(unsigned char)out[o-1]>=0xC0)--o;
    }
    while(o>0&&out[o-1]==' ')--o;
    out[o]=0;
}

// the learned USB devices, by their id; returns how many (at most max)
inline int usbList(Usb* out,int max) {
    char dir[160],path[260];
    snprintf(dir,sizeof(dir),"%s%susb",settings::g_top,settings::kPkgDir);
    DIR* d=opendir(dir);
    if(!d)return 0;
    int n=0;
    struct dirent* e;
    while((e=readdir(d))!=0&&n<max){
        if(!goodId(e->d_name))continue;
        Usb u;memset(&u,0,sizeof(u));
        memcpy(u.id,e->d_name,strlen(e->d_name));   // at most 64 (goodId)
        usbPath(u.id,"",path,sizeof(path));
        struct stat st;
        if(stat(path,&st)!=0||!S_ISREG(st.st_mode))continue;
        char b[200]={0};
        const int fd=open(path,O_RDONLY);
        const int got=fd>=0?(int)read(fd,b,sizeof(b)-1):0;
        if(fd>=0)close(fd);
        b[got>0?got:0]=0;
        cleanLine(b,sizeof(b),u.name,sizeof(u.name));
        const char* second=strchr(b,'\n');
        if(second)cleanLine(second+1,strlen(second+1),u.kind,sizeof(u.kind));
        usbPath(u.id,".on",path,sizeof(path));u.on=access(path,F_OK)==0;
        markPath(u.id,path,sizeof(path));u.forget=access(path,F_OK)==0;
        int at=n++;
        while(at>0&&strcmp(out[at-1].id,u.id)>0){out[at]=out[at-1];--at;}
        out[at]=u;
    }
    closedir(d);
    return n;
}
inline void usbSet(const char* id,bool on) { char p[260];if(!goodId(id))return;usbPath(id,".on",p,sizeof(p));fileSet(p,on); }
inline void usbMark(const char* id,bool forget) { char p[260];if(!goodId(id))return;markPath(id,p,sizeof(p));fileSet(p,forget); }
// "Manage USB devices": no mark left (the page opens, or its OK was done)
inline void usbMarksClear() {
    Usb u[kMaxUsb];
    const int n=usbList(u,kMaxUsb);
    for(int i=0;i<n;++i)if(u[i].forget)usbMark(u[i].id,false);
}
// its OK: the marked devices are forgotten (the device's file and its ".on"); returns how many
inline int usbForgetMarked() {
    Usb u[kMaxUsb];
    const int n=usbList(u,kMaxUsb);
    int gone=0;
    for(int i=0;i<n;++i)if(u[i].forget){
        char p[260];
        usbPath(u[i].id,".on",p,sizeof(p));unlink(p);
        usbPath(u[i].id,"",p,sizeof(p));unlink(p);
        usbMark(u[i].id,false);
        ++gone;
    }
    return gone;
}
// "name (serial)", always with the serial (whole up to 12 characters, else its last 8); no name: by its kind. The
// name at most 24 characters, so the row keeps its serial.
inline void usbLabel(const Usb& u,char* out,size_t size) {
    const size_t l=strlen(u.id);
    const char* serial=l>12?u.id+l-8:u.id;
    char name[64];
    snprintf(name,sizeof(name),"%s",u.name[0]?u.name:!strcmp(u.kind,"iphone")?"iPhone":!strcmp(u.kind,"android")?"Android phone":"USB device");
    size_t chars=0,i=0;
    for(;name[i];++i)if(((unsigned char)name[i]&0xC0)!=0x80&&++chars>24)break;
    name[i]=0;
    snprintf(out,size,"%s (%s)",name,serial);
}

// a push on a row of the USB list (mark: of "Manage USB devices"): its tick turned; false: no such row
inline bool usbRowPush(int row,bool mark) {
    Usb u[kMaxUsb];
    const int n=usbList(u,kMaxUsb);
    if(row<0||row>=n)return false;
    if(mark)usbMark(u[row].id,!u[row].forget); else usbSet(u[row].id,!u[row].on);
    return true;
}
// "Reset": no device is used any more (the learned devices stay); an older install's <package>/bt/ goes too
inline void untickAll() {
    Usb u[kMaxUsb];
    const int n=usbList(u,kMaxUsb);
    for(int i=0;i<n;++i){if(u[i].on)usbSet(u[i].id,false);if(u[i].forget)usbMark(u[i].id,false);}
    char dir[160],path[420];
    snprintf(dir,sizeof(dir),"%s%sbt",settings::g_top,settings::kPkgDir);
    DIR* d=opendir(dir);
    if(!d)return;
    struct dirent* e;
    while((e=readdir(d))!=0)if(ends(e->d_name,".on")){snprintf(path,sizeof(path),"%s/%s",dir,e->d_name);unlink(path);}
    closedir(d);
    rmdir(dir);
}
// UTF-8 to UTF-16, a list cell's text; past 0xFFFF (emoji) a space, as BMW's own convertUTF8StringToWString
inline const unsigned short* utf16(const char* utf8,unsigned short* out,size_t size) {
    size_t o=0;
    for(const unsigned char* p=(const unsigned char*)utf8;*p&&o+1<size;){
        unsigned c=*p++;
        if(c>=0xC0){
            const int more=c>=0xF0?3:c>=0xE0?2:1;
            c&=more==1?0x1F:more==2?0x0F:0x07;
            for(int i=0;i<more&&(*p&0xC0)==0x80;++i)c=c<<6|(*p++&0x3F);
        }else if(c>=0x80)c=' ';
        out[o++]=(unsigned short)(c<0x10000?c:' ');
    }
    out[o]=0;
    return out;
}

}   // namespace devices
#endif

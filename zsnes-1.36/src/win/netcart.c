/* Reliable, pull-driven cartridge delivery. A peer can only request the cartridge
   selected in the local file chooser. Received cartridges never acquire a disk handle. */
#include "netplat.h"
#ifdef ZSNES_139N
#include "netcrypt.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef NET_POSIX
#include <limits.h>
#include <sys/stat.h>
#define MAX_PATH PATH_MAX
#endif

#define CART_LIMIT (8u*1024*1024+512)
#define BLOCK 1024
#define DIRECT_WINDOW 8
extern unsigned char RomTransfer, PublicConnected, RemoteCommand, ClientPlayed;
extern void CartSend(const unsigned char *, unsigned);
extern int LoadZipROM(const char *,unsigned char *,unsigned);
extern int OpenGzipROM(FILE *, unsigned char **,unsigned *);
unsigned char CartPeer, CartWire[10+BLOCK];
int CartProgress=-1;
unsigned char CartSending;
static NetMillis progress_at;
static int require_local;
static int capable, remote_on, last_pref=-1, missing;
static char selected[MAX_PATH], expected[MAX_PATH], stored[MAX_PATH];
static unsigned char *upload, *partial, *image;
static unsigned size, received, wanted, requested, image_size;

static int transferable_file(const char *name) {
    static const char *const extensions[]={
        ".sfc", ".smc", ".swc", ".fig", ".zip", ".gz", ".gd3", ".gd7",
        ".dx2", ".mgd", ".048", ".058", ".bin", ".ufo", ".usa", ".jap",
        ".eur", ".078", NULL
    };
    const char *ext=strrchr(name,'.');
    unsigned i;
    for (i=0; ext && extensions[i]; ++i)
        if (!_stricmp(ext,extensions[i])) return 1;
    return 0;
}

static int absolute_path(const char *name,char *path) {
#ifdef __DJGPP__
    if (strlen(name)>=MAX_PATH) return 0;
    _fixpath(name,path);
    return 1;
#elif defined(__LINUX__)
    size_t length=strlen(name), prefix=0;
    if (name[0]!='/') {
        if (!getcwd(path,MAX_PATH)) return 0;
        prefix=strlen(path);
        if (path[prefix-1]!='/') {
            if (prefix+1>=MAX_PATH) return 0;
            path[prefix++]='/';
        }
        while (!strncmp(name,"./",2)) {name+=2;length-=2;}
    }
    if (prefix+length>=MAX_PATH) return 0;
    memcpy(path+prefix,name,length+1);
    return 1;
#else
    DWORD n=GetFullPathNameA(name,MAX_PATH,path,NULL);
    return n>0 && n<MAX_PATH;
#endif
}

static int same_path(const char *a,const char *b) {
#ifdef __LINUX__
    return !strcmp(a,b);
#else
    return !_stricmp(a,b);
#endif
}

static int cartridge_path(const char *name,char *path) {
    const unsigned char *c=(const unsigned char *)name;
    size_t length=strlen(name);
    if (!length || length>127 || !strcmp(name,".") || !strcmp(name,"..") ||
        strpbrk(name,"/\\:<>|*?\"")) return 0;
    for (; *c; ++c)
        if (*c<32 || *c==127) return 0;
    return absolute_path(name,path);
}

static int local_cartridge(const char *path) {
#ifdef NET_POSIX
    struct stat info;
    return !stat(path,&info) && S_ISREG(info.st_mode) && info.st_size>0;
#else
    WIN32_FIND_DATAA file;
    HANDLE found=FindFirstFileA(path,&file);
    if (found==INVALID_HANDLE_VALUE) return 0;
    FindClose(found);
    return !(file.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
           (file.nFileSizeHigh || file.nFileSizeLow);
#endif
}

static int matches_image(const char *path) {
    char full[MAX_PATH];
    return image && absolute_path(path,full) && same_path(full,stored);
}

void CartAdmissionPolicy(int enforce) {require_local=enforce;}
void CartCheckJoin(const char *name,int transfer) {
    unsigned char reply[2]={'J',0};
    char path[MAX_PATH];
    if (!PublicConnected || !require_local) return;
    if (cartridge_path(name,path)) {
        reply[1]=matches_image(path) || local_cartridge(path) ||
                 (transfer && RomTransfer==1 && transferable_file(name));
    }
    CartSend(reply,2);
}

unsigned CartOpen(const char *path,unsigned char **out) {
    if (!matches_image(path)) return 0;
    *out=malloc(image_size);
    if (!*out) return 0;
    memcpy(*out,image,image_size);
    return image_size;
}
int CartCopy(const char *path,unsigned char *out,unsigned cap) {
    if (!matches_image(path) || image_size>cap) return -1;
    memcpy(out,image,image_size);
    return image_size;
}

void CartSelect(const char *name) {
    CartProgress=-1;
    selected[0]=0;
    free(upload); upload=NULL; size=0;
    if (transferable_file(name) && cartridge_path(name,selected)) { extern void DirectCreateIntent(void); DirectCreateIntent(); }
}
void CartExpect(const char *name) {
    missing=0;
    free(partial); partial=NULL; received=wanted=requested=0;
    expected[0]=0;
    if (transferable_file(name)) cartridge_path(name,expected);
    if (!same_path(expected,selected)) CartSelect("");
}
static int open_selected(void) {
    FILE *f;
    int result;
    long n;
    if (!*selected) return 0;
    if ((size=CartOpen(selected,&upload))!=0) return 1;
    if (!local_cartridge(selected)) return 0;
    if (!_stricmp(strrchr(selected,'.'),".zip")) {
        if (!(upload=malloc(CART_LIMIT))) return 0;
        result=LoadZipROM(selected,upload,CART_LIMIT);
        if (result>0) {size=result; return 1;}
    } else if ((f=fopen(selected,"rb"))!=NULL) {
        result=OpenGzipROM(f,&upload,&size);
        if (result==1) {fclose(f); return 1;}
        if (!result && !fseek(f,0,SEEK_END) && (n=ftell(f))>0 && n<=CART_LIMIT &&
            !fseek(f,0,SEEK_SET) && (upload=malloc(n))!=NULL && fread(upload,1,n,f)==(size_t)n) {
            size=n; fclose(f); return 1;
        }
        fclose(f);
    }
    free(upload); upload=NULL; size=0;
    return 0;
}
static unsigned get32(const unsigned char *p) {
    unsigned n; memcpy(&n,p,4); return n;
}
static void request(unsigned offset) {
    unsigned char q[6]={'Q',0};
    memcpy(q+2,&offset,4); CartSend(q,sizeof(q));
}
void CartCaps(void) {
    unsigned char caps[2]={'C',RomTransfer==1};
    static const unsigned char played='Y';
    static const unsigned char checkpoint='O';
    capable=1;
    last_pref=caps[1];
    CartSend(caps,sizeof(caps));
#ifdef ZSNES_139N
    if (PublicConnected) NetCryptoAdvertise();
#endif
    if (PublicConnected) CartSend(&checkpoint,1);
    if (PublicConnected && ClientPlayed) CartSend(&played,1);
}
void CartPoll(void) {
    if (capable && last_pref!=(RomTransfer==1)) CartCaps();
}
int CartFastPoll(void) {
    return CartProgress>=0 && (NetMillis)(NetTicks()-progress_at)<120;
}
int CartMissing(void) {
    missing=*expected && capable;
    if (missing && !PublicConnected && remote_on && RomTransfer==1) {
        CartProgress=0;CartSending=0;progress_at=NetTicks();
        request(0);requested=BLOCK;return 1;
    }
    return 0; /* Server rooms decide whether to intercept the normal missing-ROM reply. */
}
void CartReceive(unsigned len) {
    unsigned char *p=CartWire, reply[10+BLOCK];
    unsigned off,total,n;
    if (p[0]=='C' && len==2 && !PublicConnected) {
        remote_on=p[1]==1;
        if (!capable) CartCaps();
        return;
    }
    if (!capable) return;
    if (p[0]=='Q' && len==6) {
        off=get32(p+2);
        n=0;
        if ((PublicConnected || (remote_on && RomTransfer==1)) && (upload || open_selected()) && off<size)
            n=size-off<BLOCK?size-off:BLOCK;
        reply[0]='D';memcpy(reply+1,p+1,5);total=n?size:0;
        memcpy(reply+6,&total,4);
        if (n) {
            CartSending=1;
            CartProgress=(off+n)*100/size;
            progress_at=NetTicks();
            memcpy(reply+10,upload+off,n);
        }
        CartSend(reply,n+10);
    } else if (p[0]=='D' && len>=10 && missing) {
        off=get32(p+2); total=get32(p+6); n=len-10;
        if ((!PublicConnected && (!remote_on || RomTransfer!=1)) || off!=received || !n ||
            !total || total>CART_LIMIT || off>total || n>total-off || (partial && total!=wanted) ||
            (!PublicConnected && n!=(total-off<BLOCK?total-off:BLOCK)))
            goto failed;
        if (!partial) {wanted=total; if (!(partial=malloc(total))) goto failed;}
        memcpy(partial+off,p+10,n); received+=n;
        CartSending=0;
        CartProgress=received*100/wanted;
        progress_at=NetTicks();
        if (received==wanted) {
            free(image); image=partial; partial=NULL; image_size=wanted;
            strcpy(stored,expected); missing=0; RemoteCommand=11;
        } else if (PublicConnected) {
            reply[0]='A'; memcpy(reply+1,&received,4); CartSend(reply,5);
        } else {
            /* Both transports deliver reliable blocks in order. Keep fewer
               requests in flight than the UDP channel's 15 reliable slots. */
            while (requested<wanted && requested-received<DIRECT_WINDOW*BLOCK) {
                request(requested);
                requested+=BLOCK;
            }
        }
    }
    return;
failed:
    free(partial); partial=NULL; missing=0; CartProgress=-1; RemoteCommand=13;
}
void CartReset(void) {
    CartProgress=-1;
    require_local=0;
    CartPeer=capable=remote_on=missing=0; last_pref=-1;
    free(upload); free(partial); free(image); upload=partial=image=NULL;
    size=received=wanted=requested=image_size=0;
    selected[0]=expected[0]=stored[0]=0;
}

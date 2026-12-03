#include "player.h"

/* AMD command set, 128 KiB flash. A commit byte makes interrupted
   records invisible. The previous sector survives reclamation. */
const char save_signature[] = "FLASH1M_V103";
static volatile uint8_t *const flash = (volatile uint8_t *)0x0e000000;
uint8_t likes[SAVE_KEYS / 8];
enum { SLOT=512, SLOTS=16, SECTOR=4096, PAYLOAD=8, COMMIT=511 };
static int latest;
static uint32_t sequence;

static void command(uint8_t code) {
    flash[0x5555] = 0xaa;
    flash[0x2aaa] = 0x55;
    flash[0x5555] = code;
}
static uint32_t checksum(const volatile uint8_t *p, int n) {
    uint32_t h=2166136261u;
    while(n--) h=(h ^ *p++) * 16777619u;
    return h;
}
static uint32_t word(const volatile uint8_t *p) {
    return p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
static bool valid(const volatile uint8_t *p) {
    return p[COMMIT]==0x53 && word(p)==0x314b4c50 &&
           word(p+PAYLOAD+sizeof likes)==checksum(p,PAYLOAD+sizeof likes);
}
void load_likes(void) {
    REG16(0x04000204) |= 3; /* Eight-cycle save bus. */
    /* Explicit bank selection also identifies Flash1M to autodetecting loaders. */
    command(0xb0);
    flash[0]=1;
    command(0xb0);
    flash[0]=0;
    latest=-1;
    for(int i=0;i<SLOTS;i++) {
        const volatile uint8_t *p=flash+i*SLOT;
        if(valid(p) && (latest<0 || (int32_t)(word(p+4)-sequence)>0)) {
            latest=i;
            sequence=word(p+4);
        }
    }
    if(latest>=0)
        for(unsigned j=0;j<sizeof likes;j++) likes[j]=flash[latest*SLOT+PAYLOAD+j];
}
static bool wait_byte(unsigned address,uint8_t value) {
    for(unsigned i=0;i<400000;i++)
        if(flash[address]==value && flash[address]==value) return true;
    flash[0]=0xf0;
    return false;
}
static bool program(unsigned address,uint8_t value) {
    if(value==0xff) return true;
    command(0xa0);
    flash[address]=value;
    return wait_byte(address,value);
}
static bool empty(unsigned addr) {
    for(unsigned j=0;j<SLOT;j++) if(flash[addr+j]!=0xff) return false;
    return true;
}
static bool store(void) {
    int next=(latest+1)%SLOTS;
    /* Skip torn records in the current sector. Never erase the sector
       containing the most recent committed copy. */
    while(next%8 && !empty(next*SLOT)) next=(next+1)%SLOTS;
    unsigned address=next*SLOT;
    if(next%8==0) {
        bool clean=true;
        for(unsigned j=0;j<SECTOR;j++) if(flash[address+j]!=0xff) {clean=false; break;}
        if(!clean) {
            command(0x80);
            flash[0x5555]=0xaa;
            flash[0x2aaa]=0x55;
            flash[address]=0x30;
            if(!wait_byte(address,0xff)) return false;
        }
    }
    uint8_t record[PAYLOAD+sizeof likes+4];
    const uint32_t header[]={0x314b4c50,sequence+1};
    for(unsigned i=0;i<PAYLOAD;i++) record[i]=header[i/4]>>(8*(i%4));
    for(unsigned i=0;i<sizeof likes;i++) record[PAYLOAD+i]=likes[i];
    uint32_t hash=checksum(record,PAYLOAD+sizeof likes);
    for(unsigned i=0;i<4;i++) record[PAYLOAD+sizeof likes+i]=hash>>(8*i);
    for(unsigned i=0;i<sizeof record;i++) if(!program(address+i,record[i])) return false;
    if(!program(address+COMMIT,0x53) || !valid(flash+address)) return false;
    latest=next;
    sequence++;
    return true;
}
bool toggle_like(unsigned key) {
    uint8_t mask=1u<<(key&7);
    likes[key/8]^=mask;
    if(store()) return true;
    likes[key/8]^=mask;
    return false;
}

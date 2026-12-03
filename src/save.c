#include "player.h"

/* AMD command set, 128 KiB flash. A commit byte makes interrupted
   records invisible. The previous sector survives reclamation. */
const char save_signature[] = "FLASH1M_V103";
static volatile uint8_t *const flash = (volatile uint8_t *)0x0e000000;
uint8_t likes[SAVE_KEYS / 8];
enum { SLOT=512, SLOTS=16, SECTOR=4096, PAYLOAD=8, COMMIT=511 };
static int latest;
static uint32_t sequence;
static void load_history(void);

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
    load_history();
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
static bool erase_sector(unsigned address) {
    command(0x80);
    flash[0x5555]=0xaa;
    flash[0x2aaa]=0x55;
    flash[address]=0x30;
    return wait_byte(address,0xff);
}
/* Separate from PLK1 favorites. Each group has room for a compacted list
   of every stable key plus another thousand plays before reclamation. */
enum { HISTORY_BASE=8192, GROUP=3*SECTOR, HEADER=16 };
uint16_t recency[SAVE_KEYS];
static uint16_t recent_keys[SAVE_KEYS];
static unsigned history_count, active_group, next_entry, generation;

static void touch(unsigned key) {
    unsigned rank=recency[key];
    unsigned pos=rank ? rank-1 : history_count++;
    for(; pos+1<history_count; pos++) {
        recent_keys[pos]=recent_keys[pos+1];
        recency[recent_keys[pos]]=pos+1;
    }
    recent_keys[pos]=key;
    recency[key]=pos+1;
}
static bool history_header(unsigned base) {
    return word(flash+base)==0x31485350 && flash[base+12]==0x53 &&
           word(flash+base+8)==~word(flash+base+4);
}
static void load_history(void) {
    for(unsigned i=0;i<2;i++) {
        unsigned base=HISTORY_BASE+i*GROUP;
        if(history_header(base) && (!active_group ||
           (int32_t)(word(flash+base+4)-generation)>0)) {
            active_group=base;
            generation=word(flash+base+4);
        }
    }
    next_entry=HEADER;
    if(!active_group) return;
    /* Scan backwards so each stable key is recovered once, even after
       thousands of plays. Then put the compact list in chronological order. */
    for(unsigned offset=GROUP;offset>HEADER;) {
        offset-=4;
        uint32_t value=word(flash+active_group+offset);
        if(value==0xffffffff) continue;
        if(next_entry==HEADER) next_entry=offset+4;
        unsigned key=value & 0xffff;
        if(key<SAVE_KEYS && !recency[key] && (value>>16)==(key^0xffff)) {
            recent_keys[history_count++]=key;
            recency[key]=1;
        }
    }
    for(unsigned i=0;i<history_count/2;i++) {
        unsigned j=history_count-1-i;
        unsigned key=recent_keys[i];
        recent_keys[i]=recent_keys[j];
        recent_keys[j]=key;
    }
    for(unsigned i=0;i<history_count;i++) recency[recent_keys[i]]=i+1;
}
static bool write_word(unsigned addr,uint32_t value) {
    for(unsigned i=0;i<4;i++) if(!program(addr+i,value>>(8*i))) return false;
    return true;
}
static uint32_t history_entry(unsigned key) {
    return key | ((key^0xffffu)<<16);
}
bool remember_play(unsigned key) {
    if(recency[key] && recency[key]==history_count) return true;
    if(active_group && next_entry<GROUP) {
        unsigned addr=active_group+next_entry;
        next_entry+=4;
        if(!write_word(addr,history_entry(key))) return false;
    } else {
        unsigned base=active_group==HISTORY_BASE ? HISTORY_BASE+GROUP : HISTORY_BASE;
        for(unsigned i=0;i<GROUP;i+=SECTOR) {
            for(unsigned j=0;j<SECTOR;j+=4) {
                if(word(flash+base+i+j)==0xffffffff) continue;
                if(!erase_sector(base+i)) return false;
                break;
            }
        }
        unsigned offset=HEADER;
        for(unsigned j=0;j<history_count;j++) {
            if(recent_keys[j]==key) continue;
            if(!write_word(base+offset,history_entry(recent_keys[j]))) return false;
            offset+=4;
        }
        if(!write_word(base+offset,history_entry(key)) || !write_word(base,0x31485350) ||
           !write_word(base+4,generation+1) || !write_word(base+8,~(generation+1)) ||
           !program(base+12,0x53)) return false;
        generation++;
        active_group=base;
        next_entry=offset+4;
    }
    touch(key);
    return true;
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
            if(!erase_sector(address)) return false;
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

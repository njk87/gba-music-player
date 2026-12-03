#include "player.h"

/* The build pins the native engine and sequence headers to their link addresses. */
#define DRIVER0(address) ((void (*)(void))((address) | 1u))
#define DRIVER1(address) ((void (*)(void *))((address) | 1u))
#define DRIVER2(address) ((void (*)(void *, const void *))((address) | 1u))
static volatile uint32_t *const bgm=(volatile uint32_t *)0x03007420;
extern void irq_entry(void);
volatile uint32_t vblanks;
Player player;
uint16_t visible_tracks[TRACK_COUNT];
int visible_count;
static uint16_t queue[TRACK_COUNT];
static uint32_t random_state;
static uint16_t routing_l,routing_h;

static unsigned random_below(unsigned n) {
    random_state ^= random_state<<13;
    random_state ^= random_state>>17;
    random_state ^= random_state<<5;
    return random_state%n;
}
static int collect(int source,uint16_t *out) {
    int start=0,end=TRACK_COUNT,n=0;
    if(source>=0) {
        start=albums[source].first;
        end=start+albums[source].count;
    }
    for(int i=start;i<end;i++) if(source!=LIKED || liked(tracks[i].key)) out[n++]=i;
    return n;
}
static void mix_queue(void) {
    for(int i=player.length-1;i>0;i--) {
        unsigned j=random_below(i+1);
        uint16_t temp=queue[i];
        queue[i]=queue[j];
        queue[j]=temp;
    }
}
static void unmute(void) {
    if(player.paused) {
        REG16(0x04000080)=routing_l;
        REG16(0x04000082)=routing_h;
        player.paused=false;
    }
}
static void start_track(void) {
    unmute();
    DRIVER1(0x082e0978)((void *)bgm);
    player.current=queue[player.position];
    DRIVER2(0x082e0894)((void *)bgm,tracks[player.current].header);
    player.elapsed=0;
}
static void advance(int step) {
    if(player.current<0) return;
    int next=player.position+step;
    if(next==player.length && player.shuffle) {
        mix_queue();
        if(player.length>1 && queue[0]==player.current) {
            uint16_t tmp=queue[0]; queue[0]=queue[1]; queue[1]=tmp;
        }
    }
    player.position=(next+player.length)%player.length;
    start_track();
}
static void begin_queue(int source,int row,bool shuffle) {
    int count=collect(source,queue);
    if(!count) return;
    player.length=count;
    player.queue_source=source;
    player.shuffle=shuffle;
    if(shuffle) {
        random_state ^= vblanks * 2654435761u;
        if(!random_state) random_state=1;
        mix_queue();
    }
    player.position=shuffle?0:row;
    player.back=player.screen;
    player.screen=NOW;
    start_track();
}
static void open_tracks(int collection) {
    player.collection=collection;
    visible_count=collect(collection,visible_tracks);
    player.cursor=0;
    player.screen=TRACK_LIST;
}
static void favorite(int track) {
    player.save_failed=!toggle_like(tracks[track].key);
    player.notice=85;
    if(player.save_failed) return;
    if(player.collection==LIKED) {
        visible_count=collect(LIKED,visible_tracks);
        if(player.cursor>=visible_count) player.cursor=visible_count?visible_count-1:0;
    }
    if(player.current<0 || player.queue_source!=LIKED) return;
    if(liked(tracks[track].key)) {
        queue[player.length++]=track;
        return;
    }
    int i=0;
    while(i<player.length && queue[i]!=track) i++;
    if(i==player.length) return;
    for(int j=i+1;j<player.length;j++) queue[j-1]=queue[j];
    player.length--;
    if(!player.length) {
        unmute();
        DRIVER1(0x082e0978)((void *)bgm);
        player.current=-1;
        if(player.screen==NOW) open_tracks(LIKED);
    } else if(track==player.current) {
        player.position=i%player.length;
        start_track();
    } else if(i<player.position) player.position--;
}
static int move(int index,int count,int keys,int page) {
    if(!count) return 0;
    if(keys&UP) return (index+count-1)%count;
    if(keys&DOWN) return (index+1)%count;
    if(keys&RIGHT) return index+page<count?index+page:count-1;
    if(keys&LEFT) return index>page?index-page:0;
    return index;
}
static void controls(unsigned keys) {
    if(keys&R) { advance(1); return; }
    if(keys&L) { advance(-1); return; }
    switch(player.screen) {
    case HOME:
        player.home=move(player.home,player.current<0?3:4,keys,1);
        if(!(keys&(A|START))) break;
        if(player.home==0) player.screen=ALBUM_LIST;
        if(player.home==1) open_tracks(LIKED);
        if(player.home==2) begin_queue(ALL,0,true);
        if(player.home==3) { player.back=HOME; player.screen=NOW; }
        break;
    case ALBUM_LIST:
        player.album=move(player.album,ALBUM_COUNT,keys,5);
        if(keys&B) player.screen=HOME;
        else if(keys&A) open_tracks(player.album);
        else if(keys&START) begin_queue(player.album,0,true);
        break;
    case TRACK_LIST:
        player.cursor=move(player.cursor,visible_count,keys,8);
        if(keys&B) player.screen=player.collection==LIKED?HOME:ALBUM_LIST;
        else if(visible_count) {
            if(keys&SELECT) favorite(visible_tracks[player.cursor]);
            else if(keys&(A|START)) begin_queue(player.collection,player.cursor,keys&START);
        }
        break;
    case NOW:
        if(keys&B) player.screen=player.back;
        else if(keys&SELECT) favorite(player.current);
        else if(keys&(A|START)) {
            if(player.paused) unmute();
            else {
                routing_l=REG16(0x04000080); routing_h=REG16(0x04000082);
                REG16(0x04000080)=routing_l & 0xff;
                REG16(0x04000082)=routing_h & ~0x3300;
                player.paused=true;
            }
        }
        break;
    }
    if(player.current<0 && player.home>2) player.home=0;
}
int main(void) {
    player.current=-1;
    player.collection=ALL;
    random_state=0x941e172d;
    display_init();
    load_likes();
    DRIVER0(0x082e0070)();
    /* Allow twelve simultaneous sampled voices for the soundtrack. */
    ((void (*)(unsigned))0x082e0679)(0xc00);
    *(void (**)(void))0x03007ffc=irq_entry;
    REG16(0x04000004)=8;
    REG16(0x04000202)=1;
    REG16(0x04000200)=1;
    REG16(0x04000208)=1;
    unsigned previous=0,held=0;
    draw();
    for(;;) {
        uint32_t last=vblanks;
        while(vblanks==last) __asm__ volatile("swi 2" ::: "memory");
        unsigned keys=(~REG16(0x04000130))&1023,pressed=keys&~previous;
        if(keys!=previous) held=0;
        else if((keys&(UP|DOWN|LEFT|RIGHT)) && ++held>=18 && (held-18)%4==0)
            pressed|=keys&(UP|DOWN|LEFT|RIGHT);
        previous=keys;
        if(pressed) controls(pressed);
        bool refresh=pressed!=0;
        if(!player.paused) DRIVER0(0x082e0124)();
        if(player.current>=0 && !player.paused) {
            player.elapsed++;
            if(player.elapsed>=tracks[player.current].frames ||
               (player.elapsed>3 && !(bgm[1]&0xffff))) {
                advance(1);
                refresh=true;
            }
            if(player.screen==NOW && player.elapsed%30==0) refresh=true;
        }
        if(player.notice && !--player.notice) refresh=true;
        if(refresh) draw();
    }
}

#include "player.h"
#include "maxmod/maxmod.h"

/* The build pins the native engine and sequence headers to their link addresses. */
#define DRIVER0(address) ((void (*)(void))((address) | 1u))
#define DRIVER1(address) ((void (*)(void *))((address) | 1u))
#define DRIVER2(address) ((void (*)(void *, const void *))((address) | 1u))
static volatile uint32_t *const bgm=(volatile uint32_t *)0x03007420;
extern void irq_entry(void);
volatile uint32_t vblanks;
unsigned focus_age, play_hold;
Player player;
uint16_t visible_tracks[TRACK_COUNT];
uint16_t visible_albums[ALBUM_COUNT];
int visible_count;
static uint16_t queue[TRACK_COUNT < 2 ? 2 : TRACK_COUNT];
static uint32_t random_state;
static uint16_t routing_l,routing_h;
static unsigned seek_target;
static const void *volatile module_bank;
enum {
    MODULE_CHANNELS=16,
    MODULE_CHANNEL_BYTES=MODULE_CHANNELS*(MM_SIZEOF_MODCH+MM_SIZEOF_ACTCH+MM_SIZEOF_MIXCH),
};
static uint32_t module_memory[(MODULE_CHANNEL_BYTES+MM_MIXLEN_16KHZ)/4];
static uint32_t module_mix[MM_MIXLEN_16KHZ/4];

static void init_native_audio(void) {
    DRIVER0(0x082e0070)();
    ((void (*)(unsigned))0x082e0679)(0xc00);
}
void audio_vblank(void) {
    if(module_bank) mmVBlank();
    else DRIVER0(0x082dfa10)();
}
static bool audio_finished(void) {
    return module_bank ? !mmActive() : !(bgm[1]&0xffff);
}
static void audio_frame(void) {
    if(module_bank) mmFrame();
    else DRIVER0(0x082e0124)();
}
static void stop_audio(void) {
    if(module_bank) mmStop();
    else DRIVER1(0x082e0978)((void *)bgm);
}

static unsigned random_below(unsigned n) {
    uint32_t limit=UINT32_MAX-UINT32_MAX%n;
    do {
        random_state ^= random_state<<13;
        random_state ^= random_state>>17;
        random_state ^= random_state<<5;
    } while(random_state>limit);
    return random_state%n;
}
static void mix_input_timing(void) {
    random_state ^= vblanks * 2654435761u;
    if(!random_state) random_state=1;
}
static void roll_shiny(void) {
    mix_input_timing();
    player.shiny=random_below(100)==0;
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
static unsigned album_recent[ALBUM_COUNT];
static uint16_t sort_buffer[TRACK_COUNT], sort_key[TRACK_COUNT];
static void sort_rows(uint16_t *rows,int count,enum Sort mode,bool album) {
    if(mode==SOUNDTRACK) return;
    for(int i=0;i<count;i++) {
        unsigned id=rows[i];
        if(mode==ALPHABETICAL) sort_key[id]=album?album_alpha[id]:track_alpha[id];
        else sort_key[id]=SAVE_KEYS-(album?album_recent[id]:recency[tracks[id].key]);
    }
    for(int width=1;width<count;width*=2) {
        for(int start=0;start<count;start+=2*width) {
            int mid=start+width<count?start+width:count;
            int end=mid+width<count?mid+width:count;
            int a=start,b=mid;
            for(int i=start;i<end;i++) {
                if(a<mid && (b==end || sort_key[rows[a]]<=sort_key[rows[b]]))
                    sort_buffer[i]=rows[a++];
                else sort_buffer[i]=rows[b++];
            }
        }
        for(int i=0;i<count;i++) rows[i]=sort_buffer[i];
    }
}
static int locate(const uint16_t *rows,int count,int item,int fallback) {
    for(int i=0;i<count;i++) if(rows[i]==item) return i;
    return count && fallback>=count?count-1:fallback;
}
static void refresh_albums(void) {
    int selected=visible_albums[player.album];
    for(int i=0;i<ALBUM_COUNT;i++) {
        visible_albums[i]=i;
        album_recent[i]=0;
        for(int j=albums[i].first;j<albums[i].first+albums[i].count;j++) {
            unsigned rank=recency[tracks[j].key];
            if(rank>album_recent[i]) album_recent[i]=rank;
        }
    }
    sort_rows(visible_albums,ALBUM_COUNT,player.album_sort,true);
    player.album=locate(visible_albums,ALBUM_COUNT,selected,0);
}
static void refresh_tracks(void) {
    int selected=visible_count?visible_tracks[player.cursor]:-1;
    visible_count=collect(player.collection,visible_tracks);
    sort_rows(visible_tracks,visible_count,player.track_sort,false);
    player.cursor=visible_count?locate(visible_tracks,visible_count,selected,player.cursor):0;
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
    if(player.paused || player.seeking) {
        REG16(0x04000080)=routing_l;
        REG16(0x04000082)=routing_h;
        player.paused=false;
    }
}
static void restart_audio(void) {
    const Track *track=&tracks[player.current];
    const void *bank=track->ending==MODULE ? track->header : 0;
    stop_audio();
    if(bank!=module_bank) {
        unsigned ime=REG16(0x04000208);
        REG16(0x04000208)=0;
        REG16(0x040000c6)=0;
        REG16(0x040000d2)=0;
        REG16(0x04000102)=0;
        module_bank=bank;
        if(bank) {
            uint8_t *memory=(uint8_t *)module_memory;
            mm_gba_system setup={
                MM_MIX_16KHZ, MODULE_CHANNELS, MODULE_CHANNELS,
                memory, memory+MODULE_CHANNELS*MM_SIZEOF_MODCH,
                memory+MODULE_CHANNELS*(MM_SIZEOF_MODCH+MM_SIZEOF_ACTCH),
                module_mix, memory+MODULE_CHANNEL_BYTES,
                (mm_addr)bank
            };
            mmInit(&setup);
            mp_writepos=(uintptr_t)setup.wave_memory;
        } else init_native_audio();
        REG16(0x04000208)=ime;
    }
    if(bank) mmStart(track->end_tick,MM_PLAY_ONCE);
    else DRIVER2(0x082e0894)((void *)bgm,track->header);
    player.elapsed=0;
    player.fading=false;
}
static void start_track(void) {
    unmute();
    player.seeking=false;
    int track=queue[player.position];
    if(track!=player.current) roll_shiny();
    player.current=track;
    restart_audio();
    if(!remember_play(tracks[player.current].key)) {
        player.save_failed=true;
        player.notice=85;
    }
    if(player.track_sort==RECENT && player.screen==TRACK_LIST) refresh_tracks();
    if(player.album_sort==RECENT) refresh_albums();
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
    if(!shuffle) sort_rows(queue,count,player.track_sort,false);
    player.length=count;
    player.queue_source=source;
    player.shuffle=shuffle;
    if(shuffle) {
        mix_input_timing();
        mix_queue();
    }
    player.position=shuffle?0:row;
    start_track();
}
static void open_tracks(int collection) {
    player.collection=collection;
    visible_count=collect(collection,visible_tracks);
    sort_rows(visible_tracks,visible_count,player.track_sort,false);
    player.cursor=0;
    player.screen=TRACK_LIST;
}
static void favorite(int track) {
    player.save_failed=!toggle_like(tracks[track].key);
    player.notice=NOTICE_FRAMES;
    if(player.save_failed) return;
    player.added=liked(tracks[track].key);
    if(player.collection==LIKED) {
        refresh_tracks();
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
        stop_audio();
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
    if((keys&(L|R))==(L|R)) {
        if(player.screen==TRACK_LIST) {
            player.track_sort=(player.track_sort+1)%3;
            refresh_tracks();
        } else if(player.screen==ALBUM_LIST) {
            player.album_sort=(player.album_sort+1)%3;
            refresh_albums();
        } else if(player.current>=0 && (player.screen==HOME || player.screen==NOW)) {
            player.shiny=!player.shiny;
        }
        return;
    }
    if(keys&R) { advance(1); return; }
    if(keys&L) { advance(-1); return; }
    switch(player.screen) {
    case HOME:
        player.home=move(player.home,player.current<0?3:4,keys,1);
        if(!(keys&(A|START))) break;
        if(player.home==0) { refresh_albums(); player.screen=ALBUM_LIST; }
        if(player.home==1) open_tracks(LIKED);
        if(player.home==2) begin_queue(ALL,0,true);
        if(player.home==3) { player.back=HOME; player.screen=NOW; }
        break;
    case ALBUM_LIST:
        player.album=move(player.album,ALBUM_COUNT,keys,5);
        if(keys&B) player.screen=HOME;
        else if(keys&A) open_tracks(visible_albums[player.album]);
        else if(keys&START) begin_queue(visible_albums[player.album],0,true);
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
        else if(keys&(LEFT|RIGHT)) {
            const Track *t=&tracks[player.current];
            int target=(int)(player.seeking?seek_target:player.elapsed)+(keys&LEFT?-597:597);
            if(target<0) target=0;
            if((unsigned)target>=t->frames) target=t->frames-1;
            seek_target=(unsigned)target;
            if(!player.seeking && !player.paused) {
                routing_l=REG16(0x04000080); routing_h=REG16(0x04000082);
            }
            REG16(0x04000080)=0;
            REG16(0x04000082)=routing_h & ~0x3300;
            player.seeking=true;
            if(seek_target<player.elapsed || player.fading) restart_audio();
        }
        else if(keys&(A|START)) {
            if(player.seeking) player.paused=!player.paused;
            else if(player.paused) unmute();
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
/* Resolve single shoulder presses on release, so slightly staggered chords
   can sort a list without also changing the song. */
static unsigned shoulder_input(unsigned keys,unsigned previous) {
    static bool chord;
    unsigned now=keys&(L|R), prior=previous&(L|R);
    if(now==(L|R) && !chord) { chord=true; return L|R; }
    if(now) return 0;
    bool consumed=chord;
    chord=false;
    return consumed?0:prior;
}
static void seek_audio(void) {
    /* Replay the native mixer as well as the sequencer. This advances sample
       pointers, tempo changes, envelopes and pattern state, including WAVs.
       Yield every display frame so another seek or track skip is responsive. */
    unsigned frame=vblanks;
    while(player.elapsed<seek_target && vblanks==frame) {
        if(module_bank) {
            /* Seeking can mix several times per VBlank. Reuse the wave
               buffer while muted instead of writing beyond its two halves. */
            mp_writepos=(uintptr_t)module_memory+MODULE_CHANNEL_BYTES;
            mmFrame();
        } else if(seek_target-player.elapsed>6) silent_frame();
        else audio_frame();
        REG16(0x04000080)=0;
        player.elapsed++;
        if(player.elapsed>3 && audio_finished()) break;
    }
    if(player.elapsed>=seek_target || (player.elapsed>3 && audio_finished())) {
        if(module_bank) {
            mp_writepos=(uintptr_t)module_memory+MODULE_CHANNEL_BYTES;
            mp_mix_seg=0;
        }
        player.seeking=false;
        if(!player.paused) {
            REG16(0x04000080)=routing_l;
            REG16(0x04000082)=routing_h;
        }
    }
}
int main(void) {
    player.current=-1;
    player.collection=ALL;
    random_state=0x941e172d;
    display_init();
    load_likes();
    refresh_albums();
    init_native_audio();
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
        cover_frame();
        unsigned keys=(~REG16(0x04000130))&1023,pressed=keys&~previous;
        if(keys!=previous) held=0;
        else if((keys&(UP|DOWN|LEFT|RIGHT)) && ++held>=18 && (held-18)%4==0)
            pressed|=keys&(UP|DOWN|LEFT|RIGHT);
        pressed=(pressed&~(L|R)) | shoulder_input(keys,previous);
        previous=keys;
        enum Screen before=player.screen;
        bool album_track=before==TRACK_LIST && player.collection>=0 && visible_count>0;
        bool released_hold=play_hold && !(keys&A);
        if(pressed) controls(pressed);
        if(!album_track || player.screen!=TRACK_LIST || keys!=A || player.current<0) {
            play_hold=0;
        } else if(pressed==A) {
            play_hold=1;
        } else if(play_hold && ++play_hold==NOW_HOLD_FRAMES) {
            player.back=TRACK_LIST;
            player.screen=NOW;
            play_hold=0;
        }
        bool changed_screen=before!=player.screen;
        if(changed_screen && player.screen!=TRACK_LIST) roll_shiny();
        if(changed_screen || (pressed&(UP|DOWN|LEFT|RIGHT|L|R))) focus_age=0;
        else focus_age++;
        bool refresh=pressed!=0 || changed_screen || released_hold || (focus_age<12 && focus_age%2==0);
        // Menu motion and hold feedback continue even with playback stopped.
        if(player.screen!=NOW && vblanks%8==0 && (player.paused || player.current<0 || play_hold))
            refresh=true;
        if(player.seeking) {
            seek_audio();
            if(pressed || !player.seeking || vblanks%8==0) draw();
            continue;
        }
        if(!player.paused) audio_frame();
        if(player.current>=0 && !player.paused) {
            const Track *t=&tracks[player.current];
            player.elapsed++;
            if(!player.fading && ((t->ending==LOOP && bgm[3]>t->end_tick) ||
               (t->ending==TIMED && player.elapsed>=t->frames))) {
                ((void (*)(void *,unsigned))0x082e0051)((void *)bgm,4);
                player.fading=true;
            }
            if((t->ending==WAVE && player.elapsed>=t->frames) ||
               (player.elapsed>3 && audio_finished())) {
                advance(1);
                if(!module_bank) ((void (*)(void *,unsigned))0x082e0329)((void *)bgm,1);
                refresh=true;
            }
            if(player.elapsed%8==0) refresh=true;
        }
        if(player.notice) {
            player.notice--;
            if(!player.notice || player.notice==NOTICE_FRAMES-8) refresh=true;
        }
        if(refresh) draw();
    }
}

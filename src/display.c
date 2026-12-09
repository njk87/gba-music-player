#include "player.h"

/* Five columns, least significant bit at the top of each glyph. */
static const uint8_t letters[][5]={
 {126,9,9,9,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,34,28},
 {127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},
 {0,65,127,65,0},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},
 {127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},
 {62,65,81,33,94},{127,9,25,41,70},{38,73,73,73,50},{1,1,127,1,1},
 {63,64,64,64,63},{31,32,64,32,31},{63,64,56,64,63},{99,20,8,20,99},
 {7,8,112,8,7},{97,81,73,69,67}};
static const uint8_t lower[][5]={
 {32,84,84,84,120},{127,72,68,68,56},{56,68,68,68,32},{56,68,68,72,127},
 {56,84,84,84,24},{8,126,9,1,2},{12,82,82,82,62},{127,8,4,4,120},
 {0,68,125,64,0},{32,64,68,61,0},{127,16,40,68,0},{0,65,127,64,0},
 {124,4,24,4,120},{124,8,4,4,120},{56,68,68,68,56},{124,20,20,20,8},
 {8,20,20,24,124},{124,8,4,4,8},{72,84,84,84,32},{4,63,68,64,32},
 {60,64,64,32,124},{28,32,64,32,28},{60,64,48,64,60},{68,40,16,40,68},
 {12,80,80,80,60},{68,100,84,76,68}};
static const uint8_t digits[][5]={
 {62,81,73,69,62},{0,66,127,64,0},{66,97,81,73,70},{33,65,69,75,49},
 {24,20,18,127,16},{39,69,69,69,57},{60,74,73,73,48},{1,113,9,5,3},
 {54,73,73,73,54},{6,73,73,41,30}};
static const char punctuation[]=" .,:-/+'()!?#&[]<>*=_%";
static const uint8_t marks[][5]={
 {0},{0,96,96,0,0},{0,64,48,0,0},{0,54,54,0,0},{8,8,8,8,8},
 {32,16,8,4,2},{8,8,62,8,8},{0,0,3,0,0},{0,28,34,65,0},
 {0,65,34,28,0},{0,0,95,0,0},{2,1,81,9,6},{20,127,20,127,20},
 {54,73,85,34,80},{0,127,65,65,0},{0,65,65,127,0},{8,20,34,65,0},
 {0,65,34,20,8},{20,8,62,8,20},{20,20,20,20,20},{64,64,64,64,64},
 {99,19,8,100,99}};
enum { INK,DIM,MINT,SELECTED,PANEL,GOLD };
enum { HEART=128, TRIANGLE, BAR_ON, BAR_OFF, RULE, NOTE, DISC=NOTE+3, HANDHELD=DISC+32 };
static const char *const sort_names[]={"Soundtrack","A-Z","Last played"};
static uint16_t map[20][32];
static int length(const char *s) {int n=0;while(s[n]) n++;return n;}
static void put(int x,int y,int tile,int pal) {map[y][x]=tile|(pal<<12);}
static void write_text(int x,int y,const char *s,int pal,int width) {
    while(*s && width-->0 && x<30) put(x++,y,(uint8_t)*s++,pal);
}
static void center(int y,const char *s,int pal) {
    int n=length(s);
    write_text(n<30?(30-n)/2:0,y,s,pal,30);
}
static void number(char *s,unsigned n) {
    char rev[10]; int i=0;
    do {rev[i++]='0'+n%10;n/=10;} while(n);
    while(i) *s++=rev[--i];
    *s=0;
}
static void row(int y,bool selected,const char *title,int mark) {
    int p=selected?SELECTED:INK;
    for(int x=1;x<=28;x++) put(x,y,' ',p);
    if(selected) put(1,y,TRIANGLE,p);
    write_text(3,y,title,p,mark?24:25);
    if(mark) put(28,y,mark,selected?p:MINT);
}
static void heading(const char *name) {
    write_text(1,0,"PS",MINT,2);
    write_text(4,0,"/",DIM,1);
    write_text(6,0,name,DIM,23);
    for(int x=1;x<29;x++) put(x,1,RULE,DIM);
}
static void handheld(int x,int y,int palette) {
    for(int j=0;j<5;j++) for(int i=0;i<10;i++) put(x+i,y+j,HANDHELD+j*10+i,palette);
}
/* Party icons follow the font in BG VRAM. Portraits use OBJ VRAM. */
enum {
    COVER_TILE=256, ICON_TILES=9, COVER_PAL=6, OBJ_TILES=64,
    CUBE_PORTRAIT_TILE=COVER_TILE+(CUBE+2)*ICON_TILES,
    MASKED_START=LUCAS*2*OBJ_TILES, LUCAS_OBJ_TILES=32,
    LUCAS_START=MASKED_START+(1+MASKED_PULL_FRAMES)*OBJ_TILES,
};
_Static_assert(LUCAS_START+(1+LUCAS_PULL_FRAMES)*LUCAS_OBJ_TILES<=1024,"Portraits fit OBJ VRAM");
static volatile uint16_t *const bg_palette=(volatile uint16_t *)0x05000000;
static volatile uint16_t *const objects=(volatile uint16_t *)0x07000000;
static const Album *playing_album, *stage;
static const TrackPortrait *track_art, *loaded_art;
static unsigned loaded_pose;
static int stage_x,stage_y;

static void copy_art(volatile uint16_t *to,const uint16_t *from,unsigned count) {
    while(count--) *to++=*from++;
}
enum { TRACK_TILE=320, TRANSPARENT_TILE=255 };
static bool tall_art(const TrackPortrait *art) { return art && art->rows>11; }
static void track_art_frame(void) {
    const TrackPortrait *art=track_art;
    unsigned phase=player.elapsed%(art->idle+(art->frames-1)*art->hold);
    unsigned pose=phase<art->idle ? 0 : 1+(phase-art->idle)/art->hold;
    unsigned count=art->columns*art->rows;
    if(art!=loaded_art) {
        volatile uint16_t *back=(volatile uint16_t *)0x0600f000;
        for(unsigned i=0;i<1024;i++) back[i]=TRANSPARENT_TILE;
        unsigned left=(30-art->columns)/2;
        unsigned top=((tall_art(art)?17:13)-art->rows)/2;
        for(unsigned y=0;y<art->rows;y++)
            for(unsigned x=0;x<art->columns;x++)
                back[(top+y)*32+left+x]=(15<<12)|(TRACK_TILE+y*art->columns+x);
        copy_art(bg_palette+15*16,art->palette,16);
    }
    if(art!=loaded_art || pose!=loaded_pose) {
        volatile uint16_t *tiles=(volatile uint16_t *)0x06000000+TRACK_TILE*16;
        copy_art(tiles,art->tiles+pose*count*16,count*16);
        loaded_art=art;
        loaded_pose=pose;
    }
    static const int8_t bob[]={0,1,0,-1};
    int offset=4*((art->rows+1)%2)+(pose==0?bob[(player.elapsed/24)%4]:0);
    REG16(0x04000014)=-(int)(4*(art->columns%2));
    REG16(0x04000016)=-offset;
}
static void load_art(void) {
    volatile uint16_t *tiles=(volatile uint16_t *)0x06000000;
    volatile uint16_t *obj_tiles=(volatile uint16_t *)0x06010000;
    volatile uint16_t *obj_palette=(volatile uint16_t *)0x05000200;
    for(int i=0;i<ALBUM_COUNT;i++) {
        const Album *album=&albums[i];
        const Cover *art=album->cover;
        if(!art) continue;
        unsigned slot=album->slot;
        unsigned tile=COVER_TILE+(slot+(slot>LUCAS))*ICON_TILES;
        copy_art(tiles+16*tile,art->icon,16*ICON_TILES);
        const MotherCover *mother=(const MotherCover *)art;
        if(slot==LUCAS)
            copy_art(tiles+16*(tile+ICON_TILES),mother->claus_icon,16*ICON_TILES);
        if(slot==CUBE)
            copy_art(tiles+16*CUBE_PORTRAIT_TILE,art->poses[0],16*ICON_TILES);
        for(unsigned variant=0;variant<2;variant++) {
            unsigned bank=2*slot+variant;
            copy_art(bg_palette+16*(COVER_PAL+bank),art->icon_palette[variant],16);
            copy_art(obj_palette+16*bank,art->hero_palette[variant],16);
            if(slot<LUCAS)
                copy_art(obj_tiles+bank*OBJ_TILES*16,art->poses[variant],OBJ_TILES*16);
        }
        if(slot==LUCAS) {
            copy_art(obj_tiles+MASKED_START*16,art->poses[1],OBJ_TILES*16);
            for(unsigned f=0;f<MASKED_PULL_FRAMES;f++)
                copy_art(obj_tiles+(MASKED_START+(f+1)*OBJ_TILES)*16,mother->masked_pull[f],OBJ_TILES*16);
            for(unsigned f=0;f<=LUCAS_PULL_FRAMES;f++)
                copy_art(obj_tiles+(LUCAS_START+f*LUCAS_OBJ_TILES)*16,mother->lucas_poses[f],LUCAS_OBJ_TILES*16);
        }
    }
    for(int i=0;i<128;i++) objects[4*i]=0x0200;
}
static void icon_tiles(int x,int y,int tile,int palette) {
    for(int j=0;j<3;j++) for(int i=0;i<3;i++) put(x+i,y+j,tile+3*j+i,palette);
}
static void portrait(int x,int y,int width,const Album *album) {
    if(!album || !album->cover) {
        handheld(x+(width-10)/2,y+1,MINT);
        return;
    }
    if(album->slot==CUBE) {
        icon_tiles(x+(width-3)/2,y+3,CUBE_PORTRAIT_TILE,COVER_PAL+2*CUBE+player.shiny);
        return;
    }
    stage=album;
    stage_x=x*8+(width*8-64)/2;
    stage_y=y*8-8;
}
static unsigned needle_pose(unsigned frames,unsigned count,unsigned hold) {
    enum { stand_frames=180 };
    unsigned phase=frames%(stand_frames+count*hold);
    return phase<stand_frames ? 0 : 1+(phase-stand_frames)/hold;
}
void cover_frame(void) {
    if(track_art) {
        objects[0]=0x0200;
        track_art_frame();
        REG16(0x04000000)|=0x200;
        return;
    }
    REG16(0x04000000)&=~0x200;
    if(!stage) { objects[0]=0x0200; return; }
    unsigned t=player.elapsed,slot=stage->slot;
    static const int8_t hover[]={0,1,0,-1};
    enum { rest_frames=120, alternate_frames=48 };
    unsigned tile=(slot*2+(t%(rest_frames+alternate_frames)>=rest_frames))*OBJ_TILES;
    int x=stage_x,y=stage_y;
    unsigned shape=0;
    unsigned pull=0;
    if(slot==LUCAS) {
        if(player.shiny) {
            pull=needle_pose(t,MASKED_PULL_FRAMES,12);
            tile=MASKED_START+pull*OBJ_TILES;
        } else {
            pull=needle_pose(t,LUCAS_PULL_FRAMES,9);
            tile=LUCAS_START+pull*LUCAS_OBJ_TILES;
            x+=16;
            shape=0x8000; /* 32x64 portrait. */
        }
    }
    if(!pull) y+=hover[(t/24)%4];
    objects[1]=0xc000|(x&511);
    objects[2]=((2*slot+player.shiny)<<12)|tile;
    objects[0]=shape|(y&255);
}
static void album_icon(int x,int y,const Album *album) {
    int icon=album->slot+(album->slot>LUCAS || (album->slot==LUCAS && player.shiny));
    int tile=COVER_TILE+icon*ICON_TILES;
    int pal=COVER_PAL+2*album->slot+player.shiny;
    icon_tiles(x,y,tile,pal);
}
static void song_text(int x,int y,int width,int pal) {
    const char *name=tracks[player.current].title;
    int n=length(name);
    unsigned offset=0;
    if(n>width) {
        unsigned phase=(player.elapsed/20)%(n-width+9);
        if(phase>4) offset=phase-4;
        if(offset>(unsigned)(n-width)) offset=n-width;
    }
    write_text(x,y,name+offset,pal,width);
}
static void playback_bar(void) {
    if(player.current<0) return;
    for(int x=1;x<29;x++) put(x,18,RULE,DIM);
    put(1,19,player.paused?'=':NOTE,MINT);
    song_text(3,19,26,INK);
}
static void sort_hint(enum Sort mode,int y) {
    write_text(1,y,"L+R",MINT,3);
    write_text(5,y,sort_names[mode],DIM,12);
}
static void disc(void) {
    unsigned phase=player.elapsed/8%8;
    for(int j=0;j<2;j++) for(int i=0;i<2;i++)
        put(27+i,j,DISC+phase*4+j*2+i,MINT);
}
static void clock_text(char *out,unsigned frames) {
    unsigned secs=(frames*4389u)>>18;
    number(out,secs/60);
    int i=length(out); out[i++]=':';out[i++]='0'+secs%60/10;out[i++]='0'+secs%10;out[i]=0;
}
static void title_lines(const char *title,int y,int last) {
    while(*title && y<=last) {
        int n=length(title);
        if(n>28) { n=28;while(n>0 && title[n]!=' ') n--;if(!n) n=28; }
        write_text((30-n)/2,y++,title,INK,n);
        title+=n;
        while(*title==' ') title++;
    }
}
static void home(void) {
    heading("MUSIC LIBRARY");
    portrait(1,2,10,playing_album);
    if(player.current>=0) {
        write_text(12,3,player.paused?"PAUSED":"NOW PLAYING",MINT,16);
        song_text(12,5,17,INK);
    } else write_text(12,4,"Pocket Stereo",INK,17);
    char count[12]; number(count,TRACK_COUNT);
    write_text(12,7,count,MINT,5);write_text(13+length(count),7,"tracks",DIM,6);
    const char *menu[]={"Albums","Liked Songs","Shuffle All","Now Playing"};
    for(int i=0;i<(player.current<0?3:4);i++) row(10+2*i,i==player.home,menu[i],i==1?HEART:0);
    center(19,"A  Open",DIM);
}
static void album_list(void) {
    heading("ALBUMS");
    sort_hint(player.album_sort,2);
    int first=player.album/4*4;
    for(int i=first;i<ALBUM_COUNT && i<first+4;i++) {
        int y=4+(i-first)*3;
        const Album *album=&albums[visible_albums[i]];
        if(album->cover) {
            album_icon(1,y-1,album);
            int p=i==player.album?SELECTED:INK;
            for(int x=4;x<30;x++) put(x,y,' ',p);
            if(i==player.album) put(4,y,TRIANGLE,p);
            write_text(5,y,album->title,p,25);
        } else row(y,i==player.album,album->title,0);
        char count[12];number(count,album->count);
        int left=album->cover?5:3;
        write_text(left,y+1,count,MINT,5);write_text(left+1+length(count),y+1,"tracks",DIM,6);
    }
    center(16,"A Open   START Shuffle  B Back",DIM);
    playback_bar();
}
static void listing(void) {
    const Album *album=player.collection==LIKED?0:&albums[player.collection];
    heading(album?"ALBUM TRACKS":"LIKED SONGS");
    bool has_icon=album && album->cover;
    if(has_icon) album_icon(1,2,album);
    write_text(has_icon?5:1,3,album?album->title:"Liked Songs",MINT,28);
    if(!visible_count) {
        center(8,"No liked songs yet",INK);center(11,"Press SELECT on a track",DIM);center(12,"to save it here.",DIM);
        center(16,"B Back",DIM);playback_bar();return;
    }
    int first=player.cursor/8*8;
    for(int i=first;i<visible_count && i<first+8;i++) {
        int track=visible_tracks[i];
        int y=5+i-first;
        row(y,i==player.cursor,tracks[track].title,liked(tracks[track].key)?HEART:0);
        if(track==player.current) {
            static const unsigned bob[]={0,1,2,1};
            put(2,y,NOTE+bob[player.elapsed/16%4],i==player.cursor?SELECTED:MINT);
        }
    }
    char range[20],total[12];number(range,player.cursor+1);
    int end=length(range);range[end++]='/';number(total,visible_count);
    for(int j=0;j<=length(total);j++) range[end+j]=total[j];
    sort_hint(player.track_sort,14);write_text(29-length(range),14,range,DIM,12);
    center(16,"A Play   START Shuffle",INK);center(17,"SELECT Like   B Back",DIM);
    playback_bar();
}
static void now_playing(void) {
    heading(player.seeking?"SEEKING":player.paused?"PAUSED":player.shuffle?"SHUFFLE PLAY":"NOW PLAYING");
    if(liked(tracks[player.current].key)) put(25,0,HEART,MINT);
    const Track *t=&tracks[player.current];
    track_art=player.shiny && t->alternate ? t->alternate : t->portrait;
    if(track_art) {
        int title_row=tall_art(track_art)?16:12;
        for(int y=1;y<title_row;y++)
            for(int x=0;x<30;x++)
                if(map[y][x]==' ' || map[y][x]==(RULE|(DIM<<12))) put(x,y,TRANSPARENT_TILE,INK);
        title_lines(t->title,title_row,title_row+1);
    } else {
        portrait(1,2,28,playing_album);
        title_lines(t->title,9,11);
        center(12,playing_album->title,DIM);
    }
    char elapsed[12];clock_text(elapsed,player.elapsed);
    if(tall_art(track_art)) {
        write_text(20,0,elapsed,DIM,7);
        center(18,player.paused?"A Resume  L/R Skip  <> Seek":"A Pause   L/R Skip  <> Seek",INK);
        center(19,"SELECT Like      B Back",DIM);
        return;
    }
    unsigned filled=player.elapsed*26/t->frames;
    for(unsigned i=0;i<26;i++) put(2+i,14,i<filled?BAR_ON:BAR_OFF,i<filled?MINT:DIM);
    write_text(2,15,elapsed,DIM,8);
    write_text(18,15,player.shuffle?"Shuffle":"In order",MINT,10);
    center(16,"Left/Right  Seek 10s",DIM);
    center(17,player.paused?"A Resume     L/R Skip":"A Pause      L/R Skip",INK);
    center(19,"SELECT Like      B Back",DIM);
}
void draw(void) {
    playing_album=0;
    stage=0;
    track_art=0;
    if(player.current>=0) {
        int i=0;
        while(i+1<ALBUM_COUNT && albums[i+1].first<=player.current) i++;
        playing_album=&albums[i];
    }
    const Album *theme=playing_album;
    if(!theme && player.screen==ALBUM_LIST) theme=&albums[visible_albums[player.album]];
    if(!theme && player.screen==TRACK_LIST && player.collection>=0) theme=&albums[player.collection];
    uint16_t accent=theme?theme->accent:0x4ff2;
    bg_palette[16*MINT+1]=accent;
    bg_palette[16*SELECTED+2]=accent;
    for(int y=0;y<20;y++) for(int x=0;x<32;x++) map[y][x]=' ';
    switch(player.screen) {
        case HOME:home();break;case ALBUM_LIST:album_list();break;
        case TRACK_LIST:listing();break;case NOW:now_playing();break;
    }
    if(player.current>=0) disc();
    if(player.notice) {
        for(int x=0;x<30;x++) put(x,17,' ',INK);
        center(17,player.save_failed?"Flash save failed":"Liked Songs updated",player.save_failed?GOLD:MINT);
    }
    volatile uint16_t *dst=(volatile uint16_t *)0x0600f800;
    for(int y=0;y<20;y++) for(int x=0;x<30;x++) dst[y*32+x]=map[y][x];
}
static int handheld_pixel(int x,int y) {
    int side=x<40?x:79-x;
    int edge=y<7?9-y:y>30?2+(y-30)/2:2;
    if(y<2 || y>37 || side<edge) return 0;
    if(y<=3 || y>=36 || side<edge+2) return 1;
    if(x>=20 && x<=59 && y>=6 && y<=31)
        return x<=22 || x>=57 || y<=8 || y>=29 ||
               (x>=36 && x<=38 && y>=14 && y<=23) ||
               (x>=38 && x<=46 && y>=12 && y<=15) ||
               (x>=44 && x<=46 && y>=14 && y<=21) ||
               (x>=32 && x<=37 && y>=22 && y<=25) ||
               (x>=40 && x<=45 && y>=20 && y<=23);
    if((x>=9 && x<=12 && y>=13 && y<=24) || (x>=5 && x<=16 && y>=17 && y<=20)) return 1;
    int dx=x-(x<68?64:72),dy=y-(x<68?21:15);
    return dx*dx+dy*dy<=6 || (y==31 && (x==10 || x==14));
}
static int disc_pixel(int x,int y,int phase) {
    static const int dx[]={5,4,0,-4,-5,-4,0,4};
    static const int dy[]={0,4,5,4,0,-4,-5,-4};
    x-=7; y-=7;
    int r=x*x+y*y;
    if(r>49 || r<2) return 0;
    if(r>=37 || r<=6) return 1;
    int u=x-dx[phase],v=y-dy[phase];
    return u*u+v*v<=5;
}
static const uint8_t *glyph(int c) {
    if(c>='A' && c<='Z') return letters[c-'A'];
    if(c>='a' && c<='z') return lower[c-'a'];
    if(c>='0' && c<='9') return digits[c-'0'];
    for(int i=0;punctuation[i];i++) if(c==punctuation[i]) return marks[i];
    return marks[0];
}
void display_init(void) {
    REG16(0x04000000)=0x80;
    volatile uint16_t *pal=(volatile uint16_t *)0x05000000;
    enum {base=0x20e5};
    static const uint16_t colors[]={0x7fbd,0x5ed2,0x4ff2,base,0x7fff,0x32df};
    for(int i=0;i<6;i++) {pal[i*16+1]=colors[i];pal[i*16+2]=(i==SELECTED)?0x4ff2:base;}
    pal[0]=base;
    volatile uint16_t *v=(volatile uint16_t *)0x06000000;
    static const uint8_t heart[]={0,0x36,0x7f,0x7f,0x3e,0x1c,8,0};
    for(int c=0;c<HANDHELD+50;c++) for(int y=0;y<8;y++) for(int half=0;half<2;half++) {
        unsigned bits=0;
        for(int i=0;i<4;i++) {
            int x=half*4+i,lit=0;
            if(c<128 && x>0 && x<=5) lit=(glyph(c)[x-1]>>y)&1;
            if(c==HEART) lit=(heart[y]>>x)&1;
            if(c==TRIANGLE) lit=x>=2 && x<=5 && y>=x-1 && y<=8-x;
            if(c==RULE || c==BAR_OFF) lit=y==4;
            if(c==BAR_ON) lit=y>=3 && y<=5;
            if(c>=NOTE && c<DISC) {
                int h=y-(c-NOTE);
                lit=(h>=0 && h<=4 && x==4) || (h==0 && x>=4 && x<=6) ||
                    (h>=3 && h<=5 && x>=1 && x<=3);
            }
            if(c>=DISC && c<HANDHELD) {
                int t=c-DISC;
                lit=disc_pixel(x+(t%2)*8,y+(t/2%2)*8,t/4);
            }
            if(c>=HANDHELD) lit=handheld_pixel((c-HANDHELD)%10*8+x,(c-HANDHELD)/10*8+y);
            bits|=(lit?1u:2u)<<(4*i);
        }
        *v++=bits;
    }
    load_art();
    for(int i=0;i<16;i++) ((volatile uint16_t *)0x06000000)[TRANSPARENT_TILE*16+i]=0;
    REG16(0x0400000a)=(30<<8)|1;
    REG16(0x04000008)=31<<8;
    REG16(0x04000000)=0x1140; /* BG0 and 1D OBJ tiles */
}

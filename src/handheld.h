/* 80 x 48 home icon. Only the LCD tiles change after startup. */
enum {
    SHELL_EDGE=1, SHELL_SHADE, SHELL, SHELL_LIGHT, RIM, KEY_EDGE, KEY, KEY_LIGHT,
    GLASS, LCD, LCD_SHADE, LCD_INK, LCD_GLOW, LED, VENT
};
static const uint16_t handheld_colors[]={
    0, RGB(0x0c1125), RGB(0x474687), RGB(0x6965bc), RGB(0x9691eb),
    RGB(0xd9d9f8), RGB(0x262745), RGB(0xbabbd7), RGB(0xf8f7ff),
    RGB(0x323250), RGB(0xa0f2d0), RGB(0x72c8b5), RGB(0x184959),
    RGB(0xd6ffe2), RGB(0x9bff67), RGB(0x373367)
};

static int handheld_pixel(int x,int y) {
    static const uint8_t inset[]={
        40,40,40,19,15,7,5,3,2,2,1,1,1,1,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,1,
        2,2,3,3,4,5,6,8,10,13,16,20,26,40,40,40
    };
    int side=x<40?x:79-x;
    if(side<inset[y]) return 0;
    if(side==inset[y] || side<inset[y-1] || side<inset[y+1]) return SHELL_EDGE;
    if(y<=9 && side<16) return y==9?SHELL_SHADE:y==8?KEY:RIM;
    if(side==inset[y]+1 || side<inset[y-1]+1 || y==4) return SHELL_LIGHT;
    if(side<inset[y+2] || y>=42) return SHELL_SHADE;
    // Wide bezel with a recessed LCD and a small nameplate.
    if(side>=19 && y>=6 && y<=39) {
        if(side>=23 && y>=11 && y<=33)
            return y==11 || side==23 ? LCD_SHADE : LCD;
        if(y==36 && side>=31 && x%3!=0) return KEY;
        int edge=side-19+(y<=8?y-6:y>=37?39-y:3);
        if(edge<2) return SHELL;
        if(edge==2 || side==19 || y==6 || y==39) return KEY_EDGE;
        return GLASS;
    }
    if(x<19) {
        int dx=x>10?x-10:10-x,dy=y>21?y-21:21-y;
        if((dx<=2 && dy<=6) || (dx<=6 && dy<=2)) {
            if((dx==2 && dy>2) || (dy==2 && dx>2) || dx==6 || dy==6)
                return KEY_EDGE;
            if(y==16 || (y==20 && dx>1)) return KEY_LIGHT;
            return dx+dy<=1?RIM:KEY;
        }
        if(y>=30 && y<=35) {
            int d=x-(y<33?10:13);
            if(d>=0 && d<=3) return y%3==0?KEY_EDGE:y%3==1?RIM:SHELL_SHADE;
        }
    }
    if(x>60) {
        if(x==62 && (y==11 || y==12)) return LED;
        for(int i=0;i<2;i++) {
            int dx=x-(65+8*i),dy=y-(23-5*i),r=dx*dx+dy*dy;
            if(r<=12) return r>=9?KEY_EDGE:dy<0?KEY_LIGHT:KEY;
            if(r<=17) return SHELL_SHADE;
        }
        if(x>=63 && x<=71 && x%2 && y>=29 && y<=34-(x-63)/4)
            return y==29?SHELL_LIGHT:VENT;
    }
    return SHELL;
}

static int lcd_pixel(int mode,int x,int y) {
    static const uint16_t symbols[][16]={
        {0,0,0x1c00,0x1fe0,0x1fe0,0x10e0,0x1020,0x1020,
         0x1e20,0x1f20,0x1f38,0x0e3c,0x003c,0x0018,0,0},
        {0,0,0x0e70,0x1ff8,0x3ffc,0x3ffc,0x3ffc,0x3ffc,
         0x1ff8,0x0ff0,0x07e0,0x03c0,0x0180,0,0,0},
        {0,0x0800,0x1800,0x3e0c,0x1f1c,0x09b8,0x00e0,0x00c0,
         0x00e0,0x09b8,0x1f1c,0x3e0c,0x1800,0x0800,0,0}
    };
    if(symbols[mode][y]&(1<<x)) return LCD_INK;
    if(y && (symbols[mode][y-1]&(1<<x))) return LCD_GLOW;
    return LCD;
}

// Be Vietnam Pro, drawn for Vietnamese and its stacked accents. Licence: fonts/OFL.txt.
// The app carries the font files itself, so nothing has to be installed.
#include "van.h"
#pragma clang diagnostic ignored "-Wc23-extensions"
static const unsigned char regular[]={
#embed "fonts/BeVietnamPro-Regular.ttf"
},medium[]={
#embed "fonts/BeVietnamPro-Medium.ttf"
},semibold[]={
#embed "fonts/BeVietnamPro-SemiBold.ttf"
},bold[]={
#embed "fonts/BeVietnamPro-Bold.ttf"
},italic[]={
#embed "fonts/BeVietnamPro-BlackItalic.ttf"
};
void load_fonts(void){
    const struct { const void *p; DWORD n; } all[]={{regular,sizeof(regular)},{medium,sizeof(medium)},
        {semibold,sizeof(semibold)},{bold,sizeof(bold)},{italic,sizeof(italic)}};
    for(int i=0;i<5;i++){DWORD count=0;AddFontMemResourceEx((void*)all[i].p,all[i].n,NULL,&count);}
}

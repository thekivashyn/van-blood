// The word bank behind the rhyme panel, made by rhymes/make.py. SHA-256 of rhymes.bin:
// aa538f254f6b5605e94d24b11dbe67d8d4ae897d933c09e1b981a5d8804cd983
#include <stddef.h>
#include <string.h>
#pragma clang diagnostic ignored "-Wc23-extensions"
static const unsigned char bank[]={
#embed "rhymes.bin"
};
size_t win_bank(unsigned char *p,size_t n){
    if(n>=sizeof(bank))memcpy(p,bank,sizeof(bank));
    return sizeof(bank);
}

// Activation codes. codes.py makes them, and a slow one-way proof of each. The app carries only the
// proofs, so nobody can read codes out of it. license.blood knows what a code looks like.
#include "van.h"
#include <bcrypt.h>
#pragma clang diagnostic ignored "-Wc23-extensions"
static const unsigned char table[]={
#embed "codes.bin"
};
size_t win_codes(unsigned char *p,size_t n){
    if(n>=sizeof(table))memcpy(p,table,sizeof(table));
    return sizeof(table);
}
// Writes the 8 bytes that prove a code. Returns 0 if Windows cannot work them out.
size_t win_prove(Bytes p,size_t n,unsigned char *out,size_t room){
    static const char salt[]="VẦN 2026";
    return room>=8&&!BCryptDeriveKeyPBKDF2(BCRYPT_HMAC_SHA256_ALG_HANDLE,(PUCHAR)p,(ULONG)n,(PUCHAR)salt,sizeof(salt)-1,60000,out,8,0)?8:0;
}

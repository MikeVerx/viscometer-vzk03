#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace OtaManifest {
constexpr size_t MAX_TEXT=200;
constexpr size_t MAX_SIGNATURE=72;
constexpr size_t SLOT_SIZE=0x1f0000;

struct Release {
  char version[12]{};
  size_t bytes=0;
  uint8_t digest[32]{};
};

using VerifySignature=bool (*)(const uint8_t*,size_t,const uint8_t*,size_t);

inline bool parseDecimal(const char* text,size_t length,unsigned long max,unsigned long& result) {
  if(!length||(length>1&&text[0]=='0'))return false;
  result=0;
  for(size_t i=0;i<length;++i){
    if(text[i]<'0'||text[i]>'9')return false;
    const unsigned digit=text[i]-'0';
    if(result>(max-digit)/10)return false;
    result=result*10+digit;
  }
  return true;
}

inline bool versionCode(const char* value,size_t length,unsigned long& result) {
  result=0;
  const char* part=value;
  const char* end=value+length;
  for(unsigned i=0;i<3;++i){
    const char* dot=i<2?static_cast<const char*>(memchr(part,'.',end-part)):end;
    unsigned long digit;
    if(!dot||!parseDecimal(part,dot-part,999,digit))return false;
    result=result*1000+digit;
    if(i<2)part=dot+1;
  }
  return true;
}

inline int hexDigit(char c) {
  if(c>='0'&&c<='9')return c-'0';
  if(c>='a'&&c<='f')return c-'a'+10;
  return -1;
}

inline bool verifiedRelease(const uint8_t* data,size_t size,const uint8_t* signature,size_t signatureSize,
                            const char* hardware,VerifySignature verify,Release& out) {
  if(!size||size>MAX_TEXT||signatureSize<8||signatureSize>MAX_SIGNATURE||
     !verify(data,size,signature,signatureSize))return false;
  const char* field=reinterpret_cast<const char*>(data);
  const char* end=field+size;
  const char* starts[4];
  size_t lengths[4];
  for(unsigned i=0;i<4;++i){
    const char* newline=static_cast<const char*>(memchr(field,'\n',end-field));
    if(!newline)return false;
    starts[i]=field;
    lengths[i]=newline-field;
    field=newline+1;
  }
  if(field!=end||lengths[3]!=strlen(hardware)||memcmp(starts[3],hardware,lengths[3])||
     lengths[0]>=sizeof(out.version)||lengths[2]!=64)return false;
  unsigned long code,bytes;
  if(!versionCode(starts[0],lengths[0],code)||
     !parseDecimal(starts[1],lengths[1],SLOT_SIZE,bytes)||bytes<65536)return false;
  Release parsed;
  memcpy(parsed.version,starts[0],lengths[0]);
  parsed.bytes=bytes;
  for(size_t i=0;i<sizeof(parsed.digest);++i){
    const int hi=hexDigit(starts[2][i*2]),lo=hexDigit(starts[2][i*2+1]);
    if(hi<0||lo<0)return false;
    parsed.digest[i]=static_cast<uint8_t>((hi<<4)|lo);
  }
  out=parsed;
  return true;
}

inline bool digestMatchesHex(const Release& release,const char* hex,size_t length) {
  if(length!=sizeof(release.digest)*2)return false;
  for(size_t i=0;i<sizeof(release.digest);++i){
    const int hi=hexDigit(hex[2*i]),lo=hexDigit(hex[2*i+1]);
    if(hi<0||lo<0||release.digest[i]!=(hi<<4|lo))return false;
  }
  return true;
}

inline bool imageMatches(const Release& release,size_t actualBytes,const uint8_t* digest) {
  return actualBytes==release.bytes&&memcmp(release.digest,digest,sizeof(release.digest))==0;
}
}

#pragma once
#include <Arduino.h>
#include <stdint.h>
// Byte-offset paging of HTTP responses for the encrypted BLE transport.
// One bounded page in RAM, even for long CSV exports.
struct RpcCapture {
 static constexpr unsigned PAGE_BYTES=4096;
 String body; size_t total=0,offset=0; int status=500; bool failed=false;
 void reset(size_t start){body="";failed=!body.reserve(PAGE_BYTES);total=0;offset=start;status=500;}
 void append(const String& part){size_t end=total+part.length(),a=total>offset?total:offset,b=end<offset+PAGE_BYTES?end:offset+PAGE_BYTES;if(a<b&&!failed)failed=!body.concat(part.c_str()+a-total,b-a);total=end;}
};

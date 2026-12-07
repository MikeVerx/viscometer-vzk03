#pragma once
#include <Arduino.h>
#include <stdint.h>
// Byte-offset paging of HTTP responses for the encrypted BLE transport.
// One bounded page in RAM, even for long CSV exports.
struct RpcCapture {
 static constexpr unsigned PAGE_BYTES=4096;
 String body; size_t total=0,offset=0; int status=500;
 void reset(size_t start){body="";body.reserve(PAGE_BYTES);total=0;offset=start;status=500;}
 void append(const String& part){size_t end=total+part.length(),a=total>offset?total:offset,b=end<offset+PAGE_BYTES?end:offset+PAGE_BYTES;if(a<b)body+=part.substring(a-total,b-total);total=end;}
};

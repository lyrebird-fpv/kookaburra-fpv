// SPDX-License-Identifier: GPL-2.0-only
// The arming detection (src/armed.h): made-up messages and screens, and random ones.
#include "armed.h"
#include <cassert>
#include <cstring>
typedef std::vector<uint8_t> B; B v1(int id,B p,char d='>'){B o{'$','M',uint8_t(d),uint8_t(p.size()),uint8_t(id)};o.insert(o.end(),p.begin(),p.end());uint8_t c=0;for(size_t i=3;i<o.size();i++)c^=o[i];o.push_back(c);return o;}
std::vector<uint16_t> scr(std::vector<std::string> r){std::vector<uint16_t> o{1,53,20};for(int y=0;y<20;y++)for(int x=0;x<53;x++)o.push_back(y<(int)r.size()&&x<(int)r[y].size()?r[y][x]:0);return o;}
int main(){ const uint64_t S=1000000; { Armed a; assert(!a.now(S)); a.screen(scr({"","   ARMED"}),S); assert(a.now(S+1)); a.screen(scr({"  03:25"}),2*S); assert(a.now(2*S)); a.screen(scr({"   DISARMED"}),3*S); assert(!a.now(3*S)); a.screen(scr({" ARMED "}),4*S); a.screen(scr({"   --- STATS ---"}),5*S); assert(!a.now(5*S)); a.screen(scr({" ALARMED X UNARMED"}),6*S); assert(!a.now(6*S)); a.screen(scr({" ARMED "}),7*S); assert(a.now(8*S)); assert(!a.now(40*S)); }
 B real{0x3e,1,0,0,0x21,0,0,0,0,0,0,0x12,0,0,0,0,0x1a,4,0x11,0,0,0}, on=real; on[6]=1; on[17]=on[18]=0;
 { Armed a; auto go=[&](B p,uint64_t t){B x=v1(101,p); a.bytes(x.data(),7,t); a.bytes(x.data()+7,x.size()-7,t);}; go(real,S); assert(!a.now(S)); go(on,2*S); assert(a.now(2*S)&&!strcmp(a.who(),"flight controller")); go(real,3*S); assert(!a.now(3*S)); a.screen(scr({" ARMED"}),4*S); assert(a.now(4*S)); go(real,5*S); assert(a.now(5*S)); go(on,6*S); go(real,7*S); assert(!a.now(7*S)); B x=v1(101,on); x[8]^=1; a.bytes(x.data(),x.size(),8*S); assert(!a.now(8*S)); B sh(on.begin(),on.begin()+10); go(sh,9*S); assert(a.now(9*S)); a.say(); }
 { Armed a; a.status(false,S); assert(!a.now(S)); a.status(true,2*S); assert(a.now(2*S)); a.status(false,3*S); assert(!a.now(3*S)); } 
 srand(1); Armed z; for(int i=0;i<200000;i++){B r(rand()%60);for(auto&c:r)c=rand()%5?rand():"$MX>e"[rand()%5]; z.bytes(r.data(),r.size(),S); B y(rand()%40); for(auto&c:y)c=rand(); if(i%50==0){B x=v1(rand()%2?101:150,y); z.bytes(x.data(),x.size(),S);} std::vector<uint16_t> q(rand()%40); for(auto&c:q)c=rand()%70; z.screen(q,S);} puts("arming tests ok"); }

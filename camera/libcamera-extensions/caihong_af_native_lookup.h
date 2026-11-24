/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <cstdint>
#include <optional>
namespace libcamera::caihong {
/* Original CC528/43D8C nested lookup. An absent outer key is inserted even
 * when the inner lookup misses. Backend provides memory and allocation only. */
struct NativeFocusLookup {
 template<class Memory>static void rotate(Memory&m,uint64_t node,bool left){
  uint64_t child=m.q(node+(left?8:0)),inside=m.q(child+(left?0:8));m.q(node+(left?8:0),inside);if(inside)m.q(inside+16,node);
  uint64_t parent=m.q(node+16);m.q(child+16,parent);m.q(parent+(m.q(parent)==node?0:8),child);m.q(child+(left?0:8),node);m.q(node+16,child);
 }
 template<class Memory>static void balance(Memory&m,uint64_t root,uint64_t node){
  m.b(node+24,node==root);
  while(node!=root){uint64_t parent=m.q(node+16);if(m.b(parent+24))return;uint64_t grand=m.q(parent+16);bool parentLeft=m.q(grand)==parent;uint64_t uncle=m.q(grand+(parentLeft?8:0));
   if(uncle&&!m.b(uncle+24)){m.b(parent+24,1);m.b(uncle+24,1);m.b(grand+24,grand==root);node=grand;continue;}
   if((m.q(parent)==node)!=parentLeft){rotate(m,parent,parentLeft);parent=node;}
   m.b(parent+24,1);m.b(grand+24,0);rotate(m,grand,!parentLeft);return;
  }
 }
 template<class Memory>static std::optional<uint64_t> lookup(Memory&m,uint64_t container,uint32_t outer,uint32_t inner){
  uint64_t sentinel=container+4088,slot=sentinel,parent=sentinel,node=m.q(slot);unsigned budget=4096;
  while(node){if(!budget--)return std::nullopt;uint32_t key=m.w(node+32);if(key==outer)break;parent=node;slot=node+(key<outer?8:0);node=m.q(slot);}
  if(!node){node=m.allocate(64);if(!node)return std::nullopt;m.w(node+32,outer);m.q(node+56,0);m.q(node,0);m.q(node+8,0);m.q(node+16,parent);m.q(node+48,0);m.q(node+40,node+48);m.q(slot,node);
   uint64_t begin=m.q(container+4080),left=m.q(begin);if(left)m.q(container+4080,left);
   balance(m,m.q(sentinel),node);m.q(container+4096,m.q(container+4096)+1u);
  }
  uint64_t end=node+48,candidate=end,current=m.q(end);budget=4096;
  while(current){if(!budget--)return std::nullopt;uint32_t key=m.w(current+32);if(key>=inner)candidate=current;current=m.q(current+(key<inner?8:0));}
  if(candidate==end||m.w(candidate+32)>inner)return uint64_t(0);
  return candidate+40;
 }
};
} // namespace libcamera::caihong

#include <string>
#include "RingBufWrapper.hpp"
namespace RW = RingBufWrapper;
struct O { int a; char b[60]; };
int main(){
  RW::RingBuf<RW::RingBufType::Spsc, O, 8> r; r.Init(nullptr, MAP_MALLOC, 0);
  const O c{}; 
#ifdef CONSTPUSH
  r.Push(c);            // doc says const accepted
#endif
#ifdef STRPUSH
  RW::RingBuf<RW::RingBufType::Spsc, std::string, 8> s; s.Init(nullptr, MAP_MALLOC, 0);
  std::string x(100,'x'); s.Push(x); std::string y; s.Pop(y);   // memcpy of non-trivially-copyable -> double free
#endif
#ifdef RVALPUSH
  r.Push(O{});
#endif
  return 0; }

#include "core.hpp"
#include <iostream>
#include <cstdlib>
int count=0;
void expect(bool b,const char* desc){++count;if(!b){std::cerr<<"FAIL "<<desc<<"\n";std::exit(1);}}
int main(){
  using namespace knv;
  expect(program_url("lv12345")=="https://live.nicovideo.jp/watch/lv12345","ID");
  expect(program_url(" https://live.nicovideo.jp/watch/lv12345?ref=abc ")=="https://live.nicovideo.jp/watch/lv12345","canonical");
  expect(program_url("https://live2.nicovideo.jp/watch/lv12345")=="https://live.nicovideo.jp/watch/lv12345","live2");
  for(auto *bad:{"","lv","lv1; echo","https://example.com/watch/lv1","https://live.nicovideo.jp.evil/watch/lv1","http://live.nicovideo.jp/watch/lv1","lv1/","lv1#x","lv12345456789012345678901"})expect(program_url(bad).empty(),bad);
  expect(retry_delay(0)==2&&retry_delay(1)==4&&retry_delay(3)==16&&retry_delay(10)==60,"backoff");
  for(unsigned i=0;i<4;++i){auto c=grid_cell(i,1920,1080);expect(c.x==(i%2)*960&&c.y==(i/2)*540&&c.w==960&&c.h==540,"grid");}
  expect(volume(-1)==0&&volume(101)==1&&volume(75)==.75f,"volume");
  std::cout<<"PASS "<<count<<" checks\n";
}

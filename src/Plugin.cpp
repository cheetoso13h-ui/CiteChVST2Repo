#include "DistrhoPlugin.hpp"
#include <algorithm>
START_NAMESPACE_DISTRHO
class CiteChordPlugin final : public Plugin {
public:
 CiteChordPlugin():Plugin(0,0,0){}
protected:
 const char* getLabel()const override{return "CiteChord";}
 const char* getMaker()const override{return "CiteChord";}
 const char* getDescription()const override{return "Offline chord analysis and MIDI drag export";}
 const char* getLicense()const override{return "Original project source";}
 uint32_t getVersion()const override{return d_version(0,3,0);}
 int64_t getUniqueId()const override{return d_cconst('C','t','C','3');}
 void initParameter(uint32_t,Parameter&)override{}
 float getParameterValue(uint32_t)const override{return 0;}
 void setParameterValue(uint32_t,float)override{}
 void run(const float** in,float** out,uint32_t n)override{
  for(int c=0;c<2;++c)if(out[c]&&out[c]!=in[c]){if(in[c])std::copy_n(in[c],n,out[c]);else std::fill_n(out[c],n,0.f);}
 }
};
Plugin* createPlugin(){return new CiteChordPlugin;}
END_NAMESPACE_DISTRHO

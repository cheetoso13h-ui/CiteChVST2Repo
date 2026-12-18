#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <commdlg.h>
#include <shlobj.h>
#include <ole2.h>
#include "DistrhoUI.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <atomic>
#include <stdexcept>
#include <functional>
namespace fs=std::filesystem;
static int moduleAnchor;
static fs::path moduleDir(){
 HMODULE m=nullptr; wchar_t path[32768]{};
 GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&moduleAnchor),&m);
 GetModuleFileNameW(m,path,32768); return fs::path(path).parent_path();
}
static std::string utf8(const std::wstring& s){
 if(s.empty())return {};int n=WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);
 std::string a(n,'\0');WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),a.data(),n,nullptr,nullptr);return a;
}
static std::wstring q(const fs::path& p){return L"\""+p.wstring()+L"\"";}
static fs::path pickFile(HWND parent){
 wchar_t path[32768]{};OPENFILENAMEW o{};o.lStructSize=sizeof(o);o.hwndOwner=parent;o.lpstrFile=path;o.nMaxFile=32768;
 o.lpstrFilter=L"Audio / MIDI\0*.wav;*.flac;*.mp3;*.ogg;*.aif;*.aiff;*.mid;*.midi\0All files\0*.*\0";o.Flags=OFN_FILEMUSTEXIST|OFN_EXPLORER|OFN_NOCHANGEDIR;
 return GetOpenFileNameW(&o)?fs::path(path):fs::path();
}
static fs::path uniqueDir(){
 wchar_t path[32768]{};DWORD n=GetTempPathW(32768,path);if(!n||n>=32768)throw std::runtime_error("No temporary directory");
 static std::atomic<unsigned> num{0};
 auto out=fs::path(path)/(L"CiteChord_"+std::to_wstring(GetCurrentProcessId())+L"_"+std::to_wstring(GetTickCount64())+L"_"+std::to_wstring(num++));fs::create_directories(out);return out;
}
static std::vector<std::string> split(const std::string& line){
 std::vector<std::string> v;std::stringstream s(line);std::string x;while(std::getline(s,x,'\t'))v.push_back(x);return v;
}
class DragSource: public IDropSource{
 LONG refs=1;
public:
 HRESULT STDMETHODCALLTYPE QueryInterface(REFIID i,void** p)override{if(!p)return E_POINTER;*p=nullptr;if(IsEqualIID(i,IID_IUnknown)||IsEqualIID(i,IID_IDropSource)){*p=static_cast<IDropSource*>(this);AddRef();return S_OK;}return E_NOINTERFACE;}
 ULONG STDMETHODCALLTYPE AddRef()override{return InterlockedIncrement(&refs);}
 ULONG STDMETHODCALLTYPE Release()override{LONG n=InterlockedDecrement(&refs);if(!n)delete this;return n;}
 HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escape,DWORD keys)override{if(escape)return DRAGDROP_S_CANCEL;if(!(keys&MK_LBUTTON))return DRAGDROP_S_DROP;return S_OK;}
 HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD)override{return DRAGDROP_S_USEDEFAULTCURSORS;}
};
static HRESULT dragFile(const fs::path& path){
 HRESULT init=OleInitialize(nullptr);if(FAILED(init))return init;
 PIDLIST_ABSOLUTE pidl=nullptr;IShellFolder* folder=nullptr;PCUITEMID_CHILD child=nullptr;IDataObject* data=nullptr;
 HRESULT hr=SHParseDisplayName(path.c_str(),nullptr,&pidl,0,nullptr);
 if(SUCCEEDED(hr))hr=SHBindToParent(pidl,IID_IShellFolder,reinterpret_cast<void**>(&folder),&child);
 if(SUCCEEDED(hr))hr=folder->GetUIObjectOf(nullptr,1,&child,IID_IDataObject,nullptr,reinterpret_cast<void**>(&data));
 if(SUCCEEDED(hr)){DragSource* source=new DragSource;DWORD effect=0;hr=DoDragDrop(data,source,DROPEFFECT_COPY,&effect);source->Release();}
 if(data)data->Release();if(folder)folder->Release();if(pidl)CoTaskMemFree(pidl);OleUninitialize();return hr;
}
START_NAMESPACE_DISTRHO
using namespace DGL;
namespace{
struct Box{float x,y,w,h;bool hit(float a,float b)const{return a>=x&&a<x+w&&b>=y&&b<y+h;}};
const Color bg(16,25,31),panel(26,40,47),line(48,67,74),txt(225,236,233),muted(160,183,185),teal(96,216,191),selected(40,95,84);
const Color colors[]={Color(52,126,114),Color(82,123,175),Color(171,136,72),Color(128,94,156),Color(57,124,155)};
struct Chord{double a,b;std::string name,bass,confidence,alt;};
struct Section{double a,b;std::string name,bars,reps,file;};
std::string num(double d,int n=2){char b[64];std::snprintf(b,sizeof(b),"%.*f",n,d);return b;}
std::string noteName(int n){static const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};return n<0?"-":std::string(names[n%12])+std::to_string(n/12-1);}
}
class ChordUI final:public UI{
 fs::path source,harm,bass,drums,out;HANDLE worker=nullptr;float progress=0;std::string status="Open audio or MIDI to start",key="-";double bpm=0,duration=0,bpmOverride=0,offset=-1;int meter=4,sub=2;bool standard=false;
 std::vector<Chord> chords;std::vector<Section> sections;std::vector<float> waveform;int sel=0,chordPage=0,sectPage=0,drag=-1;float dragX=0,dragY=0;bool running=false;
public:
 ChordUI():UI(1180,760){loadSharedResources();fontFace(NANOVG_DEJAVU_SANS_TTF);}
 ~ChordUI()override{if(worker){if(running)TerminateProcess(worker,1);CloseHandle(worker);}}
protected:
 void parameterChanged(uint32_t,float)override{}
 void uiIdle()override{
  if(!worker||!running)return;
  std::ifstream f(out/"progress.txt");std::string s;if(std::getline(f,s)){auto p=split(s);if(p.size()>=2)try{progress=std::stof(p[0]);status=p[1];}catch(...){}}
  DWORD code=STILL_ACTIVE;
  if(GetExitCodeProcess(worker,&code)&&code!=STILL_ACTIVE){
   CloseHandle(worker);worker=nullptr;running=false;
   if(code==0&&fs::exists(out/"done.txt")){try{readResult();status="Analysis ready. Drag MIDI into FL Studio.";progress=1;}catch(const std::exception& e){status=e.what();}}
   else{status="Analysis failed. See error.txt in output folder.";progress=0;}
  }
  repaint();
 }
 void onNanoDisplay()override{
  rect({0,0,1180,760},bg);
  for(auto b:{Box{31,18,12,5},Box{46,18,14,5},Box{25,27,12,5},Box{25,36,12,5},Box{31,45,12,5},Box{46,45,14,5}})rect(b,teal);
  text(76,34,"CITECHORD",28,txt);text(298,35,"/ HARMONIC STRUCTURE",12,muted);
  text(1158,34,"BPM "+(bpm>0?num(bpm):"-")+"  |  KEY "+key+"  |  SECTIONS "+std::to_string(sections.size()),13,teal,ALIGN_RIGHT|ALIGN_MIDDLE);
  button({22,69,150,31},"Open audio / MIDI");field({180,69,738,31},source.empty()?"Choose audio or MIDI":utf8(source.filename().wstring()));button({926,69,104,31},running?"WORKING":"ANALYZE",true);button({1038,69,120,31},"Export MIDI");
  text(22,119,"OPTIONAL STEMS",11,muted);
  fs::path paths[]={harm,bass,drums};const char* labels[]={"Harmony","Bass","Drums"};for(int i=0;i<3;++i){float x=146+i*237;button({x,104,75,30},labels[i]);field({x+79,104,148,30},paths[i].empty()?"-":utf8(paths[i].filename().wstring()));}
  button({862,104,130,30},"Clear stems");
  text(22,159,"BPM",12,muted);button({70,145,30,29},"-");field({103,145,75,29},bpmOverride?num(bpmOverride,0):"Auto");button({181,145,30,29},"+");
  text(230,159,"Start sec",12,muted);button({304,145,30,29},"-");field({337,145,72,29},offset<0?"Auto":num(offset,2));button({412,145,30,29},"+");
  text(460,159,"Beats/bar",12,muted);button({535,145,55,29},std::to_string(meter)+" v");
  text(612,159,"Resolution",12,muted);button({693,145,55,29},std::to_string(sub)+" v");
  text(765,159,"Voicing",12,muted);button({828,145,128,29},standard?"standard":"detected");
  button({978,145,180,29},"Reset timing");
  timeline();
  text(22,414,"DETECTED CHORDS",15,txt);text(753,414,"SECTIONS / REPEATS",15,txt);
  button({627,400,49,26},"Prev");button({681,400,49,26},"Next");button({1053,400,49,26},"Prev");button({1107,400,49,26},"Next");
  rect({22,430,713,197},panel);rect({753,430,405,197},panel);
  tableHead({22,430,713,27},{32,159,265,332,444},{"Time","Chord","Bass","Confidence","Alternative interpretation"});
  tableHead({753,430,405,27},{763,856,931,1033},{"Pattern","Bars","Repeats","Start (s)"});
  for(int j=0;j<6&&chordPage+j<int(chords.size());++j){const auto& c=chords[chordPage+j];float y=457+j*27;rect({23,y,711,26},bg);text(32,y+13,num(c.a)+"-"+num(c.b),12,txt);text(159,y+13,c.name,12,txt);text(265,y+13,c.bass,12,txt);text(332,y+13,c.confidence,12,txt);text(444,y+13,c.alt.substr(0,40),11,muted);}
  for(int j=0;j<6&&sectPage+j<int(sections.size());++j){int k=sectPage+j;const auto& s=sections[k];float y=457+j*27;rect({754,y,403,26},k==sel?selected:bg);text(763,y+13,s.name,12,txt);text(856,y+13,s.bars,12,txt);text(931,y+13,s.reps,12,txt);text(1033,y+13,num(s.a),12,txt);}
  rect({22,645,1136,57},panel,4);text(36,674,"DRAG MIDI TO DAW",12,teal);
  const char* ds[]={"::  Full arrangement .MID","::  Selected section .MID","::  One cycle .MID","::  Bass only .MID"};for(int i=0;i<4;++i)button(dragBox(i),ds[i],!chords.empty()&&!running);
  text(1146,674,sections.empty()?"Analyze first":sections[sel].name+" selected",10,muted,ALIGN_RIGHT|ALIGN_MIDDLE);
  text(22,732,status.substr(0,125),11,muted);rect({978,727,180,9},line,3);rect({978,727,180*progress,9},teal,3);
 }
 bool onMouse(const MouseEvent& e)override{
  float x=e.pos.getX(),y=e.pos.getY();if(!e.press){drag=-1;return false;}if(e.button!=1||running)return false;
  auto hit=[&](Box b){return b.hit(x,y);};
  if(hit({22,69,150,31})){choose(source);}
  else if(hit({926,69,104,31}))start();
  else if(hit({1038,69,120,31})){if(!out.empty()){auto dir=out/(standard?"standard":"detected");if(!fs::exists(dir))dir=out;ShellExecuteW(nullptr,L"open",dir.c_str(),nullptr,nullptr,SW_SHOWNORMAL);}}
  else if(hit({146,104,75,30}))choose(harm);
  else if(hit({383,104,75,30}))choose(bass);
  else if(hit({620,104,75,30}))choose(drums);
  else if(hit({862,104,130,30})){harm.clear();bass.clear();drums.clear();}
  else if(hit({70,145,30,29}))bpmOverride=bpmOverride<=30?0:(bpmOverride?bpmOverride-1:0);
  else if(hit({181,145,30,29}))bpmOverride=bpmOverride?std::min(300.,bpmOverride+1):std::max(30.,bpm>0?std::round(bpm):120.);
  else if(hit({304,145,30,29}))offset=offset<=0?-1:std::max(0.,offset-.05);
  else if(hit({412,145,30,29}))offset=offset<0?0:offset+.05;
  else if(hit({535,145,55,29}))meter=meter==7?3:meter+1;
  else if(hit({693,145,55,29}))sub=sub==1?2:sub==2?4:1;
  else if(hit({828,145,128,29}))standard=!standard;
  else if(hit({978,145,180,29})){bpmOverride=0;offset=-1;}
  else if(hit({627,400,49,26}))chordPage=std::max(0,chordPage-6);
  else if(hit({681,400,49,26}))chordPage=std::min(std::max(0,int(chords.size())-6),chordPage+6);
  else if(hit({1053,400,49,26}))sectPage=std::max(0,sectPage-6);
  else if(hit({1107,400,49,26}))sectPage=std::min(std::max(0,int(sections.size())-6),sectPage+6);
  else if(hit({753,457,405,162})){int i=sectPage+int((y-457)/27);if(i<int(sections.size()))sel=i;}
  else {for(int i=0;i<4;++i)if(dragBox(i).hit(x,y)&&!chords.empty()){drag=i;dragX=x;dragY=y;repaint();return true;}return false;}
  repaint();return true;
 }
 bool onMotion(const MotionEvent& e)override{
  if(drag<0)return false;float x=e.pos.getX(),y=e.pos.getY();
  if(std::hypot(x-dragX,y-dragY)<5)return true;
  int i=drag;drag=-1;auto p=midiPath(i);if(!p.empty()&&fs::exists(p)){HRESULT r=dragFile(p);if(FAILED(r))status="Drag failed. Use Export MIDI to open the MIDI folder.";else status="MIDI drag completed or cancelled.";}else status="No MIDI file for this selection.";repaint();return true;
 }
private:
 void rect(Box b,Color c,float radius=0){beginPath();if(radius>0)roundedRect(b.x,b.y,b.w,b.h,radius);else NanoVG::rect(b.x,b.y,b.w,b.h);fillColor(c);fill();}
 void text(float x,float y,const std::string& s,float n,Color c,int align=ALIGN_LEFT|ALIGN_MIDDLE){fontFace(NANOVG_DEJAVU_SANS_TTF);fontSize(n);textAlign(align);fillColor(c);NanoVG::text(x,y,s.c_str(),nullptr);}
 void button(Box b,const std::string& s,bool active=false){rect(b,active?selected:line,3);text(b.x+b.w/2,b.y+b.h/2,s,12,active?teal:txt,ALIGN_CENTER|ALIGN_MIDDLE);}
 void field(Box b,const std::string& s){rect(b,line,2);rect({b.x+1,b.y+1,b.w-2,b.h-2},bg,2);text(b.x+7,b.y+b.h/2,s.substr(0,size_t(std::max(1.f,b.w/7))),12,muted);}
 void tableHead(Box b,std::vector<float> x,std::vector<std::string> labels){rect(b,line);for(size_t i=0;i<labels.size();++i)text(x[i],b.y+13,labels[i],11,teal);}
 Box dragBox(int i){static Box b[]={{198,655,193,37},{400,655,193,37},{602,655,144,37},{755,655,143,37}};return b[i];}
 void timeline(){
  rect({22,190,1136,204},panel,3);text(36,204,"SOURCE AUDIO",11,muted);text(36,299,"HARMONY",11,muted);text(36,352,"PATTERNS",11,muted);
  if(duration<=0)return;auto pos=[&](double s){return float(38+1104*s/duration);};
  for(size_t i=0;i<waveform.size();++i){float x=38+1104.f*i/std::max<size_t>(1,waveform.size()),a=std::min(1.f,waveform[i])*35;beginPath();moveTo(x,252-a);lineTo(x,252+a);strokeColor(teal);strokeWidth(1);stroke();}
  for(const auto& c:chords){float a=pos(c.a),b=pos(c.b);unsigned idx=unsigned(std::hash<std::string>{}(c.name)%5);rect({a,310,std::max(1.f,b-a-1),31},colors[idx]);if(b-a>28)text((a+b)/2,325,c.name,10,txt,ALIGN_CENTER|ALIGN_MIDDLE);}
  for(const auto& s:sections){float a=pos(s.a),b=pos(s.b);unsigned idx=unsigned(std::hash<std::string>{}(s.name)%5);rect({a,365,std::max(1.f,b-a-1),20},colors[idx]);if(b-a>25)text((a+b)/2,375,s.name+(s.reps=="1"?"":" x"+s.reps),10,txt,ALIGN_CENTER|ALIGN_MIDDLE);}
 }
 void choose(fs::path& p){auto x=pickFile(GetForegroundWindow());if(!x.empty())p=x;}
 fs::path midiPath(int mode){
  if(out.empty())return {};auto folder=out/(standard?"standard":"detected");if(mode==0)return folder/"01_Full_Arrangement.mid";if(mode==3)return folder/"02_Bass_Only.mid";if(sections.empty())return {};
  auto& s=sections[sel];return folder/(mode==1?s.file:"Unique_"+s.name+".mid");
 }
 void start(){
  if(source.empty()){status="Choose audio or MIDI first";return;}
  auto exe=moduleDir()/L"CiteChordEngine"/L"CiteChordEngine.exe";if(!fs::exists(exe)){status="Missing CiteChordEngine folder beside the DLL.";return;}
  try{
   out=uniqueDir();std::wstring cmd=q(exe)+L" --source "+q(source)+L" --out "+q(out)+L" --meter "+std::to_wstring(meter)+L" --subdivision "+std::to_wstring(sub);
   if(bpmOverride>0)cmd+=L" --bpm "+std::to_wstring(bpmOverride);
   if(offset>=0)cmd+=L" --offset "+std::to_wstring(offset);
   if(!harm.empty())cmd+=L" --harmonic "+q(harm);if(!bass.empty())cmd+=L" --bass "+q(bass);if(!drums.empty())cmd+=L" --drums "+q(drums);
   STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
   if(!CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,exe.parent_path().c_str(),&si,&pi)){status="Could not start analysis engine.";return;}
   CloseHandle(pi.hThread);worker=pi.hProcess;running=true;status="Starting analysis...";progress=0;chords.clear();sections.clear();waveform.clear();duration=0;sel=chordPage=sectPage=0;
  }catch(const std::exception& e){status=e.what();}
 }
 void readResult(){
  std::ifstream f(out/"ui.tsv");std::string line;while(std::getline(f,line)){if(!line.empty()&&line.back()=='\r')line.pop_back();auto v=split(line);if(v.empty())continue;
   if(v[0]=="INFO"&&v.size()>=5){bpm=std::stod(v[1]);duration=std::stod(v[2]);key=v[3];}
   else if(v[0]=="WAVE"){for(size_t i=1;i<v.size();++i)waveform.push_back(std::stof(v[i]));}
   else if(v[0]=="CHORD"&&v.size()>=6)chords.push_back({std::stod(v[1]),std::stod(v[2]),v[3],noteName(std::stoi(v[4])),num(std::stod(v[5])*100,0)+"%",v.size()>6?v[6]:""});
   else if(v[0]=="SECTION"&&v.size()>=7)sections.push_back({std::stod(v[1]),std::stod(v[2]),v[3],v[4],v[5],v[6]});
  }
 }
};
UI* createUI(){return new ChordUI;}
END_NAMESPACE_DISTRHO

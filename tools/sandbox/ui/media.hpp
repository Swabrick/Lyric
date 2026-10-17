// Sandbox-only: builds tagged WAV files (ID3 title/artist/album/year, cover art, LRC sidecar).
#pragma once
#include "support/SyntheticMusic.hpp"
#include "support/WavWriter.hpp"
#include <QBuffer>
#include <QImage>
#include <QPainter>
#include <QLinearGradient>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
using Bytes = std::vector<std::uint8_t>;
inline void app(Bytes& o,const std::string& s){o.insert(o.end(),s.begin(),s.end());}
inline void ss(Bytes& o,std::uint32_t v){o.push_back((v>>21)&0x7F);o.push_back((v>>14)&0x7F);o.push_back((v>>7)&0x7F);o.push_back(v&0x7F);}
inline Bytes frame(const std::string& id,const Bytes& p){Bytes f;app(f,id);ss(f,p.size());f.push_back(0);f.push_back(0);f.insert(f.end(),p.begin(),p.end());return f;}
inline Bytes text(const std::string& id,const std::string& t){Bytes p{3};app(p,t);return frame(id,p);}
inline Bytes pic(const Bytes& img){Bytes p{0};app(p,"image/png");p.push_back(0);p.push_back(3);p.push_back(0);p.insert(p.end(),img.begin(),img.end());return frame("APIC",p);}
inline Bytes withId3(Bytes wav,const std::vector<Bytes>& frames){
  Bytes body; for(auto&f:frames) body.insert(body.end(),f.begin(),f.end());
  Bytes tag; app(tag,"ID3"); tag.push_back(4);tag.push_back(0);tag.push_back(0); ss(tag,body.size()); tag.insert(tag.end(),body.begin(),body.end());
  Bytes ch; app(ch,"id3 "); for(int i=0;i<4;i++) ch.push_back((tag.size()>>(8*i))&0xFF); ch.insert(ch.end(),tag.begin(),tag.end()); if(tag.size()%2) ch.push_back(0);
  wav.insert(wav.begin()+36,ch.begin(),ch.end()); std::uint32_t rs=wav.size()-8; for(int i=0;i<4;i++) wav[4+i]=(rs>>(8*i))&0xFF; return wav;}
inline Bytes coverPng(QColor top,QColor mid,QColor bottom){
  QImage img(600,600,QImage::Format_RGB32); QPainter p(&img);
  QLinearGradient g(0,0,0,600); g.setColorAt(0,top); g.setColorAt(0.55,mid); g.setColorAt(1,bottom); p.fillRect(img.rect(),g);
  p.setPen(Qt::NoPen); p.setBrush(QColor(255,220,170,230)); p.drawEllipse(QPointF(430,330),38,38);
  p.setBrush(QColor(14,12,16)); QPolygonF person; person<<QPointF(120,600)<<QPointF(150,420)<<QPointF(210,330)<<QPointF(280,310)<<QPointF(340,380)<<QPointF(380,600); p.drawPolygon(person);
  p.drawEllipse(QPointF(250,300),55,62); p.end();
  QByteArray ba; QBuffer b(&ba); b.open(QIODevice::WriteOnly); img.save(&b,"PNG"); return Bytes(ba.begin(),ba.end());}
struct TrackSpec{std::string file,title,artist,album;int year;double freq;double seconds;QColor a,b,c;std::string lrc;};
inline std::string makeTrack(const std::filesystem::path& dir,const TrackSpec& t){
  std::filesystem::create_directories(dir);
  auto samples=lyric::testing::makeSineSamples(t.freq,0.25,44100,t.seconds,2);
  Bytes wav=lyric::testing::makeWavBytes(samples,44100,2);
  wav=withId3(wav,{text("TIT2",t.title),text("TPE1",t.artist),text("TALB",t.album),text("TDRC",std::to_string(t.year)),pic(coverPng(t.a,t.b,t.c))});
  auto path=dir/t.file; std::ofstream(path,std::ios::binary).write((const char*)wav.data(),wav.size());
  if(!t.lrc.empty()){auto l=path; l.replace_extension(".lrc"); std::ofstream(l)<<t.lrc;}
  return path.string();}
inline std::vector<std::string> makeAlbum(const std::filesystem::path& dir){
  std::string lrc="[00:00.50]The city lights, they whisper your name\n[00:03.00]In every beat, I find my way\n[00:06.00]Through the noise, through the same\n[00:09.00]I keep on playing, finding my lane\n[00:12.00]Neon rivers run beneath the sky\n[00:15.00]And I'm still chasing the sunrise\n[00:18.00]Hold on to the rhythm tonight\n";
  std::vector<TrackSpec> t={
   {"01.wav","Synthwave Rising","Modern & Sleek Design","Lantier",2024,330,40,QColor(60,70,110),QColor(214,140,110),QColor(40,24,30),lrc},
   {"02.wav","Midnight Drive","Lantier","Lantier",2024,392,30,QColor(30,40,70),QColor(120,90,120),QColor(20,16,28),""},
   {"03.wav","Better Days","Urban Lo-Fi Beats","Chill Sessions",2023,440,30,QColor(90,60,50),QColor(200,160,120),QColor(30,22,20),""},
   {"04.wav","Lost in Thoughts","Chill Vibes","Chill Sessions",2023,494,30,QColor(40,60,70),QColor(110,150,160),QColor(18,26,30),""},
   {"05.wav","Ocean Eyes","Lantier","Lantier",2022,523,30,QColor(30,70,100),QColor(90,150,190),QColor(14,24,36),""}};
  std::vector<std::string> out; for(auto&x:t) out.push_back(makeTrack(dir,x)); return out;}

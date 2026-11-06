#include "YtWorker.hpp"
#include <QCoreApplication>
#include <QJsonArray>
#include <QElapsedTimer>
#include <iostream>
#include <thread>
#include <vector>
using namespace lyric::ui;
static int fails=0;
#define CHECK(c,msg) do{ if(!(c)){++fails; std::cout<<"FAIL "<<msg<<"\n";} else std::cout<<"ok   "<<msg<<"\n"; }while(0)
int main(int argc,char**argv){
  QCoreApplication app(argc,argv);
  auto yt=std::make_shared<YtDlp>();
  {
    YtWorkerPool pool(yt,2);
    pool.setPythonCandidates({"/usr/bin/python3"});
    pool.setScriptPath("/tmp/lyric_wk_worker.py");
    pool.start();
    QElapsedTimer t; t.start(); QString err; bool wf=false;
    auto a=pool.resolve("abc",20000,&err,&wf);
    CHECK(a && a->value("url").toString().contains("id=abc"), "first lookup returns the url");
    std::cout<<"  first lookup "<<t.elapsed()<<" ms; state "<<(int)pool.state()<<" "<<pool.detail().toStdString()<<"\n";
    CHECK(!a->contains("extra_junk"), "info trimmed");
    t.restart(); a=pool.resolve("def",20000,&err,&wf); CHECK(a.has_value(),"second lookup works"); std::cout<<"  warm lookup "<<t.elapsed()<<" ms\n";
    CHECK(t.elapsed()<1000,"warm lookup is quick");
    // parallel: 6 requests across 2 workers, 250ms each -> ~750ms
    t.restart(); std::vector<std::thread> th; std::atomic<int> okc{0};
    for(int i=0;i<6;i++) th.emplace_back([&,i]{ QString e; bool f; if(pool.resolve(QString("p%1").arg(i),20000,&e,&f)) ++okc; });
    for(auto&x:th) x.join();
    CHECK(okc==6,"six parallel lookups all answered"); std::cout<<"  6 parallel in "<<t.elapsed()<<" ms\n";
    CHECK(t.elapsed()<1500,"two helpers share the work");
    a=pool.flat("ytsearch4:foo",3,20000,&err,&wf);
    CHECK(a && a->value("entries").toArray().size()==3,"a flat listing (search) comes back with its entries and honours the count");
    a=pool.resolve("bad",20000,&err,&wf);
    CHECK(!a && !wf && err.contains("private"),"youtube-side error is not a helper failure");
    // helper dies mid-request
    a=pool.resolve("die",20000,&err,&wf);
    CHECK(!a && wf,"a helper that dies reports workerFailed");
    QThread::msleep(1200);
    a=pool.resolve("after",20000,&err,&wf);
    CHECK(a.has_value(),"the pool restarts a dead helper and carries on");
    // timeout of a stuck request abandons it
    t.restart(); a=pool.resolve("hang",1500,&err,&wf);
    CHECK(!a && t.elapsed()<3000,"a stuck lookup times out");
    QThread::msleep(1500);
    a=pool.resolve("again",20000,&err,&wf);
    CHECK(a.has_value(),"and the pool still works afterwards");
  }
  {  // shutting down while a look-up is waiting must not hang or leave the waiter blocked
    auto pool=std::make_unique<YtWorkerPool>(yt,2);
    pool->setPythonCandidates({"/usr/bin/python3"});
    pool->setScriptPath("/tmp/lyric_wk_worker3.py");
    pool->start();
    std::atomic<int> returned{0}; std::atomic<bool> gotAnswer{false};
    std::vector<std::thread> waiters;
    for(int i=0;i<3;i++) waiters.emplace_back([&,i]{ QString e; bool f=false; auto r=pool->resolve(i==0?"hang":QString("w%1").arg(i),60000,&e,&f); gotAnswer=gotAnswer||r.has_value(); ++returned; });
    QThread::msleep(700);
    QElapsedTimer t; t.start();
    pool.reset();
    for(auto&x:waiters) x.join();
    CHECK(returned==3,"every waiter is released when the pool shuts down");
    CHECK(t.elapsed()<4000,"shutdown with look-ups in flight is quick");
    std::cout<<"  shutdown took "<<t.elapsed()<<" ms\n";
  }
  {
    YtWorkerPool pool(yt,1);
    pool.setPythonCandidates({"/nonexistent/python","/bin/false"});
    pool.setScriptPath("/tmp/lyric_wk_worker2.py");
    qputenv("PYTHONPATH","/nonexistent");
    QString err; bool wf=false;
    auto a=pool.resolve("abc",20000,&err,&wf);
    CHECK(!a && wf,"no yt_dlp module -> workerFailed so the caller falls back");
    CHECK(pool.state()==YtWorkerPool::State::Unavailable,"state Unavailable");
    std::cout<<"  reason: "<<pool.detail().toStdString()<<"\n";
    QElapsedTimer t; t.start(); pool.resolve("abc",20000,&err,&wf); CHECK(t.elapsed()<100,"later calls fail fast");
  }
  std::cout<<(fails?"FAILED":"ALL OK")<<"\n"; return fails?1:0;
}

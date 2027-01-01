#include "studio/engine/LiveGpuScheduler.h"
#include "studio/engine/TimingWindow.h"
#include "studio/engine/FgRecoveryBudget.h"
#include "studio/engine/AutoNrReuseController.h"
#include "studio/engine/FgTierGovernor.h"
#include "studio/engine/GpuOverloadGuard.h"
#include "studio/engine/LivePairLatency.h"
#include "studio/engine/LivePresentationTiming.h"
#include "studio/engine/PresentationScheduler.h"
#include "studio/engine/PreviewFrameReadiness.h"
#include "studio/engine/PresentationGeometry.h"
#include <cmath>
#include <iostream>
#include <memory>
#include <atomic>
#include <cstdio>
#include <string>
#include <vector>
int main(){
    using Scheduler=studio::engine::LiveGpuScheduler;using State=Scheduler::State;
    int failures=0;auto check=[&](bool pass,const char* text){std::cout<<(pass?"PASS ":"FAIL ")<<text<<'\n';failures+=!pass;};
    {
        using namespace studio;
        using R=engine::PreviewFrameReadiness;
        pipeline::BatchFrame generated;generated.kind=pipeline::FrameKind::Generated;generated.validity=pipeline::GenerationValidity::Pending;
        unsigned polls=0;auto pending=[&]{++polls;return false;};
        check(engine::previewFrameReadiness(generated,false,true,pending)==R::Expired&&polls==0,"expired pending generation never waits on GPU readiness");
        check(engine::previewFrameReadiness(generated,true,false,pending)==R::Suppressed&&polls==0,"old history generation never waits on GPU readiness");
        check(engine::previewFrameReadiness(generated,false,false,pending)==R::Pending&&polls==1,"current unexpired generation keeps its producer fence");
        check(engine::previewFrameReadiness(generated,false,false,[&]{generated.validity=pipeline::GenerationValidity::Disabled;return true;})==R::Invalid,"provider-disabled output is never presented");
        pipeline::BatchFrame real;
        check(engine::previewFrameReadiness(real,true,true,pending)==R::Pending&&polls==2,"original never bypasses its producer fence or expires with generated output");
        check(engine::previewFrameReadiness(real,true,true,[]{return true;})==R::Ready,"ready original survives expiration and history suppression");
        const auto fit=engine::presentationRegion(1920,1080,1000,1000,2560,1440,{});
        check(fit.left==0&&fit.right==2560&&fit.top==314&&fit.bottom==1124,"retained wide buffer uses square client letterbox mapping");
        const auto zoom=engine::presentationRegion(1920,1080,1000,1000,2560,1440,{2,.5f,.5f});
        check(zoom.left==0&&zoom.right==2560&&zoom.top==0&&zoom.bottom==1440,"zoom region clips to retained buffer");
        const auto outside=engine::presentationRegion(1920,1080,1000,1000,2560,1440,{1,3,.5f});
        check(outside.left==outside.right,"offscreen image cannot invent an out-of-bounds provider rectangle");
    }
    Scheduler scheduler;unsigned finished=0,secondRan=0,firstSteps=0;bool gpuReady=false;
    const auto owner=std::this_thread::get_id();bool sameOwner=true;
    auto lease=std::make_shared<int>(1);std::weak_ptr<int> weak=lease;
    check(scheduler.push([&,lease](int64_t now){++firstSteps;sameOwner&=std::this_thread::get_id()==owner;if(!gpuReady)return Scheduler::Step{State::Pending,now+2};return Scheduler::Step{now<100?State::Pending:State::Complete,100,true};},[&]{++finished;}),"accept first leased GPU batch");
    lease.reset();scheduler.advance(0);
    check(firstSteps==1&&scheduler.wakeAt()==2&&!weak.expired(),"GPU-pending step yields immediately and retains lease");
    check(!scheduler.preciseWake(),"GPU polling never requests a spin tail");
    check(scheduler.push([&](int64_t){++secondRan;return Scheduler::Step{State::Complete};},[&]{++finished;}),"next batch accepted while current batch awaits GPU");
    check(!scheduler.push([](int64_t){return Scheduler::Step{State::Complete};},[]{})&&scheduler.occupancy()==2,"capacity includes both current and next batch");
    gpuReady=true;scheduler.advance(20);
    check(scheduler.wakeAt()==100&&secondRan==0,"deadline wait yields without presenting early or reordering batches");
    check(scheduler.preciseWake(),"ready frame deadline requests precision without moving its timestamp");
    unsigned submission=0;++submission;
    check(submission==1&&finished==0,"owner remains available to submit work during future presentation deadline");
    scheduler.advance(100);
    check(finished==2&&secondRan==1&&weak.expired()&&scheduler.occupancy()==0&&sameOwner,"due work finishes on owner and releases leases exactly once");
    check(!scheduler.preciseWake(),"finished queue does not leave a precision wake armed");
    scheduler.advance(200);check(finished==2,"completed jobs cannot execute or finalize twice");
    unsigned cancelled=0;
    scheduler.push([](int64_t){return Scheduler::Step{State::Pending,1000,true};},[&]{++cancelled;});
    scheduler.push([](int64_t){return Scheduler::Step{State::Complete};},[&]{++cancelled;});
    scheduler.advance(300);scheduler.cancel();scheduler.cancel();
    check(cancelled==2&&scheduler.occupancy()==0&&scheduler.wakeAt()==0,"cancellation finalizes pending and queued batches exactly once without waiting");
    check(!scheduler.preciseWake(),"cancellation clears a pending precision wake");
    scheduler.push([](int64_t){return Scheduler::Step{State::Complete};},[&]{++finished;});scheduler.advance(400);
    check(finished==3,"new work accepted after cancellation");
    unsigned discarded=0,oldJobRuns=0;
    scheduler.push([](int64_t){return Scheduler::Step{State::DiscardQueued};},[&]{++discarded;});
    scheduler.push([&](int64_t){++oldJobRuns;return Scheduler::Step{State::Complete};},[&]{++discarded;});
    scheduler.advance(450);
    check(discarded==2&&oldJobRuns==0&&scheduler.occupancy()==0&&!scheduler.failed()&&scheduler.wakeAt()==0,
          "a stale head discards all queued batches without failing the scheduler");
    check(scheduler.push([](int64_t){return Scheduler::Step{State::Complete};},[&]{++discarded;}),
          "the scheduler accepts a fresh batch after display capacity returns");
    scheduler.advance(460);
    check(discarded==3,"the fresh batch finalizes once");
    std::atomic<bool> rejected=false;std::thread foreign([&]{try{scheduler.advance(500);}catch(const std::logic_error&){rejected=true;}});foreign.join();
    check(rejected,"foreign thread cannot advance GPU owner state");
    unsigned failedFinished=0;
    scheduler.push([](int64_t){return Scheduler::Step{State::Failed};},[&]{++failedFinished;});
    scheduler.push([](int64_t){return Scheduler::Step{State::Complete};},[&]{++failedFinished;});scheduler.advance(600);
    check(scheduler.failed()&&failedFinished==2&&scheduler.occupancy()==0,"failure propagates and finalizes queued work");
    check(!scheduler.push([](int64_t){return Scheduler::Step{State::Complete};},[]{}),"failed scheduler rejects new work");
    {
        Scheduler pending;
        unsigned ran=0,finished=0;
        pending.push([&](int64_t){++ran;return Scheduler::Step{State::Pending,100};},[&]{++finished;});
        pending.fail();
        pending.advance(100);
        check(pending.failed()&&pending.occupancy()==0&&ran==0&&finished==1,
              "GPU completion failure cancels presentation leases even when the presentation step did not fail");
    }
    studio::engine::TimingWindow timing;for(unsigned i=0;i<100;++i)timing.add(i);check(timing.p95()==94,"percentile order statistic");timing.clear();timing.add(6);check(timing.p95()==6,"reset removes old timing window");
    studio::engine::FgRecoveryBudget budget;
    {
        studio::engine::FgRecoveryBudget prefix;
        prefix.complete(18,true,false,10000000,10);
        check(!prefix.admitFile(10000000,10070000,10250000,27778,0,0,3,false,0),"late first subframe rejects even when the last output fits");
        check(prefix.admitFile(10000000,10100000,10250000,27778,0,0,3,false,0),"first deadline uses prefix cost rather than full MFG group");
        check(!prefix.admitFile(10000000,10100000,10140000,27778,0,0,3,false,0),"last subframe also has to fit when later FG work is slower");
        check(!prefix.admitFile(10000000,10100000,10250000,27778,0,0,3,false,5),"pending previous batch cannot be mistaken for free first-frame headroom");
        check(!prefix.admitFile(10000000,10000000,10250000,27778,100,0,3,false,0),"CPU delay cannot erase future first interpolation work");
        prefix.complete(4,true,true,10000000);
        check(prefix.admitFile(10000000,9900000,10010000,27778,0,0,3,true,0),"history seed has no generated prefix to present");
        check(!prefix.admit(10000000,9900000,0,0),"reject overload before seed budget check");
        check(prefix.canAdmit(10000000,10010000,0,0,true),"cheap seed fits when complete group cannot");
        check(!prefix.canAdmit(10000000,9900000,0,0,true),"expired seed deadline still rejects");
        check(prefix.admit(10000000,10200000,0,0)&&prefix.recovering(),"first admitted group begins recovery");
        check(prefix.canAdmit(10000000,10010000,0,0,true)&&prefix.recovering(),"seed affordability query cannot falsely complete recovery");
    }
    {
        // Reduced (2X) group: base 8 ms + one measured first interpolation
        // 3 ms must reach the pair midpoint; the full group (base + 10) need not.
        studio::engine::FgRecoveryBudget reduced;
        reduced.complete(18,true,false,10000000,10);
        check(!reduced.admitFile(10000000,10100000,10150000,27778,0,0,3,false,0),"full group over budget for the last output");
        check(reduced.canAdmitReduced(10000000,10150000,83333,0,0,3,0),"midpoint reachable with base plus one interpolation");
        check(!reduced.canAdmitReduced(10000000,10020000,83333,0,0,3,0),"midpoint too early rejects the reduced group even with one-output grace");
        check(!reduced.canAdmitReduced(10000000,10150000,83333,0,0,std::nullopt,0),"unmeasured first interpolation cannot admit a reduced group");
        check(!reduced.canAdmitReduced(10000000,10150000,83333,0,0,3,15),"queued earlier GPU work consumes the reduced deadline");
        check(!reduced.recovering(),"reduced affordability query does not touch recovery state");
    }
    {
        studio::engine::FgRecoveryBudget rife;
        constexpr int64_t now=10000000,outputInterval=111111;
        rife.complete(32,true,false,now,24);
        const auto fitsMidpoint=[&](int64_t lead){
            return rife.canAdmitReduced(now,now+lead,outputInterval,0,0,rife.singleInterpolationCost(now),0);
        };
        check(!rife.admit(now,now+200000,0,0),"RIFE two-output group misses its deadline");
        check(!fitsMidpoint(130000),"RIFE midpoint waits for a measured interpolation");
        rife.observeSingleInterpolation(15,now,false);
        check(fitsMidpoint(130000),"RIFE real first span fits a later midpoint");
        check(!fitsMidpoint(100000),"RIFE fixed preparation makes the midpoint miss where half the group would fit");
        rife.observeSingleInterpolation(18,now,true);
        check(!fitsMidpoint(130000),"RIFE actual midpoint time protects against a cheaper first output");
        rife.complete(26,true,false,now,18,false);
        check(rife.predicted(now)==32,"RIFE midpoint timing does not lower the full-group estimate");
        check(!rife.singleInterpolationCost(now+20000001),"RIFE single interpolation timing expires");
        rife.reset();
        check(!rife.singleInterpolationCost(now)&&!rife.predicted(now),"RIFE reset clears both timing scopes");
    }
    {
        studio::engine::FgRecoveryBudget queued;
        queued.complete(10,true,false,10000000,4);
        check(queued.admit(10000000,10020000,0,0),"idle GPU can fit the measured batch");
        check(!queued.admit(10000000,10020000,0,0,false,5),"uncompleted earlier work consumes the new pair deadline");
        check(queued.admit(10000000,10020000,5,0,false,5),"elapsed queue work is counted only once");
        check(!queued.admit(10000000,9920000,100,0,false,5),"CPU time cannot erase unsubmitted FG even with queued work");
        check(queued.admit(10000000,10020000,0,0,false,-5),"negative queue prediction cannot invent extra GPU work");
    }
    {
        using Window=studio::engine::TimingWindow;
        const Window::Clock::time_point start{};
        Window present{std::chrono::seconds(1)};
        present.add(80,start);
        check(present.p95(start)==80,"temporary GPU blit stall is visible to admission");
        check(!budget.admit(10000000,10200000,0,present.p95(start)),"GPU blit stall limits FG admission");
        check(present.p95(start+std::chrono::seconds(1))==0,"Present stall expires without successful FG or new samples");
        present.add(2,start+std::chrono::seconds(1));
        check(budget.admit(20000000,20200000,0,present.p95(start+std::chrono::seconds(1))),"admission recovers after expired Present stall");
        present.clear();check(present.p95(start+std::chrono::seconds(1))==0,"new metrics window clears admission samples");
        budget.reset();
    }
    budget.fgCost(3,10000000);budget.complete(31,true,false,10000000);
    check(budget.processingAllowance(10000000,166667)==166667,"live processing allowance is bounded to one source interval");
    check(budget.predicted(10000000)&&std::abs(*budget.predicted(10000000)-31)<.001,"base and FG cost do not double count additional generation");
    check(!budget.admit(10000000,10100000,0,0),"insufficient pair deadline enters limited state");
    check(budget.admit(10100000,10600000,0,0)&&budget.recovering(),"fresh deadline admits warmup without a fixed cooldown");
    check(budget.admit(10266667,10766667,0,0)&&!budget.recovering(),"second consecutive source pair exits recovery");
    budget.complete(200,true,true,13000000,180);
    check(*budget.predicted(13000000)<32,"expensive reset warmup does not poison steady cost");
    budget.complete(std::nullopt,true,true,13000001,190);
    check(*budget.predicted(13000001)<32,"warmup FG timestamp without graph timestamp cannot poison steady cost");
    budget.complete(10,false,false,24000000);
    check(budget.processingAllowance(24000000,166667)==100000,"live deadline includes measured enhancement before interpolation cadence");
    check(*budget.predicted(24000000)<14,"old slow completion expires even when no FG succeeds");
    check(!budget.admit(24000000,23800000,0,0),"recovery never admits an already expired deadline");
    budget.reset();check(!budget.predicted(25000000),"settings revision reset clears prior backend costs");
    check(budget.processingAllowance(25000000,166667)==0,"unknown GPU work cannot invent a processing allowance");
    budget.fgCost(20,25000000);budget.complete(12,true,false,25000000,3);
    check(budget.predicted(25000000)==29,"subtract same-frame FG time instead of another frame's higher percentile");
    check(!budget.admit(25000000,25050000,100,0),"long CPU stall cannot discount FG that has not been submitted");
    budget.complete(std::nullopt,true,false,36000000);
    check(!budget.predicted(36000000),"missing GPU timing cannot retain a stale CPU polling cost");
    check(!budget.admit(36000000,35800000,0,0),"unknown cost still rejects expired presentation deadlines");
    for(unsigned multiplier:{2u,4u,6u}){
        budget.reset();const double fg=double(multiplier-1)*1.5;
        budget.complete(5+fg,true,false,40000000,fg);
        check(budget.predicted(40000000)==5+fg,"completion samples steady FG with its matching graph identity");
        for(int64_t t=40100000;t<42100000;t+=166667){
            budget.complete(200,true,true,t,190);
            check(budget.admit(t,t+166667,0,1),"repeated reset cost cannot trap healthy 2X/4X/6X pairs in rejection");
            budget.complete(5+fg,true,false,t+1,fg);
        }
        budget.complete(100,true,false,42200000,90);
        check(!budget.admit(42200000,42366667,0,1),"real steady GPU overload remains limited");
    }
    budget.reset();
    budget.complete(20.719,true,false,50000000,11);
    budget.complete(7,true,true,50000001,2);
    check(!budget.admit(50000002,50084552,1.217,.047),"observed 6X deadline rejects the full steady batch");
    check(budget.admit(50000002,50084552,1.217,.047,true),"measured single-call recovery fits without discounting steady MFG cost");
    check(budget.predicted(50000002)==20.719&&budget.predicted(50000002,true)==7,"recovery and steady costs remain independent");
    budget.complete(100,false,true,50000003);
    check(budget.predicted(50000003,true)==7,"rejected reset without FG cannot become a warmup timing sample");
    check(!budget.admit(50000002,49800002,1.217,.047,true),"cheap recovery cannot bypass an expired deadline");
    check(budget.predicted(60000002,true)==budget.predicted(60000002),"expired recovery measurement falls back to steady estimate");
    {
        using studio::engine::FgCostSettling;
        FgCostSettling settling;const int64_t pair=333667;int64_t t=100000000;
        check(!settling.observe(false,false,t-pair),"the history seed is not an interpolation sample");
        check(settling.observe(false,true,t),"the first interpolation is a warmup sample");
        check(!settling.observe(false,true,t+=pair),"continuous evaluations are steady samples");
        check(!settling.observe(true,false,t+=pair)&&!settling.observe(false,true,t+=pair),"one skipped pair hides nothing");
        check(!settling.observe(false,false,t+=pair),"a group without FG is no sample of FG");
        t+=FgCostSettling::kIdle100ns;
        check(settling.observe(false,true,t)&&settling.observe(false,true,t+=pair)&&!settling.observe(false,true,t+=pair),"after a second without an evaluation the next two are warmup");
        check(!settling.holding(t),"a probe holds nothing until it fails");
        const auto failProbe=[&]{
            for(int i=0;i<120&&settling.holding(t);++i)t+=pair;
            t+=FgCostSettling::kIdle100ns;
            settling.observe(false,true,t);settling.observe(false,true,t+=pair);settling.observe(false,true,t+=pair);
            settling.observe(true,false,t+=pair);
            return settling.holdUntil()-t;
        };
        check(settling.observe(true,false,t+=pair)==false&&settling.holdUntil()-t==20000000,"a probe rejected right after settling retries after 2 s");
        // B1 (2.2.3 plan): the 2.2.1/2.2.2 cap of 8 s, not the 2.2.3 overhaul's 32 s.
        check(failProbe()==40000000&&failProbe()==80000000&&failProbe()==80000000,"further failed probes retry after 4, then every 8 s");
        check(settling.holding(t)&&!settling.holding(t+80000000),"the hold ends on time");
        t+=80000000+FgCostSettling::kIdle100ns;
        settling.observe(false,true,t);settling.observe(false,true,t+=pair);
        for(unsigned i=0;i<FgCostSettling::kProbeGroups;++i)check(!settling.observe(false,true,t+=pair),"evaluations after settling are steady samples");
        settling.observe(true,false,t+=pair);
        check(!settling.holding(t),"a probe that ran on clears the failures: a later skip holds nothing");
        t+=FgCostSettling::kIdle100ns;
        settling.observe(false,true,t);settling.observe(false,true,t+=pair);settling.observe(false,true,t+=pair);settling.observe(true,false,t+=pair);
        check(settling.holdUntil()-t==20000000,"the next failed probe starts over at 2 s");
        // B1: a probe skip that is not about cost (a short pair after a hitch) ends no probe.
        t+=20000000+FgCostSettling::kIdle100ns;
        settling.observe(false,true,t);settling.observe(false,true,t+=pair);settling.observe(false,true,t+=pair);
        settling.observe(true,false,t+=pair,false);
        check(!settling.holding(t),"a short-pair skip during a probe holds nothing");
        settling.observe(true,false,t+=pair);
        check(settling.holdUntil()-t==40000000,"a cost skip in the same probe still fails it (the backoff goes on at 4 s)");
        settling.reset();check(!settling.holding(t)&&settling.observe(false,true,t+FgCostSettling::kIdle100ns),"settings revision reset rearms the first interpolation");
        // Field log 2026-10-31, 4K30 VFG High on an RTX 5060 Ti: base 3.4 ms with FG and
        // 1.45 ms without, 23.1 ms running continuously, 39.6 ms (fullscreen) or 28.5 ms
        // (window) after 2 s of skipping. One second of FG at 33 ms starts it, as a
        // hiccup did. afterSkip is the cost after one skipped pair; the log has no such
        // sample, so it is varied. Returns evaluated pairs of the last 20 s of 60 s.
        const auto replay=[](double continuous,double isolated,double afterSkip,bool settle,unsigned& maxPer2s){
            studio::engine::FgRecoveryBudget replayBudget;FgCostSettling cost;
            const int64_t interval=333667;
            bool previous=true;int64_t lastEvaluated=100000000;unsigned evaluated=0,window=0;maxPer2s=0;
            for(unsigned n=0;n<1800;++n){
                const int64_t now=100000000+n*interval;
                const auto allowance=replayBudget.processingAllowance(now,interval);
                const bool admitted=(!settle||!cost.holding(now))&&replayBudget.admit(now,now+interval/2+allowance-5000,.2,.45);
                const double fg=n<30?33:now-lastEvaluated>=10000000?isolated:previous?continuous:afterSkip;
                const int64_t done=now+int64_t((admitted?3.4+fg:1.45)*10000);
                const bool warmup=settle&&cost.observe(!admitted,admitted,done);
                if(admitted){replayBudget.complete(3.4+fg,true,warmup,done,fg);lastEvaluated=done;}
                else replayBudget.complete(1.45,false,false,done);
                previous=admitted;
                if(n>=1200){evaluated+=admitted;window+=admitted;if(n%60==59){maxPer2s=std::max(maxPer2s,window);window=0;}}
            }
            return evaluated;
        };
        unsigned per2s=0;
        const auto trapped=replay(23.1,39.6,23.1,false,per2s);
        printf("VFG trap replay: earlier rule %u of 600 pairs evaluated, most in 2 s %u\n",trapped,per2s);
        check(trapped<=20,"replay: counting the lone probe keeps VFG at 30 fps");
        const auto recoveredFull=replay(23.1,39.6,23.1,true,per2s);
        printf("VFG trap replay: fullscreen %u of 600\n",recoveredFull);
        check(recoveredFull==600,"replay: fullscreen probes at 39.6 ms recover full FG");
        check(replay(23.1,28.5,23.1,true,per2s)==600,"replay: windowed probes at 28.5 ms recover full FG");
        check(replay(23.1,39.6,39.6,true,per2s)==600,"replay: also if one skipped pair cost as much as a long skip");
        const auto overload=replay(46,46,46,true,per2s);
        printf("VFG trap replay: really too slow %u of 600, most in 2 s %u\n",overload,per2s);
        check(overload<=9&&per2s<=3,"replay: a mode that really is too slow settles at three groups per 8 s");
        unsigned before2s=0;
        check(replay(46,46,46,true,per2s)<=replay(46,46,46,false,before2s),"replay: a mode too slow evaluates no more often than the lone probe did");
        check(replay(29,29,29,true,per2s)<=9,"replay: 29 ms misses the 10 ms bound and stays rejected");
        check(replay(29,46,46,true,per2s)<=9,"replay: so does 29 ms with a slower first evaluation");
        check(replay(25.5,25.5,25.5,true,per2s)==600,"replay: 25.5 ms fits the 10 ms bound and runs on");
    }
    studio::engine::LivePairLatency phase;
    check(phase.select(10000000,420000,333333,4)==420000,"unknown live readiness keeps legacy phase");
    for(int i=0;i<8;++i)phase.observe(10000000+i,370000);
    check(phase.select(10000008,420000,333333,4)==415000,"phase advance is gradual rather than a burst");
    for(int i=0;i<32;++i)phase.select(10000100+i,420000,333333,4);
    check(phase.select(10000200,420000,333333,4)==375000,"4X keeps measured readiness plus jitter margin");
    phase.observe(10000201,415000); // legacy 420000 minus the 0.5 ms margin
    check(phase.select(10000202,420000,333333,4)==420000,"slow batch immediately restores conservative phase");
    check(phase.select(21000000,420000,333333,4)==420000,"stale readiness retains the previous phase");
    {
        studio::engine::LivePairLatency steady;
        constexpr int64_t time=22500000,period=333334,slot=period/2;
        const auto normal=steady.select(time,350000,period,2);
        const auto shortPhase=steady.select(time+slot,173000,slot,2,0,false,false);
        check(normal==350000&&shortPhase==173000,"the first-copy span has its own short-pair phase limit");
        check(steady.enforceAdmissionFloor(180000,173000,shortPhase)==173000,"the short pair retains its admission limit");
        check(steady.select(time+3*slot,350000,period,2)==normal,"the next regular pair retains its phase after an isolated correction");
    }
    {
        using namespace studio::engine;
        LivePairLatency adaptive;
        FgRecoveryBudget budget;
        constexpr int64_t interval=333667,legacy=360000;
        unsigned rejected=0;
        int64_t minimum=legacy,previous=legacy;
        for(int i=0;i<1800;++i){
            const int64_t now=22000000+int64_t(i)*interval;
            const int64_t callback=now-6000-(i%30==0?12000:0);
            budget.complete(12.7,true,false,now,6.8);
            const auto required=budget.requiredDeadlineLead(now,.35,.25);
            const auto needed=now+required-callback+interval/2;
            auto delay=adaptive.select(now,legacy,interval,2);
            delay=adaptive.enforceAdmissionFloor(needed,legacy);
            if(!budget.admitBy(callback+delay-interval/2,now+required)){
                ++rejected;
                adaptive.observe(now,needed);
            }else adaptive.observe(now,interval/2+1400); // a lower ready-time estimate
            if(i>=60){
                minimum=std::min(minimum,delay);
                if(i%30==0)check(delay-previous<20000,"no starvation phase jump");
            }
            previous=delay;
        }
        check(rejected==0&&minimum<legacy-100000,"reported 29.97 Hz loop converges below legacy with no rejection");
        check(adaptive.select(800000000,legacy,interval,2)==previous,"a long sample gap retains the settled phase");
        check(adaptive.enforceAdmissionFloor(legacy+20000,legacy)==legacy,"overload cannot extend the phase beyond its bound");
        check(!budget.admitBy(100,101),"one tick of missing deadline budget rejects");
    }
    for(unsigned multiplier:{2u,4u,6u}){
        phase.reset();
        const int64_t interval=333667,ready=120000;
        const int64_t needed=ready+interval*(multiplier-1)/multiplier;
        for(int i=0;i<8;++i)phase.observe(30000000+i,needed);
        auto last=interval+90000;bool bounded=true;
        for(int i=0;i<80;++i){const auto delay=phase.select(30000100+i,interval+90000,interval,multiplier);
            bounded&=delay>=needed&&delay<=interval+90000&&last-delay<=5000;last=delay;}
        check(bounded,"2X/4X/6X preserves readiness and bounded phase at 29.97 Hz");
        phase.reset();check(phase.select(30001000,interval+90000,interval,multiplier)==interval+90000,"reset discards earlier readiness");
    }
    {// LiveDeadlineMargin: automatic extra (0-1 ms) so 99 of 100 generated frames are on time.
        using studio::engine::LiveDeadlineMargin;
        // Base slack samples (deadline without extra minus readiness); one generated frame per 1/60 s.
        const auto feed=[](LiveDeadlineMargin& m,int64_t& now,int count,auto slackOf){
            for(int i=0;i<count;++i){now+=166667;const int64_t extra=m.extra(),deadline=now+extra;m.observe(now,deadline,deadline-extra-slackOf(i),extra);}
        };
        LiveDeadlineMargin easy;int64_t now=100000000;
        check(easy.extra()==LiveDeadlineMargin::kStart100ns,"the margin starts at 0.25 ms");
        feed(easy,now,1200,[](int){return int64_t(20000);});
        check(easy.extra()==0,"generated frames 2 ms early give the whole margin back");
        LiveDeadlineMargin late;now=100000000;
        // One frame in twenty is 0.3 ms late without extra, the rest 0.4 ms early.
        feed(late,now,600,[](int i){return i%20==7?int64_t(-3000):int64_t(4000);});
        const auto settled=late.extra();
        check(settled>=3000&&settled<=3000+LiveDeadlineMargin::kGuard100ns,"5% of frames 0.3 ms late: the margin covers them and no more");
        LiveDeadlineMargin rare;now=100000000;
        feed(rare,now,600,[](int i){return i%240==9?int64_t(-8000):int64_t(4000);});
        check(rare.extra()==0,"one late frame in 240 does not buy margin for all the others");
        LiveDeadlineMargin overload;now=100000000;
        feed(overload,now,600,[](int){return int64_t(-50000);});
        check(overload.extra()==LiveDeadlineMargin::kMax100ns,"a GPU that cannot keep up never costs more than 1 ms");
        LiveDeadlineMargin warm;now=100000000;
        feed(warm,now,110,[](int){return int64_t(-20000);});
        check(warm.extra()==LiveDeadlineMargin::kStart100ns,"the first 2 s (feature warmup) learn nothing");
        LiveDeadlineMargin step;now=100000000;
        feed(step,now,300,[](int){return int64_t(4000);});
        const auto before=step.extra();feed(step,now,15,[](int){return int64_t(-9000);});
        check(step.extra()-before<=2*LiveDeadlineMargin::kRise100ns,"the margin rises in steps, no sudden jump of the deadline");
        step.reset();check(step.extra()==LiveDeadlineMargin::kStart100ns,"reset returns to the starting margin");
    }
    phase.observe(40000000,-1);phase.observe(40000000,30000000);
    check(phase.select(40000001,420000,333333,4)==420000,"invalid observations cannot train phase");
    {// FgRecoveryBudget::phaseAllowance: room for the generated frames' own interpolation (2026-11-13).
        studio::engine::FgRecoveryBudget fit;
        check(fit.phaseAllowance(50000000,333333)==0,"no measured cost, no phase allowance");
        fit.fgCost(16,50000000);fit.complete(21.5,true,false,50000000,16);
        check(fit.phaseAllowance(50000000,333333)==160000,"base + FG within one interval: the phase may cover the FG cost");
        check(fit.phaseAllowance(50000000,166667)==0,"the same cost at 60 fps does not fit and keeps the legacy bound");
        studio::engine::FgRecoveryBudget over;
        over.fgCost(32,50000000);over.complete(37,true,false,50000000,32);
        check(over.phaseAllowance(50000000,333333)==0,"a group the GPU cannot sustain earns no later deadlines");
        studio::engine::LivePairLatency heavy;
        const int64_t legacy=388000,interval=333333,needed=406000;
        for(int i=0;i<16;++i)heavy.observe(60000000+i,needed);
        check(heavy.select(60000020,legacy,interval,2)==legacy,"without the allowance the phase stops at the legacy bound");
        check(heavy.select(60000021,legacy,interval,2,fit.phaseAllowance(50000000,333333))==needed+studio::engine::LivePairLatency::kMargin100ns,
              "with the FG allowance the phase covers the generated frames' readiness");
    }
    {// LiveFgRejectionHold: real frames without the FG phase after a second of rejections (2026-11-13).
        using studio::engine::LiveFgRejectionHold;
        LiveFgRejectionHold hold;int64_t now=70000000;const int64_t pair=333333;
        bool any=false;
        for(int i=0;i<29;++i){any|=hold.observe(now,false);now+=pair;}
        check(!any&&!hold.held(),"under a second of rejections keeps the FG phase");
        bool held=false;for(int i=0;i<3;++i){held=hold.observe(now,false);now+=pair;}
        check(held&&hold.held(),"a second of rejections shows real frames without the FG phase");
        // B3 (2.2.3 plan): while held the caller runs no FG; admitted = the dry run fits.
        check(hold.observe(now,true)&&hold.held(),"a lone feasible dry run stays held");now+=pair;
        check(hold.observe(now,false),"rejections after it are held at once");now+=pair;
        bool resumed=false;
        for(unsigned i=0;i<LiveFgRejectionHold::kResumePairs;++i){resumed=!hold.observe(now,true);now+=pair;}
        check(resumed&&!hold.held()&&LiveFgRejectionHold::kResumePairs==3,"three feasible dry runs in a row resume FG on its phase");
        bool partial=false;for(int i=0;i<120;++i){partial|=hold.observe(now,i%3==2);now+=pair;}
        check(!partial,"FG admitted every third pair is never held");
        for(int i=0;i<40;++i){hold.observe(now,false);now+=pair;}
        hold.reset();check(!hold.held()&&!hold.observe(now,false),"reset clears the hold and the rejection streak");
        // A hold entered on short pairs (hitch or overlay samples) leaves at the first feasible pair.
        LiveFgRejectionHold shortHold;now=90000000;
        for(int i=0;i<40;++i){shortHold.observe(now,false,false,i%3!=0);now+=pair;}
        check(shortHold.held(),"a second of mostly short-pair rejections holds too");
        check(!shortHold.observe(now,true)&&!shortHold.held(),"a short-pair hold resumes at the first feasible full pair");
        // B3 (revised): a held pair is a dry run only while the FG estimate has samples;
        // once they aged out (nothing runs while held) the pair is run to measure again.
        studio::engine::FgRecoveryBudget dry;int64_t d=95000000;
        for(int i=0;i<8;++i){dry.complete(36.0,true,false,d,30.0);d+=333333;}
        check(dry.fgEstimateFresh(d),"a recent FG measurement is fresh");
        d+=210000000;
        for(int i=0;i<8;++i){dry.complete(6.0,false,false,d);d+=333333;}
        check(!dry.fgEstimateFresh(d)&&dry.canAdmit(d,d+200000,0,0.3),
              "2 s without FG leave the estimate stale and admission sees the base alone (measure, do not trust)");
    }
    {// B5 (2.2.3 plan): the FG phase allowance switches off above 1.00x and back on after 2 s below 0.95x.
        studio::engine::PhaseAllowanceHysteresis gate;int64_t now=200000000;const int64_t fg=160000;
        check(gate.apply(now,0.98,fg)==fg,"a group within its interval keeps the FG phase allowance");
        check(gate.apply(now+=333333,1.01,fg)==0,"over one interval the allowance is off");
        check(gate.apply(now+=333333,0.98,fg)==0,"just back under 1.00x it stays off");
        bool back=false;int pairs=0;
        while(!back&&pairs<200){back=gate.apply(now+=333333,0.99,fg)==fg;++pairs;}
        check(back&&pairs>=58&&pairs<=62,"2 s in a row at or under 1.00x restore the allowance");
        check(gate.apply(now+=333333,1.01,fg)==0&&gate.apply(now+=333333,0.99,fg)==0,"one pair over 1.00x switches it off again");
        check(gate.apply(now+=333333,std::nullopt,fg)==0,"no cost measured, no allowance");
        // After >=2 s without FG cost samples (e.g. hold/skip aged out), off_ clears so a fresh
        // in-budget probe recovers its phase allowance instead of deadlocking at 1X.
        check(gate.apply(now+=studio::engine::PhaseAllowanceHysteresis::kOnHold100ns,std::nullopt,fg)==0&&!gate.off(),
              "2 s without FG samples clears stale PhaseAllowanceHysteresis off_ latch");
        check(gate.apply(now+=333333,0.92,fg)==fg,"fresh in-budget pair after aged-out hold gets phase allowance");
        // B4: the fastest beat of the last minute.
        studio::engine::RecentShortestInterval recent;int64_t r=300000000;
        for(int i=0;i<900;++i){recent.observe(r,333333);r+=333333;}
        for(int i=0;i<600;++i){recent.observe(r,384615);r+=384615;}
        check(recent.shortest()==333333,"a game slowed to 26 fps is still judged on its 30 fps beat");
        for(int i=0;i<1600;++i){recent.observe(r,384615);r+=384615;}
        check(recent.shortest()==384615,"after a minute at 26 fps the slower beat is the reference");
        recent.reset();check(recent.shortest()==0,"reset forgets the beat");
        // Review P0: a moment of faster content within a second does not count.
        int64_t q=500000000;
        for(int i=0;i<600;++i){recent.observe(q,i%30<10?166667:333333);q+=333333;}
        check(recent.shortest()==333333,"a third of a second at 60 fps each second keeps the 30 fps beat");
    }
    {// FgTierGovernor: 30 fps at 4X, threshold 90 % of 33.3 ms, 4.5 ms of
     // preparation and 1.2 ms per generated frame (VFG High, 4K, RTX 5090).
     // The multiplier follows the last seconds, never one frame.
        using namespace studio::engine;using Seen=std::vector<unsigned>;
        const auto keep=FgKeepPolicy::forMode(FgKeepMode::Balanced);constexpr auto vfg=studio::engine::FrameGenerationBackend::Vfg;
        const auto run=[&](auto base,double seconds){
            FgTierGovernor g;Seen seen;unsigned last=4;int64_t t=1000000000;
            for(int i=0;i<int(seconds*30);++i,t+=333333){
                const unsigned tier=g.update(t,4,33.33,vfg,keep);
                if(tier!=last)seen.push_back(last=tier);
                g.observe(t,base(i/30.0),4.5+1.2*double(tier-1),tier-1);
            }
            return seen;
        };
        check(run([](double){return 18.0;},20).empty(),"tier: 26 ms of 33 stays at 4X");
        check(run([](double s){return s>5&&s<5.09?60.0:18.0;},20).empty(),"tier: three heavy frames in a row change nothing");
        check(run([](double s){return s<5?18.0:22.6;},20)==Seen{3},"tier: 4X goes to 3X when 3X fits");
        check(run([](double s){return s<5?18.0:26.0;},20).back()==2,"tier: and to 2X when it does not");
        check(run([](double s){return s<5?18.0:s<10?22.6:18.0;},30)==Seen{3,4},"tier: 4X returns once the last seconds fit");
        check(run([](double s){return std::fmod(s,6)<3?18.0:26.0;},60).size()<=8,"tier: a load that comes and goes settles instead of flipping");
        {// 3X held at 22.6 ms of base: a late game frame now and then is no reason to go back up
            FgTierGovernor g;int64_t t=1000000000;unsigned tier=4,ups=0;
            for(int i=0;i<900;++i,t+=333333){
                const unsigned next=g.update(t,4,i%40==39?51.2:33.33,vfg,keep);ups+=next>tier;tier=next;
                g.observe(t,22.6,4.5+1.2*double(tier-1),tier-1);
            }
            check(tier==3&&!ups,"tier: one late game frame does not bring 4X back");
        }
        {// A session of 2027-01-01: 21 ms of 33, and the game loading something for half a second now and then.
            FgTierGovernor e;int64_t t=1000000000;unsigned tier=4,changes=0;
            for(int i=0;i<18000;++i,t+=333333){
                const unsigned next=e.update(t,4,33.33,vfg,keep);changes+=next!=tier;tier=next;
                e.observe(t,i%600<(i%1800<600?12:5)?36.0:12.5,4.5+1.2*double(tier-1),tier-1);
            }
            check(changes==0,"tier: short hitches of the game do not touch the multiplier");
        }
        {// Late groups all the time, cured by one frame less.
            FgTierGovernor e;int64_t t=1000000000;unsigned tier=4;
            for(int i=0;i<450;++i,t+=333333){tier=e.update(t,4,33.33,vfg,keep);e.observe(t,i%5==0?30.5:18.0,4.5+1.2*double(tier-1),tier-1);}
            check(tier<4,"tier: regular late groups still bring it down");
        }
        {// Right at the limit: 3X looks possible from 2X and turns out 4 ms dearer. Ten minutes of it.
            FgTierGovernor e;int64_t t=1000000000;unsigned tier=4,changes=0;
            for(int i=0;i<18000;++i,t+=333333){
                const unsigned next=e.update(t,4,33.33,vfg,keep);changes+=next!=tier;tier=next;
                e.observe(t,tier>2?28.0:15.0,4.5+1.2*double(tier-1),tier-1);
            }
            check(changes<=18,"tier: at the limit it does not try again and again");
        }
        {// NR reuse Auto with 4X: one step at a time, and the multiplier only when reuse is not enough.
            struct End{unsigned tier,level,lowest;std::string steps;int changes;};
            const auto both=[&](auto baseAt,double nr,double seconds){
                FgTierGovernor e;AutoNrReuseController r;r.reset(0);int64_t t=1000000000;unsigned tier=4,lowest=4;std::string steps;int changes=0;unsigned phase=0;
                for(int i=0;i<int(seconds*30);++i,t+=333333){
                    const double mean=e.usualCost(t,4);
                    if(mean>0){
                        if(r.canRelieve(mean,nr,30.0))e.hold(t+5000000);
                        if(const auto n=r.observe(t,mean,30,nr,30.0,AutoNrReuseController::kGroupLowerFit,AutoNrReuseController::groupEarlyFit(0.9))){steps+=char('0'+*n);e.hold(t+15000000);++changes;}
                    }
                    e.setAveraged(r.level()>0);
                    const unsigned next=e.update(t,4,33.33,vfg,keep);changes+=next!=tier;tier=next;lowest=std::min(lowest,tier);
                    const unsigned every=r.level()?5-r.level():0;const bool reused=every&&++phase%every==0;
                    e.observe(t,baseAt(i/30.0)-(reused?nr:0),4.5+1.2*double(tier-1),tier-1);
                }
                return End{tier,r.level(),lowest,steps,changes};
            };
            const auto fits=both([](double){return 17.0;},12,60);
            check(fits.steps.empty()&&fits.tier==4,"reuse: nothing is reused while the card keeps up");
            const auto one=both([](double s){return s<5?19.0:24.0;},12,60);
            check(one.steps=="1"&&one.lowest==4,"reuse: 1/4 is kept when it is enough, and 4X stays");
            const auto all=both([](double s){return s<5?19.0:26.5;},12,60);
            check(all.steps=="123"&&all.lowest==4,"reuse: 1/4, then 1/3, then 1/2");
            const auto heavy=both([](double s){return s<5?19.0:31.0;},8,60);
            check(heavy.level==3&&heavy.tier<4,"reuse: the multiplier goes down when 1/2 is not enough");
            const auto back=both([](double s){return s<5?19.0:s<20?26.5:13.0;},12,120);
            check(back.level==0&&back.lowest==4,"reuse: back to every frame once there is room");
            // The session of 2027-01-01, 20:12: 28 ms of 33 for minutes, and the game's busy moments on top.
            const auto close=both([](double s){return s<5?17.0:std::fmod(s,60)<1?25.0:20.5;},12,600);
            check(close.steps=="1"&&close.lowest==4,"reuse: close to the limit 1/4 comes early and stays");
            {   // The same card load with a 110 % threshold: still at 80 % of 33 ms.
                AutoNrReuseController r;r.reset(0);int64_t t=0;
                for(;t<200000000;t+=2500000)(void)r.observe(t,28.0,30,12.0,33.33*1.1,AutoNrReuseController::kGroupLowerFit,AutoNrReuseController::groupEarlyFit(1.1));
                check(r.level()==1,"reuse: a high threshold does not delay the first level");
                AutoNrReuseController q;q.reset(0);for(t=0;t<200000000;t+=2500000)(void)q.observe(t,25.0,30,12.0,33.33*1.1,AutoNrReuseController::kGroupLowerFit,AutoNrReuseController::groupEarlyFit(1.1));
                check(q.level()==0,"reuse: and below 80 % nothing is reused");
            }
            const auto brief=both([](double s){return std::fmod(s,30)<1.5?21.0:15.0;},12,300);
            check(brief.steps.empty()&&brief.lowest==4,"reuse: a busy second is not enough for it");
            const auto edge=both([](double s){return std::fmod(s,8)<4?19.0:25.0;},12,600);
            check(edge.changes<=40,"reuse: a load that comes and goes settles");
            std::printf("reuse: one=%s all=%s heavy=%s/%uX back=%s edge=%d\n",one.steps.c_str(),all.steps.c_str(),heavy.steps.c_str(),heavy.tier,back.steps.c_str(),edge.changes);
        }
        {// Between the two thresholds nothing moves.
            FgTierGovernor e;int64_t t=1000000000;unsigned tier=4;bool low=false,moved=false;
            for(int i=0;i<1800;++i,t+=333333){
                tier=e.update(t,4,33.33,vfg,keep);low|=i>600&&tier==3;moved|=i>600&&tier!=3;
                e.observe(t,i<300?22.6:19.5,4.5+1.2*double(tier-1),tier-1);
            }
            check(low&&!moved,"tier: a little room is not enough to go back up");
        }
        {// one count measured at 2X, then 4X: 3X is the line between them
            FgTierGovernor m;m.observe(1,10,5.7,1);m.observe(2,10,8.1,3);
            check(std::abs(m.ratio(4,3)*8.1-6.9)<0.01,"tier: the cost of 3X is learned from the counts already measured");
        }
        {// A 30 fps game that slows to 20 for two seconds out of six: 3X only fits while it is slow.
            FgTierGovernor s;int64_t t=1000000000;unsigned tier=4,ups=0;
            for(int i=0;t<1000000000+600000000;++i){
                const double beat=(t-1000000000)%60000000>=40000000?50.0:33.33;t+=int64_t(beat*10000);
                const unsigned next=s.update(t,4,beat,vfg,keep);ups+=next>tier;tier=next;
                s.observe(t,25.0,4.5+1.2*double(tier-1),tier-1);
            }
            check(ups==0&&tier==2,"tier: a game that slows down for a moment does not raise the multiplier");
            for(int i=0;i<600;++i){t+=500000;tier=s.update(t,4,50.0,vfg,keep);s.observe(t,25.0,4.5+1.2*double(tier-1),tier-1);}
            check(tier==4,"tier: a game that stays slower does get it back");
        }
        FgTierGovernor g;check(g.update(1,2,33.33,vfg,keep)==2&&g.update(2,4,33.33,vfg,FgKeepPolicy::forMode(FgKeepMode::Protect))==4,"tier: 2X and the protect mode are left alone");
        FgRecoveryBudget b;b.fgCost(9,1);b.complete(20,false,false,1);b.scaleFgCost(2.0/3.0);
        check(std::abs(b.predicted(1).value_or(0)-26)<0.01,"tier: the FG estimate follows the new multiplier");
    }
    {// FgKeepPolicy: field log 2026-12-29, RTX 5090, 30 fps at 4X. Typical groups cost
        // 27 ms; one spike to 39 ms must not end the full tier, a real overload must.
        using studio::engine::FgKeepMode;using studio::engine::FgKeepPolicy;
        const auto protect=FgKeepPolicy::forMode(FgKeepMode::Protect),balanced=FgKeepPolicy::forMode(FgKeepMode::Balanced),hold=FgKeepPolicy::forMode(FgKeepMode::Hold);
        studio::engine::FgRecoveryBudget spiky;int64_t t=80000000;
        for(int i=0;i<30;++i){const double fg=i%12==5?31.0:22.0;spiky.complete(fg+5.0,true,false,t,fg);t+=333333;}
        check(!spiky.sustainableForInterval(t,333333,0.3,0.0,protect),"upstream rule steps a mostly 27 ms load down on its spikes");
        check(spiky.sustainableForInterval(t,333333,0.3,0.0,balanced),"balanced keeps 4X: median 27 ms, spikes 36 ms on 33.3 ms");
        check(spiky.sustainableForInterval(t,333333,0.3,0.0,hold),"hold keeps 4X through the same spikes");
        check(!spiky.sustainableForInterval(t,333333,0.3,34.0,hold),"a queue longer than one interval is an overload in every mode");
        // Own threshold: the same 81% load steps down below it and holds above it.
        const auto own=[](int percent){return FgKeepPolicy::forMode(FgKeepMode::Custom,percent);};
        check(!spiky.sustainableForInterval(t,333333,0.3,0.0,own(75)),"a 75% threshold steps an 82% load down");
        check(spiky.sustainableForInterval(t,333333,0.3,0.0,own(97)),"a 97% threshold keeps it");
        check(own(90).typicalLimit==balanced.typicalLimit&&own(90).spikeLimit>1.119&&own(90).spikeLimit<1.121&&own(90).missesToStepDown==balanced.missesToStepDown&&balanced.typicalLimit<hold.typicalLimit,"90% is Balanced");
        check(own(100).missesToStepDown==hold.missesToStepDown&&own(100).cooldown100ns==hold.cooldown100ns&&own(100).typicalLimit==hold.typicalLimit&&std::abs(own(100).spikeLimit-hold.spikeLimit)<1e-9&&studio::engine::fgKeepPercentDefault==100&&studio::engine::fgKeepMode()==FgKeepMode::Hold,"100%, the default, is Hold");
        check(own(5).typicalLimit==own(60).typicalLimit&&own(500).typicalLimit==own(110).typicalLimit,"the threshold is clamped to 60-110%");
        check(std::abs(balanced.reduceAtMs(20.0,0.5)-17.5)<1e-9&&std::abs(own(110).reduceAtMs(20.0,0.0)-22.0)<1e-9,"the gauge mark is the threshold less the presentation");
        check(protect.reduceAtMs(20.0,0.0)>20.0&&balanced.reduceAtMs(0.0,0.0)<0&&balanced.reduceAtMs(1.0,5.0)<0,"no mark without a usable budget");
        studio::engine::FgRecoveryBudget heavyLoad;t=80000000;
        for(int i=0;i<30;++i){heavyLoad.complete(37.0,true,false,t,32.0);t+=333333;}
        check(!heavyLoad.sustainableForInterval(t,333333,0.3,0.0,balanced)&&!heavyLoad.sustainableForInterval(t,333333,0.3,0.0,hold),"a steady 37 ms group on 33.3 ms still steps down");
        check(protect.cooldown(0)==80000000&&protect.cooldown(5)==320000000,"protect keeps the 8/16/32 s cooldown");
        check(balanced.cooldown(0)==20000000&&balanced.cooldown(9)==80000000&&hold.cooldown(9)==20000000,"balanced retries after 2-8 s, hold after 1-2 s");
        for(const double present:{0.0,0.3,4.0})for(const double queued:{0.0,8.0,25.0})
            check(spiky.sustainableForInterval(t,333333,present,queued,protect)==spiky.sustainableForInterval(t,333333,present,queued),"protect is the upstream rule");
    }
    {// Wave 9A+9B: tapered phaseAllowance, Live Base-Cost Thermometer, sustainableForInterval, and 80-90% LiveDeadlineMargin.
        studio::engine::FgRecoveryBudget taper;
        taper.fgCost(16,80000000);taper.complete(35.0,true,false,80000000,16); // 35.0 / 33.33 = 1.05x
        // P0-5 (2.2.3 stabilisation, user-approved handoff): the 1.00-1.10x taper is gone;
        // a pair 5% over budget gets no phase allowance, so capture cannot keep admitting it.
        check(taper.phaseAllowance(80000000,333333)==0,"a pair 1.05x over budget earns no phase allowance");
        check(!taper.sustainableForInterval(80000000,333333,0.5,2.0),"over-budget pair with queued GPU work fails sustainability check");
        check(taper.sustainableForInterval(80000000,400000,0.5,0.0),"within-budget pair passes sustainability check");
        // False-downgrade regression (2.2.4, field log 2026-12-04):
        // Normal 2-batch pipelining (queuedMs=8.7 ms) at 31.34+0.34=31.68 ms on a 33.33 ms budget,
        // and triple-P95 sum at 32.56+0.34=32.90 ms with 0 queued, MUST stay sustainable;
        // deep queue buildup (>60% of budget = >20 ms) still tightens to 0.98x.
        studio::engine::FgRecoveryBudget pipelined;
        pipelined.fgCost(30.9,80000000);pipelined.complete(31.34,true,false,80000000,30.9);
        check(pipelined.sustainableForInterval(80000000,333333,0.34,8.73),
              "in-budget pipelined pair (31.68 ms / 33.33 ms, queued 8.73 ms) stays sustainable");
        studio::engine::FgRecoveryBudget tightP95;
        tightP95.fgCost(32.16,80000000);tightP95.complete(32.56,true,false,80000000,32.16);
        check(tightP95.sustainableForInterval(80000000,333333,0.34,0.0),
              "triple-P95 pair under budget (32.90 ms / 33.33 ms) stays sustainable");
        check(!tightP95.sustainableForInterval(80000000,333333,0.34,22.0),
              "deep queue buildup (>60% frame budget) tightens sustainability check");
        // Live Base-Cost Thermometer: base drop >= 1.5 ms sets baseCooled() and clears FgCostSettling hold.
        studio::engine::FgRecoveryBudget thermo;
        int64_t t=90000000;
        for(int i=0;i<12;++i){thermo.complete(22.0,false,false,t);t+=333333;}
        thermo.noteStepDown(t);
        // B2 (revised): the snapshot is the mean of the 8 groups after the step-down.
        for(int i=0;i<8;++i){thermo.complete(22.0,false,false,t);t+=333333;}
        check(!thermo.baseCooled(),"steady base cost does not report cooled");
        for(int i=0;i<12;++i){thermo.complete(17.0,false,false,t);t+=333333;}
        check(thermo.baseCooled(),"a sustained base cost drop below the post-step-down level reports cooled");
        thermo.noteFullEval(t);
        check(!thermo.baseCooled(),"noteFullEval clears cooled snapshot");
        // B2 (2.2.3 plan): relative threshold. With no NR the base is 1-2 ms and never
        // fell by a fixed 1.5 ms; 15% (at least 0.3 ms) of the snapshot now counts.
        studio::engine::FgRecoveryBudget light;
        for(int i=0;i<12;++i){light.complete(2.0,false,false,t);t+=333333;}
        light.noteStepDown(t);
        for(int i=0;i<8;++i){light.complete(2.0,false,false,t);t+=333333;}
        for(int i=0;i<3;++i){light.complete(1.9,false,false,t);t+=333333;}
        check(!light.baseCooled(),"a 0.1 ms dip of a 2 ms base is no cool-down");
        for(int i=0;i<12;++i){light.complete(1.4,false,false,t);t+=333333;}
        check(light.baseCooled(),"a light base that fell by 0.6 ms reports cooled");
        // Review P1: stopping FG lowers the measured base by itself (field log: 3.4 ms with
        // FG, 1.45 ms without). That drop right after the step-down is no cool-down.
        studio::engine::FgRecoveryBudget fgOff;
        for(int i=0;i<12;++i){fgOff.complete(3.4,false,false,t);t+=333333;}
        fgOff.noteStepDown(t);
        bool woke=false;for(int i=0;i<60;++i){fgOff.complete(1.45,false,false,t);t+=333333;woke|=fgOff.baseCooled();}
        check(!woke,"the base drop of FG stopping does not read as a cool-down");
        studio::engine::FgCostSettling settling;
        settling.observe(false,true,t);settling.observe(false,true,t+20000000);
        settling.observe(true,false,t+21000000);
        check(settling.holding(t+21000001),"settling holds after failed probe");
        settling.clearHoldOnCooling();
        check(!settling.holding(t+21000001),"clearHoldOnCooling wakes FG immediately");
        // Load-aware LiveDeadlineMargin: expands past 1.0 ms at 88% load, stays capped at 1.2 ms in UltraLow.
        studio::engine::LiveDeadlineMargin heavy,heavyUltra;
        int64_t hn=100000000,un=100000000;
        for(int i=0;i<400;++i){
            hn+=166667;const auto ex=heavy.extra(),dl=hn+ex;
            heavy.observe(hn,dl,dl-ex+22000,ex,0.88,false);
            un+=166667;const auto uex=heavyUltra.extra(),udl=un+uex;
            heavyUltra.observe(un,udl,udl-uex+22000,uex,0.88,true);
        }
        check(heavy.extra()>18000&&heavy.extra()<=studio::engine::LiveDeadlineMargin::kHeavyMax100ns,
              "88% GPU load expands LiveDeadlineMargin past 1.0 ms up to 3.0 ms");
        check(heavyUltra.extra()<=12000,"UltraLow keeps heavy-load margin capped at 1.2 ms");
    }
    {// FgRecoveryBudget keeps the last measured full group after a step-down (P0-2).
        studio::engine::FgRecoveryBudget kept;int64_t t=120000000;
        kept.fgCost(32.85,t);kept.complete(33.06,true,false,t,32.85);
        check(kept.predictedFull(t)&&std::abs(*kept.predictedFull(t)-33.06)<0.01,"a full 4K VFG 3X group reports its whole cost");
        for(int i=0;i<90;++i){t+=333333;kept.complete(16.4,true,false,t,16.2,false);}  // 3 s of reduced 2X groups
        check(kept.predicted(t).value_or(0)<1.0,"the admission estimate still lets the old FG cost expire (2.2.2 design)");
        check(kept.predictedFull(t)&&std::abs(*kept.predictedFull(t)-33.06)<0.01&&kept.lastFullCostAt()==120000000,
              "logs, the interface and probe decisions keep the measured 33.06 ms instead of the 0.2 ms base");
        kept.reset();check(!kept.predictedFull(t),"a new settings revision forgets it");
    }
    {// GpuOverloadGuard & AutoRealtimeGate (2.2.4 redesign):
        using G=studio::engine::GpuOverloadGuard;
        const int64_t S=G::kSecond100ns,frame=333333;const double interval=33.333;
        auto feed=[&](G& g,int64_t from,int64_t to,double readyMs,bool stepped,double util,bool steady,int& events,int compMode=-1){
            for(int64_t t=from;t<to;t+=frame){g.observeReady(t,readyMs);G::Input in;in.now=t;in.intervalMs=interval;in.fgSteppedDown=stepped;in.gpuUtil=util;in.steady=steady;in.compositionMode=compMode;events+=g.update(in)!=0;}
        };
        int events=0;G light;feed(light,0,30*S,20.0,false,70.0,true,events);
        check(!light.engaged()&&events==0,"a load that fits (ready 20 ms, 70% GPU) never leaves Realtime");
        // False-positive removal: pipelined readyP95 and adaptive FG step-down must NOT trip the guard.
        G noFalsePositives;events=0;feed(noFalsePositives,0,10*S,80.0,true,75.0,true,events);
        check(!noFalsePositives.engaged()&&events==0,"high ready P95 and FG step-down alone never engage GpuOverloadGuard");
        // Multi-sample confirmation (4.0 s): a 1 s or 3.5 s GPU spike must NOT engage.
        G spike1s;events=0;feed(spike1s,0,1*S,20.0,false,98.0,true,events);
        feed(spike1s,1*S,4*S,20.0,false,70.0,true,events);
        check(!spike1s.engaged()&&events==0,"a 1 s 98% GPU spike does not engage GpuOverloadGuard");
        G util;events=0;feed(util,0,35*S/10,25.0,false,96.0,true,events);
        check(!util.engaged()&&events==0,"3.5 s of 96% GPU does not engage yet (requires 4 s)");
        feed(util,35*S/10,5*S,25.0,false,96.0,true,events);
        check(util.engaged()&&util.reason()==G::Reason::GpuUtil&&util.tripCount()==1&&events==1,"96% GPU utilisation sustained for 4 s drops to High once");
        events=0;feed(util,5*S,40*S,25.0,false,88.0,true,events);
        check(util.engaged()&&events==0,"88% utilisation is not clean enough to release (hysteresis < 85%)");
        G transient;events=0;feed(transient,0,10*S,80.0,true,99.0,false,events);
        check(!transient.engaged()&&events==0,"opening / applying / fullscreen settle (not steady) never switches");
        G flicker;events=0;
        for(int64_t t=0;t<20*S;t+=frame){const bool hot=t%(3*S)<15*S/10;flicker.observeReady(t,15.0);G::Input in;in.now=t;in.intervalMs=interval;in.gpuUtil=hot?98.0:70.0;in.steady=true;events+=flicker.update(in)!=0;}
        check(!flicker.engaged()&&events==0,"1.5 s GPU spikes every 3 s never hold for the 4 s needed to switch");
        G heldState;events=0;feed(heldState,0,5*S,20.0,false,96.0,true,events);
        feed(heldState,5*S,40*S,10.0,false,30.0,false,events);
        check(heldState.engaged()&&events==1,"transient states hold the current state instead of counting as clean");
        // Explicit DWM composition (compositionMode == 0) engages after 3.0 s.
        G dwmComp;events=0;feed(dwmComp,0,25*S/10,10.0,false,40.0,true,events,0);
        check(!dwmComp.engaged()&&events==0,"2.5 s of explicit DWM composition does not engage yet");
        feed(dwmComp,25*S/10,35*S/10,10.0,false,40.0,true,events,0);
        check(dwmComp.engaged()&&dwmComp.reason()==G::Reason::DwmComposition&&events==1,"3 s of explicit DWM composition engages High");
        events=0;feed(dwmComp,35*S/10,35*S,10.0,false,40.0,true,events,0);
        check(dwmComp.engaged()&&events==0,"ongoing DWM composition stays at High");
        feed(dwmComp,35*S,61*S,10.0,false,40.0,true,events,-1);
        check(!dwmComp.engaged()&&events==1,"clearing DWM composition releases after 25 s clean");
        // Scanout wait: Present -> scanout P95 > max(3 refresh periods, 10 ms) sustained 4 s engages.
        const auto scanoutRun=[&](G& guard,int64_t from,int64_t to,double scanoutMs,double refreshMs){
            int changes=0;
            for(int64_t t=from;t<to;t+=S/10){
                guard.observeReady(t,8.0);
                G::Input in;in.now=t;in.intervalMs=16.7;in.gpuUtil=40.0;in.steady=true;in.scanoutP95Ms=scanoutMs;in.refreshMs=refreshMs;
                changes+=guard.update(in)!=0;
            }
            return changes;
        };
        G composed;
        check(scanoutRun(composed,0,2*S,28.1,4.167)==0&&!composed.engaged(),"2 s of slow scanout does not engage yet (requires 4 s)");
        check(scanoutRun(composed,2*S,5*S,28.1,4.167)==1&&composed.engaged()&&composed.reason()==G::Reason::ScanoutWait,
              "slow scanout sustained 4 s (28 ms at 240 Hz) holds High");
        check(scanoutRun(composed,5*S,35*S,12.1,4.167)==0&&composed.engaged(),"12.1 ms at High (above 10 ms floor) is not clean: High stays");
        check(scanoutRun(composed,35*S,55*S,3.0,4.167)==0&&composed.engaged(),"20 s clean is not enough to release (requires 25 s)");
        check(scanoutRun(composed,55*S,61*S,3.0,4.167)==1&&!composed.engaged(),"direct flip releases after 25 s clean");
        G floor320;
        check(scanoutRun(floor320,0,10*S,9.5,3.125)==0&&!floor320.engaged(),"9.5 ms at 320 Hz stays under the 10 ms scanout floor");
        G direct;
        check(scanoutRun(direct,0,10*S,4.0,4.167)==0&&!direct.engaged(),"one refresh of scanout wait never engages");
        G slowPanel;
        check(scanoutRun(slowPanel,0,10*S,30.0,16.7)==0&&!slowPanel.engaged(),"two periods at 60 Hz is no harm signal");
        G unknown;
        check(scanoutRun(unknown,0,10*S,-1.0,4.167)==0&&!unknown.engaged(),"no scanout statistics engage nothing");
        // Exponential release backoff: 25 s -> 60 s -> 120 s -> 4th trip latches High for stint; reset() clears cleanly.
        auto stepGuard=[&](G& g,int64_t& cur,int64_t dur,double gpuUtil){
            int changes=0;const int64_t end=cur+dur;
            for(;cur<end;cur+=S/2){G::Input in;in.now=cur;in.intervalMs=16.7;in.gpuUtil=gpuUtil;in.steady=true;changes+=g.update(in)!=0;}
            return changes;
        };
        G backoff;int64_t bt=0;
        check(stepGuard(backoff,bt,5*S,97.0)==1&&backoff.engaged()&&backoff.tripCount()==1&&backoff.releaseDuration100ns()==25*S,"trip 1 engages with 25 s release backoff");
        check(stepGuard(backoff,bt,24*S,50.0)==0&&backoff.engaged(),"trip 1 still holds at 24 s clean");
        check(stepGuard(backoff,bt,2*S,50.0)==1&&!backoff.engaged(),"trip 1 releases at 25 s clean");
        check(stepGuard(backoff,bt,5*S,97.0)==1&&backoff.engaged()&&backoff.tripCount()==2&&backoff.releaseDuration100ns()==60*S,"trip 2 engages with 60 s release backoff");
        check(stepGuard(backoff,bt,59*S,50.0)==0&&backoff.engaged(),"trip 2 still holds at 59 s clean");
        check(stepGuard(backoff,bt,2*S,50.0)==1&&!backoff.engaged(),"trip 2 releases at 60 s clean");
        check(stepGuard(backoff,bt,5*S,97.0)==1&&backoff.engaged()&&backoff.tripCount()==3&&backoff.releaseDuration100ns()==120*S,"trip 3 engages with 120 s release backoff");
        check(stepGuard(backoff,bt,119*S,50.0)==0&&backoff.engaged(),"trip 3 still holds at 119 s clean");
        check(stepGuard(backoff,bt,2*S,50.0)==1&&!backoff.engaged(),"trip 3 releases at 120 s clean");
        check(stepGuard(backoff,bt,5*S,97.0)==1&&backoff.engaged()&&backoff.tripCount()==4&&backoff.latchedHigh(),"trip 4 latches High for the fullscreen stint");
        check(stepGuard(backoff,bt,300*S,50.0)==0&&backoff.engaged()&&backoff.latchedHigh(),"trip 4 stays latched High even after 300 s clean");
        backoff.reset();
        check(!backoff.engaged()&&!backoff.latchedHigh()&&backoff.tripCount()==0,"reset clears overload backoff and latch on fullscreen exit");
        check(stepGuard(backoff,bt,5*S,97.0)==1&&backoff.tripCount()==1&&backoff.releaseDuration100ns()==25*S,"after reset trip count restarts at 1 (25 s)");
        // AutoRealtimeGate: -1 promotes in fullscreen, 3 s occlusion grace ignores toasts, reset clears latch cleanly.
        using Gate=studio::engine::AutoRealtimeGate;
        Gate gate;
        bool changed=false;for(int64_t t=0;t<3*S;t+=S/10)changed|=gate.update(t,0);
        check(!changed&&!gate.confirmed()&&gate.holdReason()==Gate::HoldReason::DwmComposition,"reported DWM composition keeps Auto at High");
        changed=false;for(int64_t t=3*S;t<=5*S;t+=S/10)changed|=gate.update(t,-1);
        check(changed&&gate.confirmed(),"unavailable DXGI composition report (-1) promotes fullscreen Auto to Realtime after 2 s");
        changed=false;for(int64_t t=6*S;t<7*S;t+=S/10)changed|=gate.update(t,-1,true);
        check(!changed&&gate.confirmed(),"1 s transient toast occlusion preserves fullscreen Realtime");
        check(!gate.update(7*S,-1,false)&&gate.confirmed(),"clearing transient occlusion keeps Realtime");
        changed=false;for(int64_t t=8*S;t<105*S/10;t+=S/10)changed|=gate.update(t,-1,true);
        check(!changed&&gate.confirmed(),"2.5 s toast occlusion stays within the 3 s grace");
        check(!gate.update(106*S/10,-1,false)&&gate.confirmed(),"toast ending before 3 s never drops priority");
        check(!gate.update(11*S,-1,true)&&gate.confirmed(),"occlusion countdown starts cleanly");
        check(!gate.update(139*S/10,-1,true)&&gate.confirmed(),"2.9 s occlusion has not dropped yet");
        check(gate.update(14*S,-1,true)&&!gate.confirmed()&&gate.holdReason()==Gate::HoldReason::Occluded,"3 s sustained occlusion drops Auto back to High");
        check(!gate.update(15*S,2,false)&&!gate.confirmed(),"unoccluded direct flip begins 2 s re-confirmation");
        check(!gate.update(169*S/10,2,false)&&!gate.confirmed(),"1.9 s unoccluded is not enough to re-promote yet");
        check(gate.update(17*S,2,false)&&gate.confirmed(),"2 s unoccluded independent flip restores Realtime");
        changed=false;for(int64_t t=18*S;t<185*S/10;t+=S/10)changed|=gate.update(t,0);
        check(!changed&&gate.confirmed(),"half a second of composition does not switch");
        for(int64_t t=185*S/10;t<195*S/10;t+=S/10)changed|=gate.update(t,3);
        check(changed&&!gate.confirmed()&&gate.holdReason()==Gate::HoldReason::DwmComposition,"a second of composition failure returns to High");
        gate.update(20*S,1);
        check(gate.update(22*S,1)&&gate.confirmed(),"a confirmed overlay enables fullscreen Realtime");
        check(!gate.reportSlowScanout()&&!gate.latchedHigh(),"one active Realtime scanout trip can recover");
        check(gate.reportSlowScanout()&&gate.update(22*S+1,2)&&!gate.confirmed()&&gate.latchedHigh(),"second scanout trip latches High");
        gate.reset();
        check(!gate.latchedHigh()&&!gate.confirmed(),"fullscreen exit reset clears AutoRealtimeGate latch cleanly");
        gate.update(23*S,-1);
        check(gate.update(25*S,-1)&&gate.confirmed()&&!gate.latchedHigh(),"re-entering fullscreen after reset can confirm Realtime again");
    }
    {// Issue #481: Auto-Dedup FSR FG 2X clock alignment, warmingHistory B-deadline, and hold reset.
        using namespace studio::engine;
        const int64_t transport=333333;  // 30 fps Elgato 4K X capture
        const int64_t interval=333333;
        const int64_t half=interval/2;
        const int64_t pairExtra=2500;
        const int64_t legacyDelay=interval+20000;  // 35.3 ms
        const int64_t allowance=transport/2;       // 16.7 ms
        const int64_t phaseLimit=legacyDelay+allowance;
        LiveArrivalSmoother arrival;
        LivePairLatency pairLatency;
        FgRecoveryBudget fgBudget;
        LiveFgRejectionHold hold;
        PresentationScheduler timeline;
        int64_t t=100000000;
        int64_t pts=0;
        int64_t steadyPhase=0;
        // 1. Steady-state 30 fps Auto-Dedup: base=14.6 ms, fg=4.2 ms (ready=cb+19.5 ms).
        //    With admissionAnchor aligned to max(presentAnchor, cb), pairLatency converges near
        //    ~20.5 ms without +5.5 ms phantom inflation from comparing against raw callback time.
        for(int i=0;i<60;++i){
            t+=interval; pts+=interval;
            const int64_t presentAnchor=arrival.contentAnchor(pts,pts,t,transport);
            const int64_t admissionAnchor=std::max(presentAnchor,t);
            const int64_t basePhase=pairLatency.select(t,legacyDelay,interval,2,allowance,true,!hold.held(),false);
            int64_t pairDelay=basePhase+pairExtra;
            timeline.resetPair(1,pts,admissionAnchor,pairDelay);
            const int64_t lastGen=pts-half;
            const int64_t earliest=t+fgBudget.requiredDeadlineLead(t,1.4,0.3,false,0.0);
            const int64_t needed=earliest-admissionAnchor+pts-lastGen-pairExtra;
            pairDelay=pairLatency.enforceAdmissionFloor(needed,phaseLimit)+pairExtra;
            timeline.resetPair(1,pts,admissionAnchor,pairDelay);
            const int64_t dl=timeline.deadline(lastGen);
            check(fgBudget.admitBy(dl,earliest),"#481 steady Auto-Dedup pair admits with aligned anchor");
            fgBudget.complete(14.6,false,false,t+146000);
            fgBudget.complete(18.8,true,false,t+195000,4.2);
            const int64_t ready=t+195000;
            const int64_t req=ready-presentAnchor+pts-lastGen;
            pairLatency.observe(ready,req);
            steadyPhase=pairDelay;
        }
        check(steadyPhase<240000,"#481 aligned admissionAnchor avoids +5.5 ms phantom phase inflation");
        // 2. SceneCut (warmingHistory=true) with a 26 ms warmup cost spike:
        //    checking targetPts=batch.b100ns (no generated frame emitted) admits directly!
        fgBudget.complete(26.0,true,true,t+10000);
        {
            t+=interval; pts+=interval;
            const int64_t presentAnchor=arrival.contentAnchor(pts,pts,t,transport);
            const int64_t admissionAnchor=std::max(presentAnchor,t);
            const int64_t basePhase=pairLatency.select(t,legacyDelay,interval,2,allowance,true,!hold.held(),false);
            int64_t pairDelay=basePhase+pairExtra;
            timeline.resetPair(1,pts,admissionAnchor,pairDelay);
            const int64_t targetPts=pts;  // warmingHistory -> real frame B deadline
            const int64_t earliest=t+fgBudget.requiredDeadlineLead(t,1.4,0.3,true,0.0);
            const int64_t needed=earliest-admissionAnchor+pts-targetPts-pairExtra;
            pairDelay=pairLatency.enforceAdmissionFloor(needed,phaseLimit)+pairExtra;
            timeline.resetPair(1,pts,admissionAnchor,pairDelay);
            check(fgBudget.admitBy(timeline.deadline(targetPts),earliest),
                  "#481 SceneCut warmingHistory seed admits against real frame B deadline");
        }
        // 3. Severe transient stall (>1 s) forces LiveFgRejectionHold entry:
        //    resetting pairLatency on hold entry + rememberPhase=!held prevents permanent 1X lock!
        fgBudget.complete(80.0,true,true,t+10000);
        fgBudget.complete(80.0,false,false,t+10000);
        bool enteredHold=false;
        for(int i=0;i<40;++i){
            t+=interval; pts+=interval;
            fgBudget.complete(80.0,false,false,t);
            const bool wasHeld=hold.held();
            const int64_t presentAnchor=arrival.contentAnchor(pts,pts,t,transport);
            const int64_t admissionAnchor=std::max(presentAnchor,t);
            const int64_t basePhase=pairLatency.select(t,legacyDelay,interval,2,allowance,true,!hold.held(),false);
            const int64_t pairDelay=basePhase+pairExtra;
            timeline.resetPair(1,pts,admissionAnchor,pairDelay);
            const int64_t earliest=t+fgBudget.requiredDeadlineLead(t,1.4,0.3,true,0.0);
            const bool admitted=fgBudget.admitBy(timeline.deadline(pts),earliest);
            hold.observe(t,admitted,false,false);
            if(!wasHeld&&hold.held()){enteredHold=true;pairLatency.reset();}
            if(enteredHold)break;
        }
        check(enteredHold&&hold.held(),"#481 sustained stall enters LiveFgRejectionHold");
        // Now GPU load returns to normal (14.6 base + 4.2 fg) after warmup ages out (>2 s).
        t+=25000000;  // 2.5 s later: stale 55 ms samples expired
        fgBudget.complete(14.6,false,false,t);
        bool recovered=false;
        for(int i=0;i<15;++i){
            t+=interval; pts+=interval;
            const int64_t presentAnchor=arrival.contentAnchor(pts,pts,t,transport);
            const int64_t admissionAnchor=std::max(presentAnchor,t);
            const int64_t basePhase=pairLatency.select(t,legacyDelay,interval,2,allowance,true,!hold.held(),false);
            const int64_t pairDelay=basePhase+pairExtra;
            timeline.resetPair(1,pts,admissionAnchor,pairDelay);
            const int64_t earliest=t+fgBudget.requiredDeadlineLead(t,1.4,0.3,true,0.0);
            const bool admitted=fgBudget.admitBy(timeline.deadline(pts),earliest);
            hold.observe(t,admitted,false,false);
            if(!hold.held()){recovered=true;break;}
        }
        check(recovered&&!hold.held(),"#481 LiveFgRejectionHold recovers automatically once GPU cost returns to budget");
    }
    return failures?1:0;
}

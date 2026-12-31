"""Opt-in frame interval and renderer-stage telemetry; no timing-policy changes."""
from pathlib import Path
root=Path(__file__).resolve().parent.parent/'lib/RT64/src/hle'
def patch(file,anchor,body):
 p=root/file;s=p.read_text()
 marker='// bh: frame timing '+file
 if marker in s:return
 if s.count(anchor)!=1:raise SystemExit('Frame telemetry anchor changed: '+file)
 s='#include "../../../../include/bh/frame_stats.h"\n'+s
 s=s.replace(anchor,anchor+'\n'+marker+'\n'+body,1);p.write_text(s)
patch('rt64_present_queue.cpp','presentProfiler.logAndRestart();','''                if (swapChainValid && bh::timing::enabled()) {
                    static bh::timing::Samples samples;
                    static auto previous=bh::timing::Clock::now();
                    const auto now=bh::timing::Clock::now();
                    samples.add("present",std::chrono::duration<double,std::milli>(now-previous).count());
                    previous=now;
                }''')
p=root/'rt64_workload_queue.cpp';s=p.read_text()
marker='// bh: frame matching timing'
if marker not in s:
 anchor='curFrame.match(ext.workloadGraphicsWorker, *this, prevFrame, ext.workloadVelocityUploader, velocityUploaderUsed, tileInterpolationUsed, lookAtInterpolationUsed);'
 assert s.count(anchor)==1
 s='#include "../../../../include/bh/frame_stats.h"\n'+s
 s=s.replace(anchor,'''{ // bh: frame matching timing
                        static bh::timing::Samples samples;
                        bh::timing::Scope timer(samples,"match");
                        '''+anchor+'\n                    }')
 p.write_text(s)

p=root/'rt64_game_frame.cpp';s=p.read_text()
if '// bh: candidate timing' not in s:
 s='#include "../../../../include/bh/frame_stats.h"\n'+s
 a='        // Traverse the map and fill the set with all the combinations of transforms to check.'
 s=s.replace(a,"""        // bh: candidate timing
        const auto candidateBegin=bh::timing::enabled()?bh::timing::Clock::now():bh::timing::Clock::time_point{};
"""+a,1)
 a='        // Compute all the differences between transforms and insert them into a vector that will be sorted according to the differences.'
 s=s.replace(a,"""        if(bh::timing::enabled()) {
            static bh::timing::Samples timings;
            timings.add("candidates",std::chrono::duration<double,std::milli>(bh::timing::Clock::now()-candidateBegin).count());
            static unsigned reports=0;
            if(++reports%200==0) std::fprintf(stderr,"[bh-match] calls=%zu,%zu transforms=%zu tiles=%zu lookat=%zu\\n",
                curCallHashMap.size(),prevCallHashMap.size(),transformCheckSet.size(),tileCheckSet.size(),lookAtCheckSet.size());
        }
"""+a,1)
 p.write_text(s)

# Diagnose missing interpolation separately from slow rendering.
p=root/'rt64_workload_queue.cpp';s=p.read_text()
if '// bh: workload delivery timing' not in s:
 a='                threadConfigurationValidate();'
 assert s.count(a)==1
 s=s.replace(a,"""                // bh: workload delivery timing
                if (bh::timing::enabled()) {
                    static bh::timing::Samples setup, render;
                    setup.add("work_setup",setupTimeMicro/1000.0);
                    render.add("work_render",renderTimeTotalMicro/1000.0);
                    static unsigned reports=0, missing=0, skipped=0, requested=0, delivered=0;
                    missing+=!generateInterpolatedFrames;skipped+=skippedFrames||skipWorkloadNow;
                    requested+=displayFrames;delivered+=framesRendered;
                    if (++reports==100) {
                        std::fprintf(stderr,"[bh-work] no_interpolation=%u skipped=%u frames=%u/%u rate=%u target_fb=%d pairs=%u\\n",
                            missing,skipped,delivered,requested,workload.viOriginalRate,interpolationTargetFbPairIndex,workload.fbPairCount);
                        reports=missing=skipped=requested=delivered=0;
                    }
                }
"""+a,1)
 p.write_text(s)

p=root/'rt64_workload_queue.cpp';s=p.read_text()
if '// bh: interpolation target diagnostics' not in s:
 a='                float prevFrameWeight = 0.0f;'
 assert s.count(a)==1
 s=s.replace(a,"""                // bh: interpolation target diagnostics
                if (bh::timing::enabled() && interpolationTargetKey.isEmpty() && workload.viOriginalRate==20) {
                    std::scoped_lock<std::mutex> lock(ext.sharedResources->managerMutex);
                    static unsigned misses=0;
                    if (++misses%20==1) {
                        std::fprintf(stderr,"[bh-target] missing pairs=%u paused=%d\\n",workload.fbPairCount,workload.paused);
                        for (uint32_t f=0;f<workload.fbPairCount;++f) {
                            const auto& pair=workload.fbPairs[f];
                            auto* fb=ext.sharedResources->framebufferManager.find(pair.colorImage.address);
                            std::fprintf(stderr,"[bh-target] pair=%u color=%08X width=%u empty=%d candidate=%d enabled=%d calls=%u\\n",
                                f,pair.colorImage.address,pair.colorImage.width,pair.drawColorRect.isEmpty(),pair.earlyPresentCandidate(),
                                fb?int(fb->interpolationEnabled):-1,pair.gameCallCount);
                        }
                    }
                }
"""+a,1)
 p.write_text(s)

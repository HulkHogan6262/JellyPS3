#include "player/audio_output.h"

#include <audio/audio.h>
#include <string.h>
#include <sys/event_queue.h>
#include <sys/thread.h>
#include <sysmodule/sysmodule.h>

#include "utils/log.h"

namespace {
const u32 kBlocks = AUDIO_BLOCK_16;
// Blocks of 5.3 ms written ahead of the one being played: survives a late wake-up of 10 ms.
const u32 kAhead = 3;

class Ps3Audio : public AudioOutput {
 public:
  ~Ps3Audio() override {
    if (running_) {
      stop_ = true;
      u64 ret;
      sysThreadJoin(thread_, &ret);
    }
    if (started_) audioPortStop(port_);
    if (queued_) {
      audioRemoveNotifyEventQueue(key_);
      sysEventQueueDestroy(queue_, 0);
    }
    if (opened_) audioPortClose(port_);
    if (ready_) audioQuit();
  }

  bool start(AudioSource* source) override {
    source_ = source;
    static bool loaded = false;
    if (!loaded) sysModuleLoad(SYSMODULE_AUDIO);  // an error means that it was loaded already
    loaded = true;
    s32 e = audioInit();
    if (e != 0) return fail("init", e);
    ready_ = true;
    audioPortParam param;
    memset(&param, 0, sizeof param);
    param.numChannels = AUDIO_PORT_2CH;
    param.numBlocks = kBlocks;
    if ((e = audioPortOpen(&param, &port_)) != 0) return fail("open", e);
    opened_ = true;
    if ((e = audioGetPortConfig(port_, &config_)) != 0) return fail("config", e);
    if ((e = audioCreateNotifyEventQueue(&queue_, &key_)) != 0) return fail("queue", e);
    if ((e = audioSetNotifyEventQueue(key_)) != 0) {
      sysEventQueueDestroy(queue_, 0);
      return fail("notify", e);
    }
    queued_ = true;
    sysEventQueueDrain(queue_);
    memset(block(0), 0, kBlocks * AUDIO_BLOCK_SAMPLES * 2 * sizeof(float));
    if ((e = audioPortStart(port_)) != 0) return fail("start", e);
    started_ = true;
    // Far above everything else: it works a few microseconds, but never late.
    if ((e = sysThreadCreate(&thread_, thread_main, this, 200, 16 * 1024, THREAD_JOINABLE,
                             const_cast<char*>("jellyps3-audio"))) != 0)
      return fail("thread", e);
    running_ = true;
    return true;
  }

 private:
  static bool fail(const char* what, s32 e) {
    LOGE("audio: %s failed (%08x)", what, unsigned(e));
    return false;
  }
  float* block(u32 i) const {
    return reinterpret_cast<float*>(static_cast<uintptr_t>(config_.audioDataStart)) + i * AUDIO_BLOCK_SAMPLES * 2;
  }
  u32 playing() const {
    return u32(*reinterpret_cast<volatile u64*>(static_cast<uintptr_t>(config_.readIndex))) % kBlocks;
  }
  static void thread_main(void* self) {
    static_cast<Ps3Audio*>(self)->loop();
    sysThreadExit(0);
  }
  void loop() {
    u32 next = (playing() + 1) % kBlocks;
    while (!stop_) {
      sys_event_t event;
      sysEventQueueReceive(queue_, &event, 20000);  // once per block; the limit is for stop_
      const u32 now = playing();
      u32 ahead = (next + kBlocks - now) % kBlocks;
      if (ahead == 0 || ahead > kAhead + 1) {  // too late: this block was already played
        next = (now + 1) % kBlocks;
        ahead = 1;
      }
      for (; ahead <= kAhead; ahead++) {
        source_->read(block(next), AUDIO_BLOCK_SAMPLES, ahead * AUDIO_BLOCK_SAMPLES);
        next = (next + 1) % kBlocks;
      }
    }
  }

  AudioSource* source_ = nullptr;
  audioPortConfig config_;
  u32 port_ = 0;
  sys_event_queue_t queue_ = 0;
  sys_ipc_key_t key_ = 0;
  sys_ppu_thread_t thread_ = 0;
  bool ready_ = false, opened_ = false, queued_ = false, started_ = false, running_ = false;
  volatile bool stop_ = false;
};
}  // namespace

AudioOutput* AudioOutput::create() { return new Ps3Audio; }

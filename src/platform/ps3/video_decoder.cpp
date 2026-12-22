#include "player/video_decoder.h"

#include <codec/vdec.h>
#include <ppu-asm.h>
#include <string.h>
#include <sys/memory.h>
#include <sys/sem.h>
#include <sys/spu.h>
#include <sys/systime.h>
#include <sysmodule/sysmodule.h>

#include "utils/log.h"

namespace {
const u64 kTimeoutUs = 5000000;  // a broken stream can block the decoder for good
const u32 kTimeout = 0xFFFFFFFF;

class CellDecoder : public VideoDecoder {
 public:
  ~CellDecoder() override { close(); }

  uint32_t open(int level, VideoOutput* output) override {
    static bool ready = false;
    if (!ready) {
      sysSpuInitialize(6, 0);  // an error means that it was done already
      const s32 a = sysModuleLoad(SYSMODULE_VDEC), b = sysModuleLoad(SYSMODULE_VDEC_H264);
      LOGI("video: modules %08x %08x", unsigned(a), unsigned(b));
      ready = true;
    }
    output_ = output;
    vdecType type;
    type.codec_type = VDEC_CODEC_TYPE_H264;
    type.profile_level = level;
    vdecAttr attr;
    memset(&attr, 0, sizeof attr);
    u32 e = vdecQueryAttr(&type, &attr);
    if (e) return e;
    // The system wants whole pages of 1 MB.
    size_ = (attr.mem_size + 0xFFFFF) & ~0xFFFFF;
    if ((e = sysMemoryAllocate(size_, SYS_MEMORY_PAGE_SIZE_1M, &memory_)) != 0) {
      memory_ = 0;
      return e;
    }
    sys_sem_attr_t s;
    memset(&s, 0, sizeof s);
    s.attr_protocol = SYS_SEM_ATTR_PROTOCOL;
    s.attr_pshared = SYS_SEM_ATTR_PSHARED;
    slots_ = attr.cmd_depth < 1 ? 1 : attr.cmd_depth > kQueue ? kQueue : attr.cmd_depth;
    sysSemCreate(&free_, &s, slots_, 64);
    sysSemCreate(&sequence_done_, &s, 0, 64);
    vdecConfig config;
    config.mem_addr = memory_;
    config.mem_size = attr.mem_size;
    config.ppu_thread_prio = 1400;  // between the interface (1001) and our threads (1500)
    config.ppu_thread_stack_size = 16 * 1024;
    config.spu_thread_prio = 100;
    config.num_spus = 4;
    vdecClosure closure;
    closure.fn = u32(__get_opd32(on_message));
    closure.arg = u32(reinterpret_cast<uintptr_t>(this));
    LOGI("video: level %d, %u bytes, queue %u", level, unsigned(attr.mem_size), unsigned(attr.cmd_depth));
    if ((e = vdecOpen(&type, &config, &closure, &handle_)) != 0) {
      release();
      return e;
    }
    open_ = true;
    return 0;
  }

  uint32_t decode(const uint8_t* data, size_t size, uint64_t pts) override {
    if (!started_) {
      const u32 e = vdecStartSequence(handle_);
      if (e) return e;
      started_ = true;
    }
    if (!wait(free_)) return kTimeout;
    vdecAU au;
    memset(&au, 0, sizeof au);
    au.packet_addr = u32(reinterpret_cast<uintptr_t>(data));
    au.packet_size = u32(size);
    au.pts.low = au.dts.low = u32(pts);
    au.pts.hi = au.dts.hi = u32(pts >> 32);
    u64 start = sysGetSystemTime();
    u32 e;
    // Busy although a slot is free: decoded pictures are still waiting to be taken.
    while ((e = vdecDecodeAu(handle_, VDEC_DECODER_MODE_NORMAL, &au)) == VDEC_ERROR_BUSY &&
           sysGetSystemTime() - start < kTimeoutUs) {
      if (held_) start = sysGetSystemTime();
      sysUsleep(500);
    }
    if (e) sysSemPost(free_, 1);
    return e ? e : error_;
  }

  uint32_t flush() override {
    if (!started_) return 0;
    started_ = false;
    const u32 e = vdecEndSequence(handle_);
    if (e) return e;
    return wait(sequence_done_) ? u32(error_) : kTimeout;
  }

  void close() override {
    if (!open_) return;
    flush();
    vdecClose(handle_);
    open_ = false;
    release();
  }

  uint32_t memory() const override { return size_; }

 private:
  // The time during which nobody takes the pictures does not count: the playback may be
  // waiting for the network.
  bool wait(sys_sem_t s) {
    u64 start = sysGetSystemTime();
    while (sysSemWait(s, 200000) != 0) {
      if (held_) start = sysGetSystemTime();
      if (sysGetSystemTime() - start > kTimeoutUs) return false;
    }
    return true;
  }

  void release() {
    sysSemDestroy(free_);
    sysSemDestroy(sequence_done_);
    if (memory_) sysMemoryFree(memory_);
    memory_ = 0;
    size_ = 0;
    error_ = 0;
  }

  static u32 on_message(u32 handle, u32 type, u32 data, u32 arg) {
    CellDecoder* d = reinterpret_cast<CellDecoder*>(static_cast<uintptr_t>(arg));
    switch (type) {
      case VDEC_CALLBACK_AUDONE: sysSemPost(d->free_, 1); break;
      case VDEC_CALLBACK_PICOUT: d->take_picture(handle); break;
      case VDEC_CALLBACK_SEQDONE: sysSemPost(d->sequence_done_, 1); break;
      case VDEC_CALLBACK_ERROR: d->error_ = data ? data : 1; break;
    }
    return 0;
  }

  void take_picture(u32 handle) {
    u32 address = 0;
    if (vdecGetPicItem(handle, &address) != 0) return;
    const vdecPicture* item = reinterpret_cast<const vdecPicture*>(static_cast<uintptr_t>(address));
    vdecPictureFormat format;
    memset(&format, 0, sizeof format);
    format.format_type = VDEC_PICFMT_YUV420P;
    format.color_matrix = VDEC_COLOR_MATRIX_BT709;
    // Only the size is read: PSL1GHT declares pic_order_count with the wrong type, which
    // shifts every later member. Time stamps give the display order instead.
    const vdecH264Info* info = reinterpret_cast<const vdecH264Info*>(static_cast<uintptr_t>(item->codec_specific_addr));
    VideoPicture p;
    p.width = info->width;
    p.height = info->height;
    p.pts = u64(item->pts[0].hi) << 32 | item->pts[0].low;
    void* buffer = nullptr;
    held_ = true;
    if (item->attr == VDEC_PICTURE_NORMAL) buffer = output_->picture_buffer(p, p.width * p.height * 3 / 2);
    held_ = false;
    const s32 e = vdecGetPicture(handle, &format, buffer);  // null: throws it away
    if (buffer && e == 0) output_->picture_done(p, buffer);
    else if (e) error_ = e;
  }

  VideoOutput* output_ = nullptr;
  u32 handle_ = 0, memory_ = 0, size_ = 0, slots_ = 0;
  sys_sem_t free_ = 0, sequence_done_ = 0;
  bool open_ = false, started_ = false;
  volatile bool held_ = false;  // a picture is waiting for room in the output
  volatile u32 error_ = 0;
};
}  // namespace

VideoDecoder* VideoDecoder::create() { return new CellDecoder; }

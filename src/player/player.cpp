#include "player/player.h"

#include "utils/file.h"
#include "utils/log.h"

namespace {
const uint32_t kNoFile = 1, kNoDecoder = 2;
const uint64_t kFrame = 90000 / 24;  // length of the last picture, when nothing tells it
}  // namespace

bool Player::start(const std::string& path, int level, int loops, void* memory, size_t size) {
  stop();
  if (size < 4 * FrameQueue::kFrameSize) return false;  // fewer could block on reordering
  path_ = path;
  level_ = level;
  loops_ = loops;
  queue_.reset(memory, size);
  cancel_ = decoded_ = false;
  error_ = 0;
  clock_running_ = have_first_ = false;
  offset_ = end_ = 0;
  last_ms_ = 0;
  started_ = thread_.start("jellyps3-player", thread_main, this, 64 * 1024);
  return started_;
}

void Player::stop() {
  if (!started_) return;
  cancel_ = true;
  queue_.cancel();
  thread_.join();
  started_ = false;
  LOGI("player: %d pictures shown, %d dropped, error %08x", shown(), dropped(), unsigned(error_));
}

void Player::thread_main(void* self) { static_cast<Player*>(self)->run(); }

void Player::run() {
  std::string stream;
  decoder_.reset(VideoDecoder::create());
  if (!decoder_) error_ = kNoDecoder;
  else if (!read_file(path_, &stream, 16 * 1024 * 1024)) error_ = kNoFile;
  else error_ = decoder_->open(level_, &queue_);
  if (!error_) {
    for (int i = 0; i < loops_ && !cancel_ && !error_; i++) {
      TsDemuxer demuxer(this);
      have_first_ = false;
      if (demuxer.push(reinterpret_cast<const uint8_t*>(stream.data()), stream.size())) demuxer.finish();
      offset_ = end_;
    }
    const uint32_t e = decoder_->flush();
    if (!error_ && !cancel_) error_ = e;
    decoder_->close();
  }
  decoder_.reset();
  for (std::string& u : units_) std::string().swap(u);
  last_ms_ = uint32_t(end_ / 90);
  decoded_ = true;
}

bool Player::on_video(std::string* data, uint64_t pts) {
  if (cancel_) return false;
  // Streams rarely start at 0. The first picture decoded is a key picture, the first shown too.
  if (!have_first_) {
    have_first_ = true;
    first_pts_ = pts;
  }
  const uint64_t t = pts - first_pts_ + offset_;
  if (t + kFrame > end_) end_ = t + kFrame;
  std::string& unit = units_[unit_++ % (VideoDecoder::kQueue + 1)];
  unit.swap(*data);
  error_ = decoder_->decode(reinterpret_cast<const uint8_t*>(unit.data()), unit.size(), t);
  return !error_;
}

bool Player::frame(uint64_t now_us, FrameQueue::Frame* out) {
  if (!started_) return false;
  if (!clock_running_) {
    // Start with a full queue: it absorbs the pictures that take longest to decode.
    if (!(queue_.filled() || decoded_) || !queue_.first_pts(&clock_pts_)) return false;
    clock_us_ = now_us;
    clock_running_ = true;
  }
  return queue_.present(clock(now_us), out);
}

bool Player::finished(uint64_t now_us) const {
  if (!started_ || error_) return true;
  if (!decoded_ || !queue_.empty()) return false;
  return !clock_running_ || clock(now_us) >= uint64_t(last_ms_) * 90;
}

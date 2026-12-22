#include "player/player.h"

#include "utils/file.h"
#include "utils/log.h"

namespace {
const uint32_t kNoFile = 1, kNoDecoder = 2;
const uint64_t kFrame = 90000 / 24;  // length of the last picture, when nothing tells it
const uint64_t kMargin = 90000;       // sound may start a little before the first picture
}  // namespace

bool Player::start(const std::string& path, int level, int loops, void* memory, size_t size) {
  stop();
  if (size < 4 * FrameQueue::kFrameSize) return false;  // fewer could block on reordering
  path_ = path;
  level_ = level;
  loops_ = loops;
  queue_.reset(memory, size);
  audio_.reset();
  output_.reset(AudioOutput::create());
  cancel_ = decoded_ = sound_ = false;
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
  audio_.cancel();
  thread_.join();
  output_.reset();
  started_ = false;
  LOGI("player: %d pictures shown, %d dropped, sound %d, %d gaps, error %08x", shown(), dropped(),
       int(sound_), sound_gaps(), unsigned(error_));
}

void Player::thread_main(void* self) { static_cast<Player*>(self)->run(); }

void Player::run() {
  std::string stream;
  decoder_.reset(VideoDecoder::create());
  if (!decoder_) error_ = kNoDecoder;
  else if (!read_file(path_, &stream, 16 * 1024 * 1024)) error_ = kNoFile;
  else error_ = decoder_->open(level_, &queue_);
  // Without sound the pictures still play, on the system clock.
  audio_open_ = !error_ && output_ && output_->start(&audio_) && audio_decoder_.open(AudioDecoder::kAac);
  if (!error_) {
    for (int i = 0; i < loops_ && !cancel_ && !error_; i++) {
      TsDemuxer demuxer(this);
      have_first_ = false;
      if (demuxer.push(reinterpret_cast<const uint8_t*>(stream.data()), stream.size())) demuxer.finish();
      if (end_ > kMargin) offset_ = end_ - kMargin;
    }
    audio_.end();
    const uint32_t e = decoder_->flush();
    if (!error_ && !cancel_) error_ = e;
    decoder_->close();
  }
  if (audio_decoder_.errors()) LOGW("audio: %d damaged frames", audio_decoder_.errors());
  audio_decoder_.close();
  decoder_.reset();
  for (std::string& u : units_) std::string().swap(u);
  last_ms_ = uint32_t(end_ / 90);
  decoded_ = true;
}

uint64_t Player::time(uint64_t pts) {
  if (!have_first_) {  // streams rarely start at 0
    have_first_ = true;
    first_pts_ = pts;
  }
  return pts + kMargin > first_pts_ ? pts + kMargin - first_pts_ + offset_ : offset_;
}

bool Player::on_audio(std::string* data, uint64_t pts) {
  if (cancel_) return false;
  const uint64_t t = time(pts);
  if (!audio_open_) return true;
  samples_.clear();
  audio_decoder_.decode(reinterpret_cast<const uint8_t*>(data->data()), data->size(), &samples_);
  if (samples_.empty()) return true;
  sound_ = true;
  return audio_.write(samples_.data(), samples_.size() / 2, t);
}

bool Player::on_video(std::string* data, uint64_t pts) {
  if (cancel_) return false;
  const uint64_t t = time(pts);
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
    audio_.play();
  }
  return queue_.present(clock(now_us), out);
}

uint64_t Player::clock(uint64_t now_us) const {
  uint64_t t;
  if (sound_) return audio_.clock(now_us, &t) ? t : clock_pts_;
  return clock_pts_ + (now_us - clock_us_) * 9 / 100;
}

bool Player::finished(uint64_t now_us) const {
  if (!started_ || error_) return true;
  if (!decoded_ || !queue_.empty()) return false;
  return !clock_running_ || clock(now_us) >= uint64_t(last_ms_) * 90;
}

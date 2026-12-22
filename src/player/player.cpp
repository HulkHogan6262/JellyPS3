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
  path_ = path;
  loops_ = loops;
  stream_ = nullptr;
  return begin(level, memory, size);
}

bool Player::start(ByteQueue* stream, int level, void* memory, size_t size) {
  stop();
  stream_ = stream;
  return begin(level, memory, size);
}

bool Player::begin(int level, void* memory, size_t size) {
  if (size < 4 * FrameQueue::kFrameSize) return false;  // fewer could block on reordering
  level_ = level;
  queue_.reset(memory, size);
  audio_.reset();
  output_.reset(AudioOutput::create());
  cancel_ = decoded_ = sound_ = false;
  error_ = 0;
  clock_running_ = clock_set_ = have_first_ = false;
  clock_pts_ = clock_us_ = full_us_ = 0;
  waits_ = 0;
  offset_ = end_ = 0;
  last_ms_ = 0;
  started_ = thread_.start("jellyps3-player", thread_main, this, 256 * 1024);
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
  LOGI("player: %d pictures shown, %d dropped, sound %d, %d gaps, %d waits, error %08x", shown(), dropped(),
       int(sound_), sound_gaps(), waits_, unsigned(error_));
}

void Player::thread_main(void* self) { static_cast<Player*>(self)->run(); }

void Player::run() {
  std::string stream;
  decoder_.reset(VideoDecoder::create());
  if (!decoder_) error_ = kNoDecoder;
  else if (!stream_ && !read_file(path_, &stream, 16 * 1024 * 1024)) error_ = kNoFile;
  else error_ = decoder_->open(level_, &queue_);
  // Without sound the pictures still play, on the system clock.
  audio_open_ = !error_ && output_ && output_->start(&audio_) && audio_decoder_.open(AudioDecoder::kAac);
  if (!error_) {
    if (stream_) {
      TsDemuxer demuxer(this);
      std::string piece(64 * 1024, 0);
      size_t n;
      bool go_on = true;
      while (go_on && (n = stream_->read(reinterpret_cast<uint8_t*>(&piece[0]), piece.size())) != 0)
        go_on = demuxer.push(reinterpret_cast<const uint8_t*>(piece.data()), n);
      if (go_on) demuxer.finish();
      if (demuxer.errors()) LOGW("stream: %u damaged packets", unsigned(demuxer.errors()));
    }
    for (int i = 0; !stream_ && i < loops_ && !cancel_ && !error_; i++) {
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

// Starting with a full queue absorbs the pictures that take longest to decode; a reserve of
// received data absorbs the slow moments of the network.
bool Player::ready(uint64_t now) {
  const size_t kReserve = 2 * 1024 * 1024;
  const uint64_t kPatienceUs = 3000000;  // a light video never fills the reserve; the decoder gives up after 5 s
  if (decoded_) return true;
  if (!queue_.filled() && !audio_.full()) return false;
  if (!stream_ || stream_->ended() || stream_->size() >= kReserve) return true;
  if (!full_us_) full_us_ = now;
  return now - full_us_ > kPatienceUs;
}

bool Player::frame(uint64_t now_us, FrameQueue::Frame* out) {
  if (!started_) return false;
  if (clock_running_ && stream_ && !decoded_ && !stream_->ended() && stream_->size() < 65536 &&
      (queue_.empty() || (sound_ && audio_.low()))) {
    clock_pts_ = clock(now_us);
    clock_running_ = false;
    audio_.pause();
    full_us_ = 0;
    waits_++;
    LOGW("player: waiting for the network");
  }
  if (!clock_running_ && ready(now_us) && (clock_set_ || queue_.first_pts(&clock_pts_) || audio_.full())) {
    clock_us_ = now_us;
    clock_running_ = clock_set_ = true;
    audio_.play();
  }
  if (!clock_set_) return false;
  if (clock_running_ && sound_ && queue_.filled()) audio_.skip_missing();
  return queue_.present(clock_running_ ? clock(now_us) : clock_pts_, out);
}

uint64_t Player::clock(uint64_t now_us) const {
  uint64_t t;
  if (sound_) return audio_.clock(now_us, &t) ? t : clock_pts_;
  return clock_pts_ + (now_us - clock_us_) * 9 / 100;
}

bool Player::finished(uint64_t now_us) const {
  if (!started_ || error_) return true;
  if (!decoded_ || !queue_.empty()) return false;
  return !clock_set_ || clock(now_us) >= uint64_t(last_ms_) * 90;
}

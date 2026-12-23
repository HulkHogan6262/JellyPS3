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
  from_ms_ = delay_ = 0;
  loops_ = loops;
  stream_ = nullptr;
  return begin(level, memory, size);
}

bool Player::start(ByteQueue* stream, int level, void* memory, size_t size, uint32_t from_ms, uint32_t delay) {
  stop();
  stream_ = stream;
  from_ms_ = from_ms;
  delay_ = delay;
  return begin(level, memory, size);
}

bool Player::begin(int level, void* memory, size_t size) {
  if (size < 4 * FrameQueue::kFrameSize) return false;  // fewer could block on reordering
  level_ = level;
  queue_.reset(memory, size);
  audio_.reset();
  units_.reset();
  limiter_.reset();
  output_.reset(AudioOutput::create());
  cancel_ = decoded_ = sound_ = false;
  error_ = 0;
  clock_running_ = clock_set_ = have_first_ = paused_ = false;
  sound_from_ = 0;
  base_ms_ = 0;
  clock_pts_ = clock_us_ = full_us_ = 0;
  waits_ = 0;
  offset_ = end_ = 0;
  last_ms_ = 0;
  start_ms_ = 0;
  begun_us_ = platform::time_us();
  started_ = thread_.start("jellyps3-player", thread_main, this, 256 * 1024);
  return started_;
}

void Player::stop() {
  if (!started_) return;
  cancel_ = true;
  queue_.cancel();
  units_.cancel();
  audio_.cancel();
  thread_.join();
  output_.reset();
  started_ = false;
  LOGI("player: first picture after %u ms, %d shown, %d dropped, sound %d, %d gaps, %d waits, error %08x", unsigned(start_ms_), shown(), dropped(),
       int(sound_), sound_gaps(), waits_, unsigned(error_));
  platform::MemoryInfo memory;
  if (platform::memory_info(&memory)) LOGI("player: %u KB left to the process", unsigned(memory.available / 1024));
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
  const bool video = !error_ && video_thread_.start("jellyps3-video", video_main, this, 64 * 1024);
  if (!error_ && !video) error_ = kNoDecoder;
  if (video) {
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
    last_ms_ = uint32_t(end_ / 90);
    units_.end();
    video_thread_.join();
    decoder_->close();
  }
  if (audio_decoder_.errors()) LOGW("audio: %d damaged frames", audio_decoder_.errors());
  audio_decoder_.close();
  decoder_.reset();
  decoded_ = true;
}

void Player::video_main(void* self) { static_cast<Player*>(self)->run_video(); }

void Player::run_video() {
  std::string units[VideoDecoder::kQueue + 1];  // the decoder reads them after decode() returns
  uint64_t pts;
  for (unsigned i = 0; !error_; i = (i + 1) % (VideoDecoder::kQueue + 1)) {
    std::string().swap(units[i]);
    if (!units_.pop(&units[i], &pts)) break;
    error_ = decoder_->decode(reinterpret_cast<const uint8_t*>(units[i].data()), units[i].size(), pts);
  }
  if (error_) units_.cancel();
  const uint32_t e = decoder_->flush();  // here: `units` must outlive it
  if (!error_ && !cancel_) error_ = e;
}

uint64_t Player::time(uint64_t pts) {
  if (!have_first_) {  // streams rarely start at 0
    have_first_ = true;
    first_pts_ = pts;
    const int64_t base = int64_t(pts) - int64_t(kMargin) - int64_t(delay_);
    base_ms_ = int32_t(base / 90);
    const int64_t from = int64_t(from_ms_) * 90 - base;
    if (from_ms_ && from > int64_t(kMargin)) {
      sound_from_ = uint64_t(from);
      queue_.skip_until(uint64_t(from));
    }
  }
  return pts + kMargin > first_pts_ ? pts + kMargin - first_pts_ + offset_ : offset_;
}

bool Player::on_audio(std::string* data, uint64_t pts) {
  if (cancel_) return false;
  const uint64_t t = time(pts);
  if (!audio_open_ || t + kMargin / 10 < sound_from_) return true;
  audio_decoder_.send(reinterpret_cast<const uint8_t*>(data->data()), data->size());
  for (uint64_t done = 0; audio_decoder_.receive(&samples_);) {
    const size_t frames = samples_.size() / 2;
    if (!frames) continue;
    limiter_.apply(samples_.data(), frames);
    sound_ = true;
    if (!audio_.write(samples_.data(), frames, t + done * 90 / 48)) return false;  // waits while full
    done += frames;
  }
  return true;
}

bool Player::on_video(std::string* data, uint64_t pts) {
  if (cancel_) return false;
  const uint64_t t = time(pts);
  if (t + kFrame > end_) end_ = t + kFrame;
  return units_.push(data, t);
}

// Starting with a full queue absorbs the pictures that take longest to decode; a reserve of
// received data absorbs the slow moments of the network.
bool Player::ready(uint64_t now) {
  const size_t kReserve = 2 * 1024 * 1024;
  const uint64_t kPatienceUs = 3000000;  // a light video never fills the reserve
  if (decoded_) return true;
  // Pictures are ready before their sound is even read: wait for it, or for proof that there is none.
  const bool sound = (sound_ && !audio_.low()) || units_.full() || units_.ended();
  // Full of sound: reading stops there, so no more pictures than the units left will come.
  const bool most = audio_.full() && (queue_.filled() || units_.empty());
  if (!(queue_.filled() && sound) && !most) return false;
  if (!stream_ || stream_->ended() || stream_->size() >= kReserve) return true;
  // Two seconds are decoded or about to be, which is more than a light video's reserve takes to say.
  // Not after a wait: this network, or this server, needs more.
  if (!waits_ && audio_.full()) return true;
  if (!full_us_) full_us_ = now;
  return now - full_us_ > kPatienceUs;
}

bool Player::frame(uint64_t now_us, FrameQueue::Frame* out) {
  if (!started_) return false;
  if (clock_running_ && stream_ && !decoded_ && !stream_->ended() && stream_->size() < 65536 &&
      ((queue_.empty() && units_.empty()) || (sound_ && audio_.low()))) {
    clock_pts_ = clock(now_us);
    clock_running_ = false;
    audio_.pause();
    full_us_ = 0;
    waits_++;
    LOGW("player: waiting for the network");
  }
  if (!clock_running_ && !paused_ && ready(now_us) && (clock_set_ || queue_.first_pts(&clock_pts_) || audio_.full())) {
    clock_us_ = now_us;
    clock_running_ = clock_set_ = true;
    audio_.play();
  }
  if (!clock_set_) return false;
  if (clock_running_ && sound_ && units_.full()) audio_.skip_missing();
  const bool present = queue_.present(clock_running_ ? clock(now_us) : clock_pts_, out);
  if (present && !start_ms_) start_ms_ = std::max(1u, uint32_t((platform::time_us() - begun_us_) / 1000));
  return present;
}

uint64_t Player::clock(uint64_t now_us) const {
  uint64_t t;
  if (sound_) return audio_.clock(now_us, &t) ? t : clock_pts_;
  return clock_pts_ + (now_us - clock_us_) * 9 / 100;
}

void Player::pause(bool on, uint64_t now_us) {
  if (on == paused_ || !started_) return;
  if (on && clock_running_) {
    clock_pts_ = clock(now_us);
    clock_running_ = false;
    audio_.pause();
  }
  paused_ = on;
}

bool Player::position(uint64_t now_us, uint32_t* ms) const {
  if (!started_ || !clock_set_ || !queue_.shown()) return false;
  const int64_t t = int64_t((clock_running_ ? clock(now_us) : clock_pts_) / 90) + base_ms_;
  *ms = t > 0 ? uint32_t(t) : 0;
  return true;
}

bool Player::finished(uint64_t now_us) const {
  if (!started_ || error_) return true;
  if (paused_) return false;
  if (!decoded_ || !queue_.empty()) return false;
  return !clock_set_ || clock(now_us) >= uint64_t(last_ms_) * 90;
}

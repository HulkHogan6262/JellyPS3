#include "player/audio_decoder.h"

#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/log.h>
#include <libswresample/swresample.h>
}

#include "utils/log.h"

bool AudioDecoder::open(Codec codec) {
  static const AVCodecID ids[] = {AV_CODEC_ID_AAC, AV_CODEC_ID_AC3, AV_CODEC_ID_EAC3, AV_CODEC_ID_MP3, AV_CODEC_ID_FLAC};
  close();
  errors_ = 0;
  av_log_set_level(AV_LOG_QUIET);  // errors are counted here
  const AVCodec* c = avcodec_find_decoder(ids[codec]);
  if (!c || !(context_ = avcodec_alloc_context3(c))) return false;
  frame_ = av_frame_alloc();
  packet_ = av_packet_alloc();
  if (!frame_ || !packet_ || avcodec_open2(context_, c, nullptr) < 0) {
    close();
    return false;
  }
  return true;
}

void AudioDecoder::close() {
  swr_free(&resampler_);
  av_frame_free(&frame_);
  av_packet_free(&packet_);
  avcodec_free_context(&context_);
  rate_ = channels_ = 0;
  format_ = -1;
}

void AudioDecoder::send(const uint8_t* data, size_t size) {
  // FFmpeg reads past the end and wants zeros there. It splits the frames of a packet itself.
  if (!context_ || !size || av_new_packet(packet_, int(size)) < 0) return;
  memcpy(packet_->data, data, size);
  const int e = avcodec_send_packet(context_, packet_);
  av_packet_unref(packet_);
  if (e < 0) errors_++;
}

bool AudioDecoder::receive(std::vector<float>* out) {
  out->clear();
  if (!context_) return false;
  const int e = avcodec_receive_frame(context_, frame_);
  if (e == AVERROR(EAGAIN) || e == AVERROR_EOF) return false;
  if (e >= 0 && convert(out)) return true;
  errors_++;
  return false;
}

bool AudioDecoder::convert(std::vector<float>* out) {
  const AVFrame* f = frame_;
  // A stream may change in the middle: from stereo to 5.1, for example.
  if (!resampler_ || f->sample_rate != rate_ || f->ch_layout.nb_channels != channels_ || f->format != format_) {
    AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    swr_free(&resampler_);
    if (swr_alloc_set_opts2(&resampler_, &stereo, AV_SAMPLE_FMT_FLT, 48000, &f->ch_layout,
                            AVSampleFormat(f->format), f->sample_rate, 0, nullptr) < 0 ||
        swr_init(resampler_) < 0) {
      swr_free(&resampler_);
      return false;
    }
    rate_ = f->sample_rate;
    channels_ = f->ch_layout.nb_channels;
    format_ = f->format;
    LOGI("audio: %d Hz, %d channels", rate_, channels_);
  }
  const int room = swr_get_out_samples(resampler_, f->nb_samples);
  if (room < 0) return false;
  const size_t at = out->size();
  out->resize(at + room * 2);
  uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(out->data() + at)};
  const int n = swr_convert(resampler_, planes, room, const_cast<const uint8_t**>(f->extended_data), f->nb_samples);
  out->resize(at + (n > 0 ? n : 0) * 2);
  return n >= 0;
}

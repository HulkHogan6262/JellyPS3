#pragma once
#include <ppu-types.h>
#include <rsx/rsx.h>

#include "player/frame_queue.h"
#include "renderer/draw_list.h"

class RsxRenderer {
 public:
  bool init();        // video mode, command buffer, frame buffers
  bool init_atlas(FontAtlas* atlas);  // uploads and frees the CPU copy
  // `picture`, in memory given by picture_memory(), goes behind the interface, or null.
  void draw(const DrawList& list, u32 clear_rgb, const FrameQueue::Frame* picture);
  void* picture_memory(u32 size);  // also for the images of the interface
  void flip();        // waits for the previous flip (vsync)
  void shutdown();

  u32 width() const { return width_; }
  u32 height() const { return height_; }
  u32 video_memory_total() const { return vram_total_; }
  u32 video_memory_used() const { return vram_used_; }

 private:
  static const int kBuffers = 2;
  bool init_video();
  bool init_shaders();
  void* alloc(u32 align, u32 size, u32* offset);
  void set_target(u32 index);
  void load_plane(int unit, u32 offset, u32 width, u32 height, u32 pitch);
  void load_image(int unit, u32 offset, u32 width, u32 height);
  void bind_vertices();
  void draw_picture(const FrameQueue::Frame& f);

  gcmContextData* ctx_ = nullptr;
  u32 width_ = 0, height_ = 0, pitch_ = 0;
  u32 color_offset_[kBuffers], depth_offset_ = 0, depth_pitch_ = 0;
  u32 current_ = 0;
  bool first_flip_ = true;
  u32 vram_total_ = 0, vram_used_ = 0;

  rsxVertexProgram* vp_ = nullptr;
  rsxFragmentProgram* fp_ = nullptr;
  void* vp_ucode_ = nullptr;
  u32 fp_offset_ = 0;
  rsxFragmentProgram* video_fp_ = nullptr;
  u32 video_fp_offset_ = 0;
  rsxFragmentProgram* image_fp_ = nullptr;
  u32 image_fp_offset_ = 0;
  int t_image_ = -1;
  int t_planes_[3] = {-1, -1, -1};
  int a_position_ = -1, a_texcoord_ = -1, a_color_ = -1, t_atlas_ = -1;

  // One vertex buffer per frame buffer: flip() returns only once the GPU is
  // done with the frame that last used the buffer we are about to refill.
  Vertex* vertices_[kBuffers];
  u32 vertex_offset_[kBuffers];
  u32 atlas_offset_ = 0;
  int atlas_w_ = 0, atlas_h_ = 0;
};

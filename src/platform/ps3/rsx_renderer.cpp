#include "platform/ps3/rsx_renderer.h"

#include <malloc.h>
#include <string.h>
#include <sysutil/video.h>
#include <unistd.h>

#include "image_fpo.h"
#include "ui_fpo.h"
#include "ui_vpo.h"
#include "video_fpo.h"
#include "utils/log.h"

namespace {
const u32 kCommandBuffer = 0x80000;      // 512 KB
const u32 kHostBuffer = 4 * 1024 * 1024;  // main memory the RSX can read
const u32 kHostAlign = 1024 * 1024;
}  // namespace

void* RsxRenderer::alloc(u32 align, u32 size, u32* offset) {
  void* p = rsxMemalign(align, size);
  if (!p || rsxAddressToOffset(p, offset) != 0) {
    LOGE("rsx: cannot allocate %u bytes of video memory", size);
    return nullptr;
  }
  vram_used_ += size;
  return p;
}

bool RsxRenderer::init_video() {
  // The mode chosen in the XMB first, then whatever the display accepts.
  u32 modes[5] = {0, VIDEO_RESOLUTION_720, VIDEO_RESOLUTION_1080, VIDEO_RESOLUTION_576,
                  VIDEO_RESOLUTION_480};
  videoState state;
  if (videoGetState(VIDEO_PRIMARY, 0, &state) == 0) modes[0] = state.displayMode.resolution;

  for (int i = 0; i < 5; i++) {
    videoResolution res;
    if (!modes[i] ||
        videoGetResolutionAvailability(VIDEO_PRIMARY, modes[i], VIDEO_ASPECT_AUTO, 0) != 1 ||
        videoGetResolution(modes[i], &res) != 0)
      continue;
    videoConfiguration cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.resolution = modes[i];
    cfg.format = VIDEO_BUFFER_FORMAT_XRGB;
    cfg.aspect = VIDEO_ASPECT_AUTO;
    cfg.pitch = res.width * 4;
    if (videoConfigure(VIDEO_PRIMARY, &cfg, nullptr, 0) != 0) continue;
    width_ = res.width;
    height_ = res.height;
    pitch_ = cfg.pitch;
    return true;
  }
  LOGE("video: no usable resolution");
  return false;
}

bool RsxRenderer::init() {
  void* host = memalign(kHostAlign, kHostBuffer);
  if (!host || rsxInit(&ctx_, kCommandBuffer, kHostBuffer, host) != 0) {
    LOGE("rsx: init failed");
    return false;
  }
  if (!init_video()) return false;
  gcmConfiguration cfg;
  memset(&cfg, 0, sizeof cfg);
  gcmGetConfiguration(&cfg);  // declared s32 by PSL1GHT, but returns nothing useful
  vram_total_ = cfg.localSize;

  gcmSetFlipMode(GCM_FLIP_VSYNC);
  for (int i = 0; i < kBuffers; i++) {
    if (!alloc(64, pitch_ * height_, &color_offset_[i])) return false;
    if (gcmSetDisplayBuffer(i, color_offset_[i], pitch_, width_, height_) != 0) return false;
    vertices_[i] = static_cast<Vertex*>(
        alloc(128, (DrawList::kMaxQuads + 1) * 4 * sizeof(Vertex), &vertex_offset_[i]));
    if (!vertices_[i]) return false;
  }
  // A 2D interface needs no depth, but the surface description requires a buffer.
  depth_pitch_ = width_ * 4;
  if (!alloc(64, depth_pitch_ * height_, &depth_offset_)) return false;

  gcmResetFlipStatus();
  set_target(current_);
  return init_shaders();
}

bool RsxRenderer::init_shaders() {
  vp_ = reinterpret_cast<rsxVertexProgram*>(const_cast<u8*>(ui_vpo));
  fp_ = reinterpret_cast<rsxFragmentProgram*>(const_cast<u8*>(ui_fpo));
  u32 size;
  rsxVertexProgramGetUCode(vp_, &vp_ucode_, &size);
  void* ucode;
  rsxFragmentProgramGetUCode(fp_, &ucode, &size);
  void* dst = alloc(64, size, &fp_offset_);
  if (!dst) return false;
  memcpy(dst, ucode, size);

  video_fp_ = reinterpret_cast<rsxFragmentProgram*>(const_cast<u8*>(video_fpo));
  rsxFragmentProgramGetUCode(video_fp_, &ucode, &size);
  if (!(dst = alloc(64, size, &video_fp_offset_))) return false;
  memcpy(dst, ucode, size);
  const char* planes[3] = {"luma", "cb", "cr"};
  for (int i = 0; i < 3; i++)
    if ((t_planes_[i] = rsxFragmentProgramGetAttribIndex(video_fp_, planes[i])) < 0) {
      LOGE("rsx: no texture %s", planes[i]);
      return false;
    }

  image_fp_ = reinterpret_cast<rsxFragmentProgram*>(const_cast<u8*>(image_fpo));
  rsxFragmentProgramGetUCode(image_fp_, &ucode, &size);
  if (!(dst = alloc(64, size, &image_fp_offset_))) return false;
  memcpy(dst, ucode, size);
  if ((t_image_ = rsxFragmentProgramGetAttribIndex(image_fp_, "image")) < 0) {
    LOGE("rsx: no texture image");
    return false;
  }

  a_position_ = rsxVertexProgramGetAttribIndex(vp_, "position");
  a_texcoord_ = rsxVertexProgramGetAttribIndex(vp_, "texcoord");
  a_color_ = rsxVertexProgramGetAttribIndex(vp_, "color");
  t_atlas_ = rsxFragmentProgramGetAttribIndex(fp_, "atlas");
  if (a_position_ < 0 || a_texcoord_ < 0 || a_color_ < 0 || t_atlas_ < 0) {
    LOGE("rsx: shader parameters not found (%d %d %d %d)", a_position_, a_texcoord_, a_color_,
         t_atlas_);
    return false;
  }
  return true;
}

bool RsxRenderer::init_atlas(FontAtlas* atlas) {
  atlas_w_ = atlas->width();
  atlas_h_ = atlas->height();
  void* dst = alloc(128, atlas_w_ * atlas_h_, &atlas_offset_);
  if (!dst) return false;
  memcpy(dst, atlas->pixels(), atlas_w_ * atlas_h_);
  atlas->release_pixels();
  return true;
}

void RsxRenderer::set_target(u32 index) {
  gcmSurface sf;
  memset(&sf, 0, sizeof sf);
  // Not X8R8G8B8: RPCS3 then blends each quad with the content the buffer had
  // before the draw call. The display ignores the alpha channel either way.
  sf.colorFormat = GCM_SURFACE_A8R8G8B8;
  sf.colorTarget = GCM_SURFACE_TARGET_0;
  for (int i = 0; i < 4; i++) {
    sf.colorLocation[i] = GCM_LOCATION_RSX;
    sf.colorPitch[i] = 64;
  }
  sf.colorOffset[0] = color_offset_[index];
  sf.colorPitch[0] = pitch_;
  sf.depthFormat = GCM_SURFACE_ZETA_Z24S8;
  sf.depthLocation = GCM_LOCATION_RSX;
  sf.depthOffset = depth_offset_;
  sf.depthPitch = depth_pitch_;
  sf.type = GCM_SURFACE_TYPE_LINEAR;
  sf.antiAlias = GCM_SURFACE_CENTER_1;
  sf.width = width_;
  sf.height = height_;
  rsxSetSurface(ctx_, &sf);
}

void RsxRenderer::load_image(int unit, u32 offset, u32 width, u32 height) {
  gcmTexture tex;
  memset(&tex, 0, sizeof tex);
  tex.format = GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_LIN;
  tex.mipmap = 1;
  tex.dimension = GCM_TEXTURE_DIMS_2D;
  tex.cubemap = GCM_FALSE;
  tex.remap = GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_B_SHIFT |
              GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_G_SHIFT |
              GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_R_SHIFT |
              GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_A_SHIFT |
              GCM_TEXTURE_REMAP_COLOR_B << GCM_TEXTURE_REMAP_COLOR_B_SHIFT |
              GCM_TEXTURE_REMAP_COLOR_G << GCM_TEXTURE_REMAP_COLOR_G_SHIFT |
              GCM_TEXTURE_REMAP_COLOR_R << GCM_TEXTURE_REMAP_COLOR_R_SHIFT |
              GCM_TEXTURE_REMAP_COLOR_A << GCM_TEXTURE_REMAP_COLOR_A_SHIFT;
  tex.width = width;
  tex.height = height;
  tex.depth = 1;
  tex.pitch = width * 4;
  tex.location = GCM_LOCATION_RSX;
  tex.offset = offset;
  rsxLoadTexture(ctx_, unit, &tex);
  rsxTextureControl(ctx_, unit, GCM_TRUE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
  rsxTextureFilter(ctx_, unit, 0, GCM_TEXTURE_LINEAR, GCM_TEXTURE_LINEAR, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
  rsxTextureWrapMode(ctx_, unit, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE,
                     GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
}

// One 8-bit channel, copied to all four.
void RsxRenderer::load_plane(int unit, u32 offset, u32 width, u32 height, u32 pitch) {
  gcmTexture tex;
  memset(&tex, 0, sizeof tex);
  tex.format = GCM_TEXTURE_FORMAT_B8 | GCM_TEXTURE_FORMAT_LIN;
  tex.mipmap = 1;
  tex.dimension = GCM_TEXTURE_DIMS_2D;
  tex.cubemap = GCM_FALSE;
  tex.remap = GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_B_SHIFT |
              GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_G_SHIFT |
              GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_R_SHIFT |
              GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_A_SHIFT |
              GCM_TEXTURE_REMAP_COLOR_B << GCM_TEXTURE_REMAP_COLOR_B_SHIFT |
              GCM_TEXTURE_REMAP_COLOR_B << GCM_TEXTURE_REMAP_COLOR_G_SHIFT |
              GCM_TEXTURE_REMAP_COLOR_B << GCM_TEXTURE_REMAP_COLOR_R_SHIFT |
              GCM_TEXTURE_REMAP_COLOR_B << GCM_TEXTURE_REMAP_COLOR_A_SHIFT;
  tex.width = width;
  tex.height = height;
  tex.depth = 1;
  tex.pitch = pitch;
  tex.location = GCM_LOCATION_RSX;
  tex.offset = offset;
  rsxLoadTexture(ctx_, unit, &tex);
  rsxTextureControl(ctx_, unit, GCM_TRUE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
  rsxTextureFilter(ctx_, unit, 0, GCM_TEXTURE_LINEAR, GCM_TEXTURE_LINEAR,
                   GCM_TEXTURE_CONVOLUTION_QUINCUNX);
  rsxTextureWrapMode(ctx_, unit, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE,
                     GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
}

void RsxRenderer::bind_vertices() {
  const u32 base = vertex_offset_[current_];
  const u8 stride = sizeof(Vertex);
  rsxInvalidateVertexCache(ctx_);
  rsxBindVertexArrayAttrib(ctx_, a_position_, 0, base + offsetof(Vertex, x), stride, 2,
                           GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
  rsxBindVertexArrayAttrib(ctx_, a_texcoord_, 0, base + offsetof(Vertex, u), stride, 2,
                           GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
  rsxBindVertexArrayAttrib(ctx_, a_color_, 0, base + offsetof(Vertex, color), stride, 4,
                           GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
}

void* RsxRenderer::picture_memory(u32 size) {
  u32 offset;
  return alloc(128, size, &offset);
}

void RsxRenderer::draw_picture(const FrameQueue::Frame& f) {
  u32 offset;
  if (rsxAddressToOffset(const_cast<u8*>(f.data), &offset) != 0) return;
  // H.264 codes whole blocks of 16 lines: 1080p comes with 8 lines of padding.
  const int visible = f.height == 1088 ? 1080 : f.height;
  // Square pixels, as large as the screen allows.
  const float picture = float(f.width) / visible, screen = 16.0f / 9;
  const float x = picture < screen ? picture / screen : 1, y = picture > screen ? screen / picture : 1;
  const float v = float(visible) / f.height;
  Vertex* q = vertices_[current_] + DrawList::kMaxQuads * 4;
  const Vertex corners[4] = {{-x, y, 0, 0, {1, 1, 1, 1}}, {x, y, 1, 0, {1, 1, 1, 1}},
                             {x, -y, 1, v, {1, 1, 1, 1}}, {-x, -y, 0, v, {1, 1, 1, 1}}};
  for (int i = 0; i < 4; i++) q[i] = corners[i];
  const u32 luma = f.width * f.height;
  load_plane(t_planes_[0], offset, f.width, f.height, f.width);
  load_plane(t_planes_[1], offset + luma, f.width / 2, f.height / 2, f.width / 2);
  load_plane(t_planes_[2], offset + luma + luma / 4, f.width / 2, f.height / 2, f.width / 2);
  rsxSetBlendEnable(ctx_, GCM_FALSE);
  rsxLoadVertexProgram(ctx_, vp_, vp_ucode_);
  rsxLoadFragmentProgramLocation(ctx_, video_fp_, video_fp_offset_, GCM_LOCATION_RSX);
  bind_vertices();
  rsxDrawVertexArray(ctx_, GCM_TYPE_QUADS, DrawList::kMaxQuads * 4, 4);
}

void RsxRenderer::draw(const DrawList& list, u32 clear_rgb, const FrameQueue::Frame* picture) {
  const std::vector<Vertex>& in = list.vertices();
  Vertex* out = vertices_[current_];
  for (size_t i = 0; i < in.size(); i++) {
    Vertex v = in[i];
    v.x = v.x * (2 / kLayoutW) - 1;
    v.y = 1 - v.y * (2 / kLayoutH);
    out[i] = v;
  }

  const f32 w = width_, h = height_;
  const f32 scale[4] = {w * 0.5f, h * -0.5f, 0.5f, 0};
  const f32 offset[4] = {w * 0.5f, h * 0.5f, 0.5f, 0};
  rsxSetViewport(ctx_, 0, 0, width_, height_, 0, 1, scale, offset);
  rsxSetScissor(ctx_, 0, 0, width_, height_);
  rsxSetColorMask(ctx_, GCM_COLOR_MASK_R | GCM_COLOR_MASK_G | GCM_COLOR_MASK_B | GCM_COLOR_MASK_A);
  rsxSetColorMaskMrt(ctx_, 0);
  rsxSetDepthTestEnable(ctx_, GCM_FALSE);
  rsxSetDepthWriteEnable(ctx_, GCM_FALSE);
  rsxSetCullFaceEnable(ctx_, GCM_FALSE);
  rsxSetClearColor(ctx_, clear_rgb);
  rsxClearSurface(ctx_, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A);
  rsxInvalidateTextureCache(ctx_, GCM_INVALIDATE_TEXTURE);
  if (picture) draw_picture(*picture);
  if (in.empty()) return;

  rsxSetBlendFunc(ctx_, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA, GCM_ONE, GCM_ONE_MINUS_SRC_ALPHA);
  rsxSetBlendEquation(ctx_, GCM_FUNC_ADD, GCM_FUNC_ADD);
  rsxSetBlendEnable(ctx_, GCM_TRUE);

  rsxLoadVertexProgram(ctx_, vp_, vp_ucode_);
  bind_vertices();
  // Images split the list; what lies between two of them is one draw call.
  size_t at = 0;
  bool atlas = false;
  const std::vector<DrawList::Image>& images = list.images();
  for (size_t i = 0; i <= images.size(); i++) {
    const size_t end = i < images.size() ? images[i].vertex : in.size();
    if (end > at) {
      if (!atlas) {
        load_plane(t_atlas_, atlas_offset_, atlas_w_, atlas_h_, atlas_w_);
        rsxLoadFragmentProgramLocation(ctx_, fp_, fp_offset_, GCM_LOCATION_RSX);
        atlas = true;
      }
      rsxDrawVertexArray(ctx_, GCM_TYPE_QUADS, at, end - at);
    }
    at = end;
    u32 offset;
    if (i == images.size()) break;
    at += 4;
    if (rsxAddressToOffset(const_cast<u8*>(images[i].pixels), &offset) != 0) continue;
    load_image(t_image_, offset, images[i].width, images[i].height);
    rsxLoadFragmentProgramLocation(ctx_, image_fp_, image_fp_offset_, GCM_LOCATION_RSX);
    atlas = false;
    rsxDrawVertexArray(ctx_, GCM_TYPE_QUADS, images[i].vertex, 4);
  }
}

void RsxRenderer::flip() {
  if (!first_flip_)
    while (gcmGetFlipStatus() != 0) usleep(200);
  gcmResetFlipStatus();
  first_flip_ = false;
  gcmSetFlip(ctx_, current_);
  rsxFlushBuffer(ctx_);
  gcmSetWaitFlip(ctx_);
  current_ ^= 1;
  set_target(current_);
}

void RsxRenderer::shutdown() {
  if (!ctx_) return;
  gcmSetWaitFlip(ctx_);
  rsxFinish(ctx_, 1);
}

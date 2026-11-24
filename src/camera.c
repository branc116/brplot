#include "src/br_camera.h"
#include "src/br_anim.h"

struct {
  br_anims_t* anims;
} br_camera_state;

void br_camera_init(br_anims_t* anims) {
  br_camera_state.anims = anims;
}

void br_cam2d_move(br_cam2d_t cam, br_vec2_t delta, br_size_t view_size) {
  br_vec2d_t zoom = br_anim2d(br_camera_state.anims, cam.zoom_ah);
  br_vec2d_t offset = br_anim2d_get_target(br_camera_state.anims, cam.offset_ah);

  float height = view_size.height;
  br_vec2d_t real_delta = br_vec2d_mul(zoom, br_vec2d_mul(BR_VEC2_TOD(delta), BR_VEC2D(-1.0/height, 1.0/height)));
  br_vec2d_t new_offset = br_vec2d_add(real_delta, offset);

  br_anim2d_set(br_camera_state.anims, cam.offset_ah, new_offset);
}

void br_cam2d_zoom(br_cam2d_t cam, br_vec2_t how_much, br_vec2_t zoom_towards, br_extent_t view_extent) {
  br_vec2d_t zoom = br_anim2d(br_camera_state.anims, cam.zoom_ah);

  br_vec2d_t old = br_cam2d_unapply(cam, zoom_towards, view_extent);
  bool any = false;
  if (false == br_float_near_zero(how_much.x)) {
    float mw_scale = (1 + how_much.x/10);
    zoom.x *= mw_scale;
    any = true;
  }
  if (false == br_float_near_zero(how_much.y)) {
    float mw_scale = (1 + how_much.y/10);
    zoom.y *= mw_scale;
    any = true;
  }
  if (false == any) return;

  br_anim2d_set(br_camera_state.anims, cam.zoom_ah, zoom);
  br_vec2d_t now = br_cam2d_unapply(cam, zoom_towards, view_extent);

  br_vec2d_t offset = br_anim2d_get_target(br_camera_state.anims, cam.offset_ah);
  offset.x -= now.x - old.x;
  offset.y -= now.y - old.y;
  br_anim2d_set(br_camera_state.anims, cam.offset_ah, offset);
}

br_vec2d_t br_cam2d_unapply(br_cam2d_t cam, br_vec2_t vec, br_extent_t view_extent) {
  br_vec2d_t zoom = br_anim2d_get_target(br_camera_state.anims, cam.zoom_ah);
  br_vec2d_t offset = br_anim2d_get_target(br_camera_state.anims, cam.offset_ah);

  br_vec2_t vec_in_resizable = br_vec2_sub(vec, view_extent.pos);
  br_vec2_t vec_in_resizable2 = br_vec2_scale(vec_in_resizable, 2);
  br_vec2_t b = br_vec2_sub(view_extent.size.vec, vec_in_resizable2);
  br_vec2_t c = br_vec2_scale(b, 1.f/(float)view_extent.height);
  return BR_VEC2D(
    -(double)c.x*zoom.x/2.0 + offset.x,
     (double)c.y*zoom.y/2.0 + offset.y
  );
}

br_vec3d_t br_cam3d_unapply(br_cam3d_t cam, br_vec2_t vec, br_extent_t view_extent) {
  br_vec3_t eye = br_anim3(br_camera_state.anims, cam.eye_ah);
  br_vec3_t target = br_anim3(br_camera_state.anims, cam.target_ah);

  br_mat_t per = br_mat_perspective(cam.fov_y, view_extent.width / view_extent.height, cam.near_plane, cam.far_plane);
  br_mat_t look = br_mat_look_at(eye, target, cam.up);
  br_mat_t mvp = br_mat_mul(look, per);
  br_mat_t imvp = br_mat_transpose(br_mat_inverse(mvp));
  br_vec2_t mp_ndc = br_vec2_div(br_vec2_sub(vec, view_extent.pos), view_extent.size.vec);
  mp_ndc = br_vec2_scale(mp_ndc, 2.f);
  mp_ndc = br_vec2_sub(mp_ndc, BR_VEC2(1.f, 1.f));
  br_vec4_t v = BR_VEC4(mp_ndc.x, -mp_ndc.y, 1.f, 1.f);
  br_vec4_t w = br_vec4_apply(v, imvp);
  br_vec4d_t wd = BR_VEC4_TOD(w);

  return br_vec3d_scale(wd.xyz, 1.0/wd.w);
}

br_extentd_t br_cam2d_unapply_extent(br_cam2d_t cam, br_extent_t view_extent) {
  br_vec2d_t zoom = br_anim2d(br_camera_state.anims, cam.zoom_ah);
  br_vec2d_t offset = br_anim2d(br_camera_state.anims, cam.offset_ah);
  float aspect = view_extent.width/view_extent.height;
  return BR_EXTENTD(
    (-aspect*zoom.x/2.0 + offset.x),
    (zoom.y/2.0 + offset.y),
    aspect*zoom.x,
    zoom.y);
}

br_vec2_t br_cam2d_apply(br_cam2d_t cam, br_vec2d_t vec, br_extent_t view_extent) {
  br_vec2d_t offset = br_anim2d(br_camera_state.anims, cam.offset_ah);
  br_vec2d_t zoom = br_anim2d(br_camera_state.anims, cam.zoom_ah);

  br_vec2d_t d = vec;
  d = br_vec2d_sub(d, offset);
  d = br_vec2d_scale(d, 2.0);
  d = br_vec2d_mul(d, BR_VEC2D(-1/zoom.x, 1/zoom.y));
  br_vec2_t f = BR_VEC2((float)d.x, (float)d.y);
  f = br_vec2_scale(f, view_extent.height);
  f = br_vec2_sub(view_extent.size.vec, f);
  f = br_vec2_scale(f, 0.5f);
  f = br_vec2_add(f, view_extent.pos);
  return f;
}

br_vec2_t br_cam3d_apply(br_cam3d_t cam, br_vec3_t pos, br_extent_t view_extent) {
  br_vec3_t eye = br_anim3(br_camera_state.anims, cam.eye_ah);
  br_vec3_t target = br_anim3(br_camera_state.anims, cam.target_ah);

  br_mat_t per = br_mat_perspective(cam.fov_y, view_extent.width / view_extent.height, cam.near_plane, cam.far_plane);
  br_mat_t look = br_mat_look_at(eye, target, cam.up);
  br_mat_t mvp = br_mat_mul(look, per);
  br_vec3_t w = br_vec3_transform_scale(pos, mvp);
  br_vec2_t w2 = w.xy;
  w2 = br_vec2_mul(w2, BR_VEC2(0.5f, -0.5f));
  w2 = br_vec2_add(w2, BR_VEC2(0.5f, 0.5f));
  w2 = br_vec2_mul(w2, view_extent.size.vec);
  w2 = br_vec2_add(w2, view_extent.pos);
  return w2;
}
